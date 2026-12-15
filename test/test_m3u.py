import os
import shutil
import unicodedata
from urllib.parse import quote

import pytest

from harness.util import until

pytestmark = pytest.mark.ui

DAWN = "Alpha Band/First Light/01 Dawn.flac"
MORNING = "Alpha Band/First Light/02 Morning Road.flac"
RIGHT = "Beta Duo/Twin Peaks/02 Right.ogg"
LONG = "Long/Long Song.flac"
FROST = "Délta Ünicode/Ёлка/02 Мороз.m4a"
DEEP = "Folders/A/B/C/deep.flac"
NFD_URL = "file:///Users/me/Music/" + quote(unicodedata.normalize("NFD", FROST))

ROAD_TRIP = "\r\n".join([
    "#EXTM3U",
    "#EXTINF:3,Alpha Band - Dawn",
    "../Alpha Band/First Light/01 Dawn.flac",
    "C:\\Users\\me\\Music\\Beta Duo\\Twin Peaks\\02 Right.ogg",
    "/home/me/Music/Long/Long Song.flac",
    NFD_URL,
    "/home/me/Music/Nowhere/Gone.flac",
    "http://radio.example/stream.mp3",
]) + "\r\n"
ROAD_TRIP_SONGS = [DAWN, RIGHT, LONG, FROST]
MIX = "A/B/C/deep.flac\n../Long/Long Song.flac\nA/B/C/deep.flac\n"
IMPORT_BUTTONS = ["Cancel", "Import", "Import and open"]
EXISTS_BUTTONS = ["Cancel", "Merge", "Replace"]
ON_CARD = pytest.mark.stack(copy_music=True, files={"music/Playlists/Road Trip.m3u8": ROAD_TRIP})
MIX_IN_FOLDERS = {"music/Folders/mix.m3u": MIX}


def songs(ui):
    return [r.text for r in ui.rows().items if not r.header]


def buttons(ui):
    return [t.text for t in ui.targets() if t.kind == "button"]


def button(ui, text):
    t = next(t for t in ui.targets() if t.kind == "button" and t.text == text)
    ui.tap(t.x, t.y)


def toast(ui, text, timeout=15.0):
    return ui.wait(lambda s: s["toast"] == text, timeout, f"toast {text!r}")


def imported(mpd, name, timeout=15.0):
    return until(lambda: name in mpd.playlists(), f"playlist {name!r}", timeout)


def idle(ui):
    ui.wait(lambda s: s["plimp"] == 0, 15.0, "imports done")


def stored(stack, name):
    with open(stack.path("data", "mpd", "playlists", f"{name}.m3u")) as f:
        return f.read().splitlines()


def open_mix(stack, ui):
    ui.folder(f"{stack.music}/Folders")
    assert ui.rows().texts() == ["A", "Empty", "mix.m3u"]


def tap_mix(ui):
    ui.tap_row("mix.m3u")
    st = ui.wait_modal("confirm")
    assert st["modalt"] == 'Import playlist "mix"?'
    assert buttons(ui) == IMPORT_BUTTONS


@ON_CARD
def test_playlists_folder_is_imported_at_start(stack, ui, mpd):
    imported(mpd, "Road Trip")
    assert mpd.playlist("Road Trip") == ROAD_TRIP_SONGS
    toast(ui, 'Imported playlist "Road Trip" from the card (2 songs not found)')
    ui.goto("playlists")
    assert ui.rows().texts() == ["Road Trip"]
    ui.tap_row("Road Trip")
    ui.wait_nav("playlist")
    assert songs(ui) == ["Dawn", "Right", "Long Song", "Мороз"]


@pytest.mark.stack(copy_music=True, files={
    "music/playlists/Mix.m3u": "../Long/Long Song.flac\n",
    "music/playlists/Both.m3u": "../Long/Long Song.flac\n",
    "music/playlists/Both.m3u8": "../Alpha Band/First Light/02 Morning Road.flac\n",
    "music/playlists/._Hidden.m3u": "../Long/Long Song.flac\n",
    "music/playlists/Sub/Deep.m3u": "../../Long/Long Song.flac\n",
    "music/playlists/None.m3u": "/pc/Music/Nothing/Here.flac\n",
    "data/mpd/playlists/Mix.m3u": f"{DAWN}\n",
})
def test_existing_names_dotfiles_and_subfolders_are_skipped(stack, ui, mpd):
    imported(mpd, "Both")
    idle(ui)
    assert sorted(mpd.playlists()) == ["Both", "Mix"]
    assert mpd.playlist("Mix") == [DAWN]
    assert mpd.playlist("Both") == [MORNING]
    toast(ui, 'Imported playlist "Both" from the card')


