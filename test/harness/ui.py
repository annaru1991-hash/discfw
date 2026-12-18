import os
import re
import time
from dataclasses import dataclass, field

from .proto import LineClient, ProtocolError

INT_FIELDS = {"modal", "shade", "locked", "screen", "mpd", "state", "pos", "qlen", "elapsed", "vol", "out", "jack", "cover",
              "lyrics", "synced", "cvpage", "lyrline", "lyrms", "depth", "toastn", "list", "first", "safe", "shutdown",
              "busy", "lockcov", "lockcovy", "cursor", "curx", "cury", "plimp"}
SIGNATURE = ("nav", "page", "view", "depth", "modalk", "modalt", "shade", "cvpage", "locked")
PLAY, STOP, PAUSE = 2, 1, 3


class UIError(ProtocolError):
    pass


@dataclass
class Row:
    i: int
    text: str
    sub: str
    right: str
    flags: set = field(default_factory=set)

    @property
    def header(self):
        return "header" in self.flags

    @property
    def active(self):
        return "active" in self.flags

    @property
    def disabled(self):
        return "disabled" in self.flags

    @property
    def icon(self):
        return next((f[5:] for f in self.flags if f.startswith("icon=")), None)


@dataclass
class Rows:
    items: list
    count: int
    first: int
    hold: bool

    def texts(self):
        return [r.text for r in self.items]

    def index(self, text):
        for r in self.items:
            if r.text == text:
                return r.i
        raise KeyError(f"no row {text!r} in {self.texts()}")

    def __getitem__(self, i):
        return self.items[i]

    def __len__(self):
        return len(self.items)


@dataclass
class Target:
    x: int
    y: int
    w: int
    h: int
    kind: str
    text: str


def unescape(s):
    return re.sub(r"\\(.)", lambda m: {"n": "\n", "t": "\t"}.get(m.group(1), m.group(1)), s)


