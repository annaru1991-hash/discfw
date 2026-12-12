import math

import pytest

from harness.util import until
from test_keyboard import open_new_playlist, typed

pytestmark = pytest.mark.ui

EV_SYN, EV_KEY, EV_REL = 0, 1, 2
REL_X, REL_Y, REL_WHEEL = 0, 1, 8
BTN_LEFT, BTN_RIGHT, BTN_SIDE = 0x110, 0x111, 0x113
KEY_ESC, KEY_BACKSPACE, KEY_ENTER, KEY_LEFTCTRL, KEY_LEFTSHIFT, KEY_SPACE, KEY_CAPSLOCK = 1, 14, 28, 29, 42, 57, 58
KEY_HOME, KEY_UP, KEY_PAGEUP, KEY_LEFT, KEY_END, KEY_DOWN, KEY_PAGEDOWN = 102, 103, 104, 105, 107, 108, 109

CODES = {" ": (KEY_SPACE, False), "!": (2, True)}
for row, first in (("qwertyuiop", 16), ("asdfghjkl", 30), ("zxcvbnm", 44)):
    for i, ch in enumerate(row):
        CODES[ch] = (first + i, False)
        CODES[ch.upper()] = (first + i, True)
for i, ch in enumerate("1234567890"):
    CODES[ch] = (2 + i, False)


