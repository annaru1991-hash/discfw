use std::cell::RefCell;
use std::collections::VecDeque;
use std::path::PathBuf;
use std::rc::Rc;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, Mutex, mpsc};
use std::time::{Duration, Instant};

use discfw_flasher_core::image::{self, Flavor, Image};
use discfw_flasher_core::maskrom::{session, usb};
use discfw_flasher_core::platform::udev;
use discfw_flasher_core::serial::{console, update};
use discfw_flasher_core::release::{self, Release};
use discfw_flasher_core::{AFTER_FULL_WRITE, Error, Event, Reporter, stock};
use slint::{ComponentHandle, Model, SharedString, Timer, TimerMode, VecModel};

slint::include_modules!();

const LOG_LINES: usize = 2000;
const SCAN_EVERY: Duration = Duration::from_millis(700);

struct Scan {
    maskrom: usize,
    speed: String,
    ports: Vec<String>,
    #[cfg(windows)]
    driver: discfw_flasher_core::platform::winusb::DriverState,
}

fn scan() -> Scan {
    let devs = usb::devices();
    Scan {
        maskrom: devs.len(),
        speed: devs.first().map(usb::describe).unwrap_or_default(),
        ports: console::find_ports().into_iter().map(|p| p.name).collect(),
        #[cfg(windows)]
        driver: discfw_flasher_core::platform::winusb::driver_state(),
    }
}

fn spawn_scanner(wanted: Arc<AtomicBool>) -> mpsc::Receiver<Scan> {
    let (tx, rx) = mpsc::channel();
    std::thread::spawn(move || {
        loop {
            if wanted.load(Ordering::Relaxed) && tx.send(scan()).is_err() {
                return;
            }
            std::thread::sleep(SCAN_EVERY);
        }
    });
    rx
}

#[derive(Default)]
struct Shared {
    events: VecDeque<Event>,
    finished: Option<Result<String, (String, bool)>>,
    opened: Option<Result<Image, Error>>,
    fetched: Option<Result<(Release, Image), Error>>,
    udev: Option<Result<(), String>>,
    #[cfg(windows)]
    driver: Option<Result<(), String>>,
}

struct Flasher {
    screen: Screen,
    action: Action,
    source: Source,
    channel: Channel,
    latest: Option<(Image, String)>,
    file: Option<Image>,
    stock_zip: Option<PathBuf>,
    note: Option<(String, Tone)>,
    busy: bool,
    udev: udev::State,
    udev_note: Option<String>,
    maskrom: usize,
    maskrom_speed: String,
    ports: Vec<String>,
    #[cfg(windows)]
    driver: discfw_flasher_core::platform::winusb::DriverState,
    stage: String,
    progress: Option<(u64, u64)>,
    log: VecDeque<String>,
    log_added: usize,
    log_model: Rc<VecModel<SharedString>>,
    started: Instant,
    reporter: Option<Reporter>,
    fetching: Option<Reporter>,
    shared: Arc<Mutex<Shared>>,
    result: Option<Result<String, (String, bool)>>,
    scans: mpsc::Receiver<Scan>,
    scan_wanted: Arc<AtomicBool>,
    clipboard: Option<arboard::Clipboard>,
}

impl Flasher {
    fn new(log_model: Rc<VecModel<SharedString>>) -> Self {
        let scan_wanted = Arc::new(AtomicBool::new(true));
        Flasher {
            screen: Screen::Home,
            action: Action::Install,
            source: Source::Latest,
            channel: Channel::Stable,
            latest: None,
            file: None,
            stock_zip: None,
            note: None,
            busy: false,
            udev: udev::state(),
            udev_note: None,
            maskrom: 0,
            maskrom_speed: String::new(),
            ports: Vec::new(),
            #[cfg(windows)]
            driver: discfw_flasher_core::platform::winusb::DriverState::Absent,
            stage: String::new(),
            progress: None,
            log: VecDeque::new(),
            log_added: 0,
            log_model,
            started: Instant::now(),
            reporter: None,
            fetching: None,
            shared: Arc::default(),
            result: None,
            scans: spawn_scanner(scan_wanted.clone()),
            scan_wanted,
            clipboard: None,
        }
    }