class UI:
    def __init__(self, sock_path, shots_dir=None, timeout=15.0):
        self.c = LineClient(sock_path, timeout=timeout)
        self.shots_dir = shots_dir
        self.shot_seq = 0
        self.seen = set()
        self.auto_shots = shots_dir is not None

    def close(self):
        self.c.close()

    def raw(self, *words, timeout=None):
        return self.c.request(*words, timeout=timeout)

    def cmd(self, *words, timeout=None):
        r = self.raw(*words, timeout=timeout)
        if not r.ok:
            raise UIError(f"ui {' '.join(map(str, words))}: {r.last}")
        return r

    def state(self):
        st = self.cmd("state").kv
        return {k: int(v) if k in INT_FIELDS and re.fullmatch(r"-?\d+", v) else v for k, v in st.items()}

    def signature(self, st=None):
        st = st or self.state()
        return tuple(st.get(k) for k in SIGNATURE)

    def idle(self, ms=10000):
        r = self.raw("idle", ms, timeout=ms / 1000 + 5)
        if not r.ok:
            raise UIError(f"ui idle: {r.last}")
        self._after()

    def _after(self):
        if not self.auto_shots:
            return
        sig = self.signature()
        if sig not in self.seen:
            self.seen.add(sig)
            self.shot("-".join(str(p) for p in sig if p not in ("", None, 0, -1)))

    def shot(self, name):
        if not self.shots_dir:
            return None
        os.makedirs(self.shots_dir, exist_ok=True)
        self.shot_seq += 1
        safe = re.sub(r"[^A-Za-z0-9._>-]+", "_", name)[:80].replace(">", "~")
        path = os.path.join(self.shots_dir, f"{self.shot_seq:03d}-{safe}.png")
        self.cmd("shot", path)
        return path

    def gesture(self, *words):
        self.cmd(*words)
        self.idle()

    def tap(self, x, y):
        self.gesture("tap", x, y)

    def hold(self, x, y, ms=800):
        self.gesture("hold", x, y, ms)

    def swipe(self, x0, y0, x1, y1, ms=250):
        self.gesture("swipe", x0, y0, x1, y1, ms)

    def rotate(self, cx, cy, r, a0, a1):
        self.gesture("rotate", cx, cy, r, a0, a1)

    def holddrag(self, x0, y0, x1, y1, hold_ms):
        self.gesture("holddrag", x0, y0, x1, y1, hold_ms)

    def back(self):
        self.gesture("back")

    def home(self):
        self.gesture("home")

    def goto(self, name):
        self.gesture("goto", name)

    def page(self, page_id):
        self.gesture("page", page_id)

    def folder(self, path, select=None):
        self.gesture("folder", path, *([select] if select else []))

    def wake(self):
        self.cmd("wake")

    def _found(self, r, text, prefix):
        kv = {k: int(v) for k, v in r.kv.items()}
        if not prefix and not kv["exact"]:
            raise UIError(f"{text!r} matched only as a prefix")
        return kv

    def find(self, text, nth=0, prefix=False):
        r = self.raw("find", text, nth)
        return self._found(r, text, prefix) if r.ok else None

    def tapt(self, text, nth=0, prefix=False):
        r = self.cmd("tapt", text, nth)
        self.idle()
        return self._found(r, text, prefix)

    def holdt(self, text, nth=0, ms=800, prefix=False):
        r = self.cmd("holdt", text, nth, ms)
        self.idle()
        return self._found(r, text, prefix)

    def rows(self, start=0, n=0):
        r = self.raw("rows", start, n)
        if not r.ok:
            if r.error == "no list":
                return None
            raise UIError(f"ui rows: {r.last}")
        items = []
        for line in r.lines:
            i, text, sub, right, flags = line.split("\t")
            items.append(Row(int(i), unescape(text), unescape(sub), unescape(right), set(filter(None, flags.split(",")))))
        return Rows(items, int(r.kv["count"]), int(r.kv["first"]), r.kv["hold"] == "1")

    def row(self, n, how="tap", ms=800):
        r = self.cmd("row", n, how, ms)
        if how:
            self.idle()
        return {k: int(v) for k, v in r.kv.items()}

    def tap_row(self, text, nth=0):
        rows = self.rows()
        if rows is None:
            raise UIError(f"no list to find {text!r} in")
        matches = [r.i for r in rows.items if r.text == text]
        if len(matches) <= nth:
            raise UIError(f"no row {text!r} in {rows.texts()}")
        return self.row(matches[nth])

    def hold_row(self, text, nth=0, ms=800):
        rows = self.rows()
        matches = [r.i for r in rows.items if r.text == text] if rows else []
        if len(matches) <= nth:
            raise UIError(f"no row {text!r} in {rows.texts() if rows else None}")
        return self.row(matches[nth], "hold", ms)

    def targets(self):
        out = []
        for line in self.cmd("targets").lines:
            head, _, text = line.partition("\t")
            x, y, w, h, kind = head.split(" ")
            out.append(Target(int(x), int(y), int(w), int(h), kind, unescape(text)))
        return out

    def at(self, x, y):
        return self.cmd("at", x, y).kv

    def type(self, text):
        self.cmd("type", text)
        self.idle()

    def hid(self, *words):
        self.cmd("hid", *words)

    def dump(self, which="all", verbose=True):
        return self.cmd("dump", which, *(["-v"] if verbose else [])).lines

    def texts(self, which="all"):
        out = []
        for line in self.dump(which):
            if " invisible" in line.split(" text=")[0]:
                continue
            if " text=" in line:
                t = unescape(line.split(" text=", 1)[1])
                if t:
                    out.append(t)
        return out

    def wait(self, pred, timeout=10.0, what="condition"):
        deadline = time.monotonic() + timeout
        last = None
        while time.monotonic() < deadline:
            last = self.state()
            if pred(last):
                return last
            time.sleep(0.05)
        raise TimeoutError(f"timed out waiting for {what}; last state {last}")

    def wait_nav(self, suffix, timeout=10.0):
        return self.wait(lambda s: s["nav"].endswith(suffix), timeout, f"nav ending with {suffix!r}")

    def wait_modal(self, kind, timeout=10.0):
        return self.wait(lambda s: s["modalk"] == kind, timeout, f"modal {kind!r}")

    def wait_toast(self, since, timeout=10.0):
        return self.wait(lambda s: s["toastn"] > since, timeout, "a toast")