class Mouse:
    def __init__(self, ui):
        self.ui = ui
        ui.hid("add", "mouse")

    def report(self, *events):
        for t, c, v in events:
            self.ui.hid("ev", "mouse", t, c, v)
        self.ui.hid("ev", "mouse", EV_SYN, 0, 0)

    def move(self, dx, dy):
        self.report((EV_REL, REL_X, dx), (EV_REL, REL_Y, dy))

    def to(self, x, y):
        st = self.ui.state()
        self.move(2 * (x - st["curx"]), 2 * (y - st["cury"]))
        st = self.ui.state()
        assert (st["curx"], st["cury"]) == (x, y)

    def button(self, down, code=BTN_LEFT):
        self.report((EV_KEY, code, int(down)))

    def click(self, x, y, code=BTN_LEFT):
        self.to(x, y)
        self.button(True, code)
        self.button(False, code)
        self.ui.idle()

    def drag(self, x0, y0, x1, y1, steps=10):
        self.to(x0, y0)
        self.button(True)
        for i in range(1, steps + 1):
            self.to(x0 + (x1 - x0) * i // steps, y0 + (y1 - y0) * i // steps)
        self.button(False)
        self.ui.idle()

    def wheel(self, notches):
        self.report((EV_REL, REL_WHEEL, notches))
        self.ui.idle()


class Keys:
    def __init__(self, ui):
        self.ui = ui
        ui.hid("add", "kbd")

    def ev(self, code, value):
        self.ui.hid("ev", "kbd", EV_KEY, code, value)

    def press(self, code, *mods):
        for m in mods:
            self.ev(m, 1)
        self.ev(code, 1)
        self.ev(code, 0)
        for m in mods:
            self.ev(m, 0)
        self.ui.idle()

    def type(self, text):
        for ch in text:
            code, shift = CODES[ch]
            self.press(code, *([KEY_LEFTSHIFT] if shift else []))


def all_songs(ui, mpd):
    mpd.cmd('add ""')
    ui.goto("queue")
    st = ui.state()
    assert st["list"] > 10
    return st


def test_cursor_shows_only_while_a_mouse_is_connected(ui):
    assert ui.state()["cursor"] == 0
    Mouse(ui)
    st = ui.state()
    assert (st["cursor"], st["curx"], st["cury"]) == (1, 180, 180)
    ui.hid("add", "kbd")
    ui.hid("del", "mouse")
    assert ui.state()["cursor"] == 0


def test_mouse_moves_half_a_pixel_per_count_and_stays_on_the_round_screen(ui):
    m = Mouse(ui)
    m.move(200, -101)
    st = ui.state()
    assert (st["curx"], st["cury"]) == (280, 130)
    m.move(1, 1)
    st = ui.state()
    assert (st["curx"], st["cury"]) == (280, 130)
    m.move(1, 0)
    st = ui.state()
    assert (st["curx"], st["cury"]) == (281, 130)
    m.move(4000, 4000)
    st = ui.state()
    assert 176 <= math.hypot(st["curx"] - 180, st["cury"] - 180) <= 179
    assert st["curx"] > 300 and st["cury"] > 300
    m.move(-8000, 0)
    st = ui.state()
    assert st["curx"] < 180 and math.hypot(st["curx"] - 180, st["cury"] - 180) <= 179


def test_cursor_shot(ui, mpd):
    all_songs(ui, mpd)
    m = Mouse(ui)
    m.to(200, 150)
    ui.shot("cursor-on-list")
    m.to(20, 120)
    ui.shot("cursor-near-edge")
    ui.tapt("Queue")
    assert ui.state()["modal"] == 1
    m.to(150, 200)
    ui.shot("cursor-over-dialog")


def test_left_click_works_like_a_tap(ui):
    m = Mouse(ui)
    t = ui.find("Settings")
    m.click(t["x"], t["y"])
    assert ui.state()["nav"] == "home>settings"


def test_mouse_drag_from_left_edge_goes_back(ui):
    ui.tapt("Library")
    Mouse(ui).drag(4, 180, 140, 182)
    assert ui.state()["nav"] == "home"


def test_mouse_drag_from_top_opens_the_shade(ui):
    Mouse(ui).drag(180, 6, 180, 200)
    assert ui.state()["shade"] == 1


@pytest.mark.parametrize("button", [BTN_RIGHT, BTN_SIDE])
def test_right_and_back_buttons_go_back(ui, button):
    ui.tapt("Settings")
    m = Mouse(ui)
    m.click(180, 180, button)
    assert ui.state()["nav"] == "home"


def test_wheel_scrolls_the_list_under_the_cursor(ui, mpd):
    all_songs(ui, mpd)
    m = Mouse(ui)
    m.to(180, 220)
    m.wheel(-2)
    assert ui.state()["first"] == 2
    m.wheel(1)
    assert ui.state()["first"] == 1
    m.wheel(5)
    assert ui.state()["first"] == 0


def test_mouse_does_nothing_while_the_screen_is_off(ui, dsys):
    ui.goto("queue")
    m = Mouse(ui)
    m.to(180, 300)
    m.button(True)
    dsys.cmd("screen", "off")
    ui.wait(lambda s: s["screen"] == 0, what="screen off in the UI")
    m.move(40, 0)
    m.button(True, BTN_RIGHT)
    m.button(False, BTN_RIGHT)
    assert ui.state()["curx"] == 180
    ui.wake()
    st = ui.wait(lambda s: s["screen"] == 1, what="screen on")
    assert st["nav"] == "home>queue"
    ui.idle()
    assert ui.state()["busy"] == 0


def test_typing_on_a_usb_keyboard_creates_playlist(ui, mpd):
    open_new_playlist(ui)
    k = Keys(ui)
    k.type("Ab1!")
    assert typed(ui) == "Ab1!"
    k.press(KEY_BACKSPACE)
    k.press(KEY_BACKSPACE)
    k.press(KEY_CAPSLOCK)
    k.type("cD")
    k.press(KEY_CAPSLOCK)
    assert typed(ui) == "AbCd"
    k.press(KEY_LEFT)
    k.press(KEY_LEFT)
    k.type("x")
    k.press(CODES["q"][0], KEY_LEFTCTRL)
    assert typed(ui) == "AbxCd"
    k.press(KEY_ENTER)
    assert ui.state()["modal"] == 0
    until(lambda: "AbxCd" in mpd.playlists(), "playlist AbxCd in MPD")


def test_escape_cancels_text_field_then_goes_back(ui, mpd):
    open_new_playlist(ui)
    k = Keys(ui)
    k.type("zz")
    k.press(KEY_ESC)
    st = ui.state()
    assert (st["modal"], st["nav"]) == (0, "home>playlists")
    k.press(KEY_ESC)
    assert ui.state()["nav"] == "home"
    assert "zz" not in mpd.playlists()


def test_arrow_keys_scroll_the_list(ui, mpd):
    st = all_songs(ui, mpd)
    k = Keys(ui)
    k.press(KEY_DOWN)
    k.press(KEY_DOWN)
    assert ui.state()["first"] == 2
    k.press(KEY_UP)
    assert ui.state()["first"] == 1
    k.press(KEY_PAGEDOWN)
    page = ui.state()["first"]
    assert page > 3
    k.press(KEY_PAGEUP)
    assert ui.state()["first"] == 1
    k.press(KEY_END)
    end = ui.state()["first"]
    assert end >= st["list"] - 7
    k.press(KEY_DOWN)
    assert ui.state()["first"] == end
    k.press(KEY_HOME)
    assert ui.state()["first"] == 0


def test_letters_without_a_text_field_do_nothing(ui, mpd):
    all_songs(ui, mpd)
    before = ui.signature()
    Keys(ui).type("abc 1")
    st = ui.state()
    assert ui.signature(st) == before
    assert st["first"] == 0


@pytest.mark.stack(settings={"lock.enabled": "1"})
def test_keyboard_does_nothing_on_the_lock_screen(stack, ui, dsys):
    ui.tapt("Settings")
    mark = stack.watch.mark()
    dsys.cmd("action", "lock")
    stack.watch.wait("screen", lambda kv: kv["state"] == "off", since=mark)
    ui.wait(lambda s: s["screen"] == 0, what="screen off in the UI")
    ui.wake()
    assert ui.wait(lambda s: s["screen"] == 1, what="screen on")["locked"] == 1
    k = Keys(ui)
    k.press(KEY_ESC)
    k.press(KEY_DOWN)
    st = ui.state()
    assert (st["locked"], st["nav"]) == (1, "home>settings")


def test_keys_and_mouse_wake_a_dimmed_screen(stack, ui, dsys):
    k, m = Keys(ui), Mouse(ui)
    for poke in (lambda: k.press(KEY_DOWN), lambda: m.move(10, 0)):
        mark = stack.watch.mark()
        dsys.set("power.performance.dim_s", "1")
        stack.watch.wait("screen", lambda kv: kv["state"] == "dim", since=mark, timeout=8)
        dsys.set("power.performance.dim_s", "0")
        mark = stack.watch.mark()
        poke()
        stack.watch.wait("screen", lambda kv: kv["state"] == "on", since=mark)