    fn push_log(&mut self, line: String) {
        self.log.push_back(line);
        self.log_added += 1;
    }

    fn tick(&mut self) -> bool {
        let mut changed = false;
        {
            let shared = self.shared.clone();
            let mut sh = shared.lock().unwrap();
            while let Some(e) = sh.events.pop_front() {
                changed = true;
                match e {
                    Event::Stage(s) => {
                        self.push_log(format!("— {s}"));
                        self.stage = s;
                        self.progress = None;
                    }
                    Event::Log(s) => self.push_log(s),
                    Event::Progress { done, total } => self.progress = Some((done, total)),
                }
            }
            if let Some(r) = sh.finished.take() {
                self.result = Some(r);
                self.reporter = None;
                self.screen = Screen::Done;
                changed = true;
            }
            if let Some(img) = sh.opened.take() {
                self.busy = false;
                self.file = self.check(img);
                changed = true;
            }
            if let Some(r) = sh.fetched.take() {
                self.busy = false;
                self.fetching = None;
                match r {
                    Ok((rel, img)) => self.latest = self.check(Ok(img)).map(|img| (img, rel.name)),
                    Err(Error::Cancelled) => self.note = Some(("Download cancelled".into(), Tone::Muted)),
                    Err(e) => self.note = Some((e.to_string(), Tone::Danger)),
                }
                changed = true;
            }
            if let Some(r) = sh.udev.take() {
                self.udev = udev::state();
                self.udev_note = Some(match r {
                    Ok(()) => "USB access rule installed. Unplug and replug the Disc.".into(),
                    Err(e) => format!("Could not install the rule ({e}). Copy the command and run it in a terminal."),
                });
                changed = true;
            }
            #[cfg(windows)]
            if let Some(r) = sh.driver.take() {
                self.note = Some(match r {
                    Ok(()) => ("WinUSB driver installed.".into(), Tone::Ok),
                    Err(e) => (e, Tone::Danger),
                });
                changed = true;
            }
        }
        while self.log.len() > LOG_LINES {
            self.log.pop_front();
        }
        let scanning = matches!(self.screen, Screen::Home | Screen::Connect);
        self.scan_wanted.store(scanning, Ordering::Relaxed);
        if let Some(s) = self.scans.try_iter().last().filter(|_| scanning) {
            #[cfg(windows)]
            if s.driver != self.driver {
                self.driver = s.driver;
                changed = true;
            }
            if s.maskrom != self.maskrom || s.ports != self.ports || s.speed != self.maskrom_speed {
                self.maskrom = s.maskrom;
                self.maskrom_speed = s.speed;
                self.ports = s.ports;
                changed = true;
            }
        }
        changed || self.screen == Screen::Run
    }

    fn go(&mut self, screen: Screen) {
        self.screen = screen;
        self.note = None;
    }

    fn choose(&mut self, action: Action) {
        self.action = action;
        self.source = Source::Latest;
        self.latest = None;
        self.file = None;
        self.stock_zip = None;
        self.go(Screen::Source);
    }

    fn back(&mut self) {
        match self.screen {
            Screen::Connect => self.go(Screen::Source),
            _ if self.fetching.is_none() => self.go(Screen::Home),
            _ => {}
        }
    }

    fn set_source(&mut self, source: Source) {
        if !self.busy && source != self.source {
            self.source = source;
            self.note = None;
        }
    }

    fn set_channel(&mut self, channel: Channel) {
        if !self.busy && channel != self.channel {
            self.channel = channel;
            self.latest = None;
            self.note = None;
        }
    }