@pytest.mark.stack(copy_music=True, files={f"music/Playlists/P{i}.m3u": "../Long/Long Song.flac\n" for i in range(5)})
def test_one_toast_for_all_playlists_from_the_card(stack, ui, mpd):
    for i in range(5):
        imported(mpd, f"P{i}")
    st = toast(ui, "Imported 5 playlists from the card")
    assert st["toastn"] == 1


@ON_CARD
def test_deleted_playlist_comes_back_at_next_check(stack, ui, mpd):
    imported(mpd, "Road Trip")
    mpd.cmd('rm "Road Trip"')
    assert "Road Trip" not in mpd.playlists()
    mpd.cmd("update")
    mpd.wait_updated()
    imported(mpd, "Road Trip")
    assert mpd.playlist("Road Trip") == ROAD_TRIP_SONGS


@pytest.mark.stack(copy_music=True)
def test_new_file_on_the_card_is_imported_after_a_scan(stack, ui, mpd):
    extra = "Alpha Band/First Light/05 Extra.flac"
    shutil.copy(f"{stack.music}/{DAWN}", f"{stack.music}/{extra}")
    os.makedirs(f"{stack.music}/Playlists")
    with open(f"{stack.music}/Playlists/Later.m3u", "w") as f:
        f.write(f"../{extra}\n../{DAWN}\n")
    mpd.cmd("update")
    mpd.wait_updated()
    imported(mpd, "Later")
    assert mpd.playlist("Later") == [extra, DAWN]


@pytest.mark.stack(copy_music=True)
def test_unscanned_song_is_kept_by_path(stack, ui, mpd):
    extra = "Alpha Band/First Light/05 Extra.flac"
    shutil.copy(f"{stack.music}/{DAWN}", f"{stack.music}/{extra}")
    with open(f"{stack.music}/Folders/unscanned.m3u", "w") as f:
        f.write(f"../{extra}\n")
    ui.folder(f"{stack.music}/Folders")
    ui.tap_row("unscanned.m3u")
    ui.wait_modal("confirm")
    n = ui.state()["toastn"]
    button(ui, "Import")
    assert ui.wait_toast(n)["toast"] == 'Imported "unscanned" (1 song)'
    assert stored(stack, "unscanned") == [f"{stack.run}/sdfile/{extra}"]


@pytest.mark.stack(copy_music=True)
def test_cp1251_playlist_is_decoded(stack, ui, mpd):
    text = "#EXTINF:3,Снег — зимняя песня\r\nЁлка\\01 Снег.m4a\r\n#EXTINF:3,Мороз и солнце\r\nЁлка\\02 Мороз.m4a\r\n"
    with open(f"{stack.music}/Délta Ünicode/winter.m3u", "wb") as f:
        f.write(text.encode("cp1251"))
    ui.folder(f"{stack.music}/Délta Ünicode")
    ui.tap_row("winter.m3u")
    ui.wait_modal("confirm")
    n = ui.state()["toastn"]
    button(ui, "Import")
    assert ui.wait_toast(n)["toast"] == 'Imported "winter" (2 songs)'
    assert mpd.playlist("winter") == ["Délta Ünicode/Ёлка/01 Снег.m4a", FROST]


@pytest.mark.stack(copy_music=True, files=MIX_IN_FOLDERS)
def test_folders_tap_asks_before_import(stack, ui, mpd):
    open_mix(stack, ui)
    row = ui.rows().items[2]
    assert row.text == "mix.m3u"
    tap_mix(ui)
    button(ui, "Cancel")
    ui.wait(lambda s: s["modal"] == 0, what="dialog closed")
    idle(ui)
    assert "mix" not in mpd.playlists()
    tap_mix(ui)
    n = ui.state()["toastn"]
    button(ui, "Import")
    assert ui.wait_toast(n)["toast"] == 'Imported "mix" (3 songs)'
    assert mpd.playlist("mix") == [DEEP, LONG, DEEP]
    assert ui.state()["nav"] == "home>folders"


@pytest.mark.stack(copy_music=True, files=MIX_IN_FOLDERS)
def test_import_and_open_shows_the_playlist(stack, ui, mpd):
    open_mix(stack, ui)
    tap_mix(ui)
    button(ui, "Import and open")
    st = ui.wait_nav("folders>playlist")
    assert st["view"] == "mix"
    assert songs(ui) == ["Deep", "Long Song", "Deep"]


@pytest.mark.stack(copy_music=True, files=MIX_IN_FOLDERS)
def test_hold_menu_imports_or_shows_path(stack, ui, mpd):
    open_mix(stack, ui)
    ui.hold_row("mix.m3u")
    st = ui.wait_modal("menu")
    assert (st["modalt"], ui.rows().texts()) == ("mix.m3u", ["Import", "Import and open", "Path"])
    ui.tap_row("Path")
    assert f"{stack.music}/Folders/mix.m3u" in ui.texts("top")
    ui.back()
    ui.hold_row("mix.m3u")
    ui.wait_modal("menu")
    ui.tap_row("Import and open")
    ui.wait_nav("folders>playlist")
    assert mpd.playlist("mix") == [DEEP, LONG, DEEP]


@pytest.mark.stack(copy_music=True, files={**MIX_IN_FOLDERS, "data/mpd/playlists/mix.m3u": f"{LONG}\n{DAWN}\n"})
def test_existing_name_asks_merge_or_replace(stack, ui, mpd):
    open_mix(stack, ui)

    def choose(text):
        tap_mix(ui)
        button(ui, "Import")
        st = ui.wait(lambda s: s["modalt"] == '"mix" already exists', what="exists dialog")
        assert st["modalk"] == "confirm" and buttons(ui) == EXISTS_BUTTONS
        n = ui.state()["toastn"]
        button(ui, text)
        return n

    choose("Cancel")
    idle(ui)
    assert mpd.playlist("mix") == [LONG, DAWN]
    n = choose("Merge")
    assert ui.wait_toast(n)["toast"] == 'Added 1 song to "mix"'
    assert mpd.playlist("mix") == [LONG, DAWN, DEEP]
    n = choose("Merge")
    assert ui.wait_toast(n)["toast"] == 'No new songs for "mix"'
    assert mpd.playlist("mix") == [LONG, DAWN, DEEP]
    n = choose("Replace")
    assert ui.wait_toast(n)["toast"] == 'Imported "mix" (3 songs)'
    assert mpd.playlist("mix") == [DEEP, LONG, DEEP]


@pytest.mark.stack(copy_music=True, files={**MIX_IN_FOLDERS, "data/mpd/playlists/mix.m3u": f"{DAWN}\n"})
def test_loaded_playlist_follows_merge_and_replace(stack, ui, mpd):
    ui.goto("playlists")
    ui.hold_row("mix")
    ui.wait_modal("menu")
    ui.tap_row("Play")
    ui.wait_nav("nowplaying")
    assert mpd.queue_files() == [DAWN]
    open_mix(stack, ui)
    tap_mix(ui)
    button(ui, "Import")
    ui.wait(lambda s: s["modalt"] == '"mix" already exists', what="exists dialog")
    button(ui, "Merge")
    until(lambda: mpd.queue_files() == [DAWN, DEEP, LONG], "merged songs in the queue")
    ui.goto("playlists")
    assert [r.text for r in ui.rows().items if r.active] == ["mix"]
    open_mix(stack, ui)
    tap_mix(ui)
    button(ui, "Import")
    ui.wait(lambda s: s["modalt"] == '"mix" already exists', what="exists dialog")
    button(ui, "Replace")
    until(lambda: mpd.playlist("mix") == [DEEP, LONG, DEEP], "replaced playlist")
    assert mpd.queue_files() == [DAWN, DEEP, LONG]
    ui.goto("playlists")
    assert [r.text for r in ui.rows().items if r.active] == []


@pytest.mark.stack(copy_music=True, files={"music/Folders/A/B/C/list.m3u": "deep.flac\n"})
def test_playlist_files_are_not_music(stack, ui, mpd):
    ui.folder(f"{stack.music}/Folders/A/B/C")
    assert ui.rows().texts() == ["deep.flac", "list.m3u"]
    ui.tap_row("deep.flac")
    ui.wait_nav("nowplaying")
    queue = mpd.queue_files()
    assert queue[0] == DEEP and not [f for f in queue if f.endswith(".m3u")]


@pytest.mark.stack(copy_music=True, files={"music/Playlists/Gone.m3u": "/pc/Nothing/Here.flac\n"})
def test_folder_with_only_playlists_has_no_music(stack, ui, mpd):
    ui.folder(f"{stack.music}/Playlists")
    assert ui.rows().texts() == ["Gone.m3u"]
    ui.tap_row("Gone.m3u")
    ui.wait_modal("confirm")
    n = ui.state()["toastn"]
    button(ui, "Import")
    assert ui.wait_toast(n)["toast"] == "No songs of this playlist are on the card"
    assert "Gone" not in mpd.playlists()