    fn image(&self) -> Option<&Image> {
        match self.source {
            Source::Latest => self.latest.as_ref().map(|(img, _)| img),
            Source::File => self.file.as_ref(),
        }
    }

    fn can_next(&self) -> bool {
        !self.busy && if self.action == Action::Restore { self.source == Source::Latest || self.stock_zip.is_some() } else { self.image().is_some() }
    }

    fn next(&mut self) {
        if self.can_next() {
            self.go(Screen::Connect);
        }
    }

    fn check(&mut self, img: Result<Image, Error>) -> Option<Image> {
        let refusal = match &img {
            Ok(i) if self.action == Action::Update && !i.has_discflash => {
                Some("This image has no /usr/sbin/discflash, so it cannot update over USB serial; use Install.".into())
            }
            Ok(i) if self.action == Action::Update && i.flavor == Flavor::Stock => Some("The stock firmware goes back with Restore stock, not Update.".into()),
            Ok(_) => None,
            Err(e) => Some(e.to_string()),
        };
        self.note = refusal.map(|n| (n, Tone::Danger));
        img.ok().filter(|_| self.note.is_none())
    }

    fn download_latest(&mut self) {
        if self.busy {
            return;
        }
        let shared = self.shared.clone();
        *shared.lock().unwrap() = Shared::default();
        let sink = shared.clone();
        let rep = Reporter::new(move |e| sink.lock().unwrap().events.push_back(e));
        self.fetching = Some(rep.clone());
        self.busy = true;
        self.latest = None;
        self.note = None;
        let channel = match self.channel {
            Channel::Stable => release::Channel::Stable,
            Channel::Nightly => release::Channel::Nightly,
        };
        self.stage = format!("Looking up the newest {} discfw image", channel.name());
        self.progress = None;
        std::thread::spawn(move || {
            let r = (|| {
                let rel = release::latest(channel)?;
                let path = release::download(&rel, &rep)?;
                Ok::<_, Error>((rel, image::open(&path)?))
            })();
            shared.lock().unwrap().fetched = Some(r);
        });
    }

    fn open_image(&mut self, path: PathBuf) {
        self.busy = true;
        let shared = self.shared.clone();
        std::thread::spawn(move || {
            let img = image::open(&path);
            shared.lock().unwrap().opened = Some(img);
        });
    }

    fn install_udev(&mut self) {
        self.udev_note = Some("Asking for the administrator password…".into());
        let shared = self.shared.clone();
        std::thread::spawn(move || {
            let r = udev::install_with_pkexec().map_err(|e| e.to_string());
            shared.lock().unwrap().udev = Some(r);
        });
    }

    #[cfg(windows)]
    fn bind_driver(&mut self) {
        self.note = Some(("Waiting for the administrator prompt…".into(), Tone::Muted));
        let shared = self.shared.clone();
        std::thread::spawn(move || {
            let r = discfw_flasher_core::platform::winusb::elevate_and_bind().map_err(|e| e.to_string());
            shared.lock().unwrap().driver = Some(r);
        });
    }

    fn copy(&mut self, text: String) -> Result<(), String> {
        if self.clipboard.is_none() {
            self.clipboard = Some(arboard::Clipboard::new().map_err(|e| e.to_string())?);
        }
        self.clipboard.as_mut().unwrap().set_text(text).map_err(|e| e.to_string())
    }

    fn copy_udev(&mut self) {
        self.udev_note = Some(match self.copy(udev::install_command()) {
            Ok(()) => "Command copied. Paste it into a terminal.".into(),
            Err(e) => format!("Could not copy ({e}). The command: {}", udev::install_command()),
        });
    }

    fn start(&mut self) {
        let ready = match self.action {
            Action::Update => self.ports.len() == 1,
            _ => self.maskrom == 1,
        };
        if !ready {
            return;
        }
        let shared = self.shared.clone();
        *shared.lock().unwrap() = Shared::default();
        let sink = shared.clone();
        let rep = Reporter::new(move |e| sink.lock().unwrap().events.push_back(e));
        self.reporter = Some(rep.clone());
        self.log.clear();
        self.log_model.clear();
        self.log_added = 0;
        self.stage = "Starting".into();
        self.progress = None;
        self.result = None;
        self.started = Instant::now();
        self.screen = Screen::Run;
        let action = self.action;
        let image = self.image().cloned();
        let zip = if self.source == Source::File { self.stock_zip.clone() } else { None };
        std::thread::spawn(move || {
            let r = run_job(action, image, zip, &rep);
            let done = match r {
                Ok(s) => Ok(s),
                Err(e) => {
                    let written = matches!(e, Error::Device { written: true, .. });
                    Err((e.to_string(), written))
                }
            };
            shared.lock().unwrap().finished = Some(done);
        });
    }

    fn connect_status(&self) -> (String, Tone, bool) {
        if self.action == Action::Update {
            return match self.ports.len() {
                0 => ("Waiting for discfw's USB console…".into(), Tone::Muted, false),
                1 => (format!("Found the player on {}", self.ports[0]), Tone::Ok, true),
                n => (format!("{n} players connected; connect only one"), Tone::Danger, false),
            };
        }
        match self.maskrom {
            0 => ("Waiting for the Disc in mask-ROM mode…".into(), Tone::Muted, false),
            1 => (format!("Found: {}", self.maskrom_speed), Tone::Ok, true),
            n => (format!("{n} devices in mask-ROM mode; connect only one"), Tone::Danger, false),
        }
    }

    fn sync(&mut self, ui: &AppWindow) {
        ui.set_screen(self.screen);
        ui.set_action(self.action);
        ui.set_udev_banner(matches!(self.udev, udev::State::Missing | udev::State::MaskRomOnly));
        ui.set_udev_msg(
            if self.udev == udev::State::Missing {
                "Linux needs a udev rule before this program may talk to the Disc without root."
            } else {
                "The installed rule covers mask-ROM only; Update also needs access to discfw's serial console."
            }
            .into(),
        );
        ui.set_udev_note(self.udev_note.as_deref().unwrap_or_default().into());
        ui.set_source(self.source);
        ui.set_channel(self.channel);
        ui.set_zip_path(self.stock_zip.as_ref().map(|p| p.display().to_string()).unwrap_or_default().into());
        ui.set_latest_image(image_info(self.latest.as_ref().map(|(img, rel)| (img, rel.as_str()))));
        ui.set_file_image(image_info(self.file.as_ref().map(|img| (img, ""))));
        ui.set_fetching(self.fetching.is_some());
        ui.set_busy(self.busy);
        ui.set_can_next(self.can_next());
        let (note, tone) = self.note.clone().unwrap_or((String::new(), Tone::Text));
        ui.set_note(note.into());
        ui.set_note_tone(tone);
        let (status, tone, ready) = self.connect_status();
        ui.set_status(status.into());
        ui.set_status_tone(tone);
        ui.set_ready(ready);
        #[cfg(windows)]
        ui.set_driver_missing(self.driver == discfw_flasher_core::platform::winusb::DriverState::NoDriver);
        ui.set_stage(self.stage.as_str().into());
        let elapsed = self.started.elapsed().as_secs();
        let (frac, pct) = match self.progress {
            Some((d, t)) if t > 0 => (d as f32 / t as f32, format!("{}%  ·  ", d * 100 / t)),
            _ => (0.0, String::new()),
        };
        ui.set_progress(frac);
        ui.set_fetch_text(format!("{}{}", self.stage, percent(self.progress).map(|p| format!("  {p}%")).unwrap_or_default()).into());
        ui.set_progress_text(format!("{pct}{}:{:02} elapsed", elapsed / 60, elapsed % 60).into());
        ui.set_can_cancel(self.reporter.as_ref().is_some_and(|r| r.can_cancel()));
        match &self.result {
            Some(Ok(s)) => {
                ui.set_done_ok(true);
                let paras: Vec<SharedString> = s.split("\n\n").map(Into::into).collect();
                ui.set_result(Rc::new(VecModel::from(paras)).into());
            }
            Some(Err((e, written))) => {
                ui.set_done_ok(false);
                ui.set_error(e.as_str().into());
                ui.set_advice(
                    if *written {
                        "The rootfs is incomplete. Do not start the player from it: run the same write again (a new mask-ROM session is fine)."
                    } else {
                        "Nothing was written; the Disc still has its previous system."
                    }
                    .into(),
                );
            }
            None => {}
        }
        let new = self.log_added.min(self.log.len());
        for line in self.log.range(self.log.len() - new..) {
            self.log_model.push(line.as_str().into());
        }
        self.log_added = 0;
        while self.log_model.row_count() > self.log.len() {
            self.log_model.remove(0);
        }
    }
}

fn percent(p: Option<(u64, u64)>) -> Option<u64> {
    p.and_then(|(d, t)| (d * 100).checked_div(t))
}

fn image_info(img: Option<(&Image, &str)>) -> ImageInfo {
    match img {
        Some((img, release)) => ImageInfo {
            desc: img.describe().into(),
            release: release.into(),
            path: img.path.display().to_string().into(),
            sha: format!("sha256 {}", img.sha256).into(),
        },
        None => ImageInfo::default(),
    }
}

fn run_job(action: Action, image: Option<Image>, zip: Option<PathBuf>, rep: &Reporter) -> Result<String, Error> {
    match action {
        Action::Install => {
            let img = image.ok_or_else(|| Error::Image("no image".into()))?;
            let out = session::run(session::Job::Write { image: &img, skip_same: true }, rep)?;
            Ok(format!("{}\n\n{AFTER_FULL_WRITE}", out.summary))
        }
        Action::Restore => {
            let path = stock::image(zip.as_deref(), rep)?;
            let img = image::open(&path)?;
            let out = session::run(session::Job::Write { image: &img, skip_same: true }, rep)?;
            Ok(format!("{}\n\n{AFTER_FULL_WRITE}", out.summary))
        }
        Action::Update => {
            let img = image.ok_or_else(|| Error::Image("no image".into()))?;
            let s = update::update(&img, None, rep)?;
            Ok(format!("{s}\n\nThe player now runs the new version and starts it from the NAND from now on."))
        }
    }
}

type App = Rc<RefCell<Flasher>>;

fn handler(ui: &AppWindow, app: &App, f: impl Fn(&mut Flasher) + 'static) -> impl Fn() + 'static {
    let (weak, app) = (ui.as_weak(), app.clone());
    move || {
        let Some(ui) = weak.upgrade() else { return };
        let mut fl = app.borrow_mut();
        f(&mut fl);
        fl.sync(&ui);
    }
}

fn pick_file(ui: &AppWindow, app: &App, zip: bool) -> impl Fn() + 'static {
    let (weak, app) = (ui.as_weak(), app.clone());
    move || {
        if app.borrow().busy {
            return;
        }
        let dialog = if zip {
            rfd::AsyncFileDialog::new().set_title("Choose FiiO's V2.57 update").add_filter("FiiO update (zip)", &["zip"])
        } else {
            rfd::AsyncFileDialog::new().set_title("Choose a discfw image").add_filter("discfw image (*.squashfs)", &["squashfs"])
        };
        let (weak, app) = (weak.clone(), app.clone());
        let _ = slint::spawn_local(async move {
            let Some(file) = dialog.pick_file().await else { return };
            let path = file.path().to_path_buf();
            let mut fl = app.borrow_mut();
            if zip {
                fl.stock_zip = Some(path);
            } else {
                fl.open_image(path);
            }
            if let Some(ui) = weak.upgrade() {
                fl.sync(&ui);
            }
        });
    }
}

fn window(initial: Option<PathBuf>) -> Result<(), slint::PlatformError> {
    let ui = AppWindow::new()?;
    let _ = slint::set_xdg_app_id("discfw-flasher");
    ui.set_version(crate::VERSION.into());
    ui.set_repo(release::REPO.into());
    ui.set_has_pkexec(udev::has_pkexec());
    let log_model = Rc::new(VecModel::default());
    ui.set_log(log_model.clone().into());
    let app: App = Rc::new(RefCell::new(Flasher::new(log_model)));
    if let Some(p) = &initial {
        let mut fl = app.borrow_mut();
        fl.action = Action::Install;
        fl.screen = Screen::Source;
        fl.source = Source::File;
        fl.file = fl.check(image::open(p));
    }

    ui.on_choose({
        let (weak, app) = (ui.as_weak(), app.clone());
        move |action| {
            let Some(ui) = weak.upgrade() else { return };
            let mut fl = app.borrow_mut();
            fl.choose(action);
            fl.sync(&ui);
        }
    });
    ui.on_back(handler(&ui, &app, Flasher::back));
    ui.on_set_source({
        let (weak, app) = (ui.as_weak(), app.clone());
        move |source| {
            let Some(ui) = weak.upgrade() else { return };
            let mut fl = app.borrow_mut();
            fl.set_source(source);
            fl.sync(&ui);
        }
    });
    ui.on_set_channel({
        let (weak, app) = (ui.as_weak(), app.clone());
        move |channel| {
            let Some(ui) = weak.upgrade() else { return };
            let mut fl = app.borrow_mut();
            fl.set_channel(channel);
            fl.sync(&ui);
        }
    });
    ui.on_download(handler(&ui, &app, Flasher::download_latest));
    ui.on_cancel_download(handler(&ui, &app, |fl| {
        if let Some(r) = &fl.fetching {
            r.cancel();
        }
    }));
    ui.on_next(handler(&ui, &app, Flasher::next));
    ui.on_pick_image(pick_file(&ui, &app, false));
    ui.on_pick_zip(pick_file(&ui, &app, true));
    ui.on_start(handler(&ui, &app, Flasher::start));
    ui.on_cancel(handler(&ui, &app, |fl| {
        if let Some(r) = &fl.reporter {
            r.cancel();
        }
    }));
    ui.on_install_udev(handler(&ui, &app, Flasher::install_udev));
    ui.on_copy_udev(handler(&ui, &app, Flasher::copy_udev));
    #[cfg(windows)]
    ui.on_bind_driver(handler(&ui, &app, Flasher::bind_driver));
    ui.on_again(handler(&ui, &app, |fl| {
        fl.latest = None;
        fl.file = None;
        fl.go(Screen::Home);
    }));
    ui.on_copy_log(handler(&ui, &app, |fl| {
        let text = fl.log.iter().map(String::as_str).collect::<Vec<_>>().join("\n");
        let _ = fl.copy(text);
    }));
    ui.on_open_repo(|| {
        let _ = open::that_detached(format!("https://github.com/{}", release::REPO));
    });

    app.borrow_mut().sync(&ui);
    let timer = Timer::default();
    timer.start(TimerMode::Repeated, Duration::from_millis(100), {
        let (weak, app) = (ui.as_weak(), app.clone());
        move || {
            let Some(ui) = weak.upgrade() else { return };
            let mut fl = app.borrow_mut();
            if fl.tick() {
                fl.sync(&ui);
            }
        }
    });
    ui.run()
}

pub fn run(initial: Option<PathBuf>) {
    if let Err(e) = window(initial) {
        eprintln!("discfw-flasher: cannot open a window ({e}); use the command line (discfw-flasher --help)");
        std::process::exit(1);
    }
}
