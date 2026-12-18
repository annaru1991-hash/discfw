import os
import shutil

import pytest

from harness.clients import Mpd
from harness.ui import PAUSE, PLAY

pytestmark = pytest.mark.ui


TOP = ["Alpha Band", "Beta Duo", "Cue Artist", "Délta Ünicode", "Folders", "Gamma Solo", "Long", "Various Artists"]
FIRST_LIGHT = [f"Alpha Band/First Light/{f}" for f in
               ("01 Dawn.flac", "02 Morning Road.flac", "03 High Noon.flac", "04 Dusk.flac")]
DIR_MENU = ["Play", "Shuffle", "Add to queue", "Create playlist", "Add to playlist…", "Rescan folder", "Path"]
FILE_MENU = ["Play from here", "Add to queue", "Path"]
ONCE = pytest.mark.stack(settings={"play.order": "once"})


def texts(ui):
    return ui.rows().texts()


def title_menu(ui):
    t = next(t for t in ui.targets() if t.kind == "label" and t.y < 70)
    ui.tap(t.x, t.y)
    assert ui.state()["modalk"] == "menu"
    return texts(ui)


def pick(ui, item):
    ui.tap_row(item)


def first_light(stack, ui):
    ui.folder(f"{stack.music}/Alpha Band/First Light")
    return ui.state()


def idle_on(stack, what):
    m = Mpd(stack.mpd.path)
    m.connect()
    m.sock.sendall(f"idle {what}\n".encode())
    return m


def idle_changes(m):
    out = []
    while (line := m._line()) != "OK":
        out.append(line)
    m.close()
    return out


def test_root_lists_top_folders(stack, ui):
    ui.goto("folders")
    st = ui.state()
    assert (st["nav"], st["view"]) == ("home>folders", stack.music)
    assert texts(ui) == TOP
    assert [t.text for t in ui.targets() if t.y < 70] == ["SD card"]


def test_nested_folders_open_and_back_to_parent(stack, ui):
    ui.goto("folders")
    ui.tapt("Folders")
    assert ui.state()["view"] == f"{stack.music}/Folders"
    assert texts(ui) == ["A", "Empty"]
    for name in ("A", "B", "C"):
        ui.tapt(name)
    assert ui.state()["view"] == f"{stack.music}/Folders/A/B/C"
    assert texts(ui) == ["deep.flac"]
    for parent in ("Folders/A/B", "Folders/A", "Folders", ""):
        ui.back()
        assert ui.state()["view"] == f"{stack.music}/{parent}".rstrip("/")
    ui.back()
    assert ui.state()["nav"] == "home"


def test_empty_folder_shows_empty_text(stack, ui):
    ui.folder(f"{stack.music}/Folders")
    ui.tapt("Empty")
    st = ui.state()
    assert (st["view"], st["list"]) == (f"{stack.music}/Folders/Empty", 0)
    assert "No music here" in ui.texts()


def test_non_audio_files_are_hidden(stack, ui):
    ui.folder(f"{stack.music}/Folders")
    assert "notes.txt" not in texts(ui)
    ui.folder(f"{stack.music}/Alpha Band/First Light")
    assert texts(ui) == [os.path.basename(u) for u in FIRST_LIGHT]
    ui.goto("folders")
    assert "EQ" not in texts(ui)


def test_title_menu_items(stack, ui):
    first_light(stack, ui)
    assert title_menu(ui) == DIR_MENU
    assert ui.state()["modalt"] == "First Light"
    ui.back()
    ui.folder(stack.music)
    assert title_menu(ui) == DIR_MENU
    assert ui.state()["modalt"] == "SD card"


@ONCE
def test_title_play_queues_folder_and_opens_now_playing(stack, ui, mpd):
    first_light(stack, ui)
    title_menu(ui)
    pick(ui, "Play")
    assert ui.state()["nav"] == "home>folders>nowplaying"
    st = mpd.status()
    assert (st["state"], st["song"], st["random"], st["single"]) == ("play", "0", "0", "1")
    assert mpd.queue_files() == FIRST_LIGHT


def test_title_shuffle_plays_folder_in_random_order(stack, ui, mpd):
    first_light(stack, ui)
    title_menu(ui)
    pick(ui, "Shuffle")
    ui.wait_nav("nowplaying")
    st = mpd.wait(lambda s: s["state"] == "play", what="playing")
    assert st["random"] == "1"
    assert sorted(mpd.queue_files()) == FIRST_LIGHT


def test_title_add_to_queue_appends(stack, ui, mpd):
    mpd.cmd('add "Long/Long Song.flac"')
    first_light(stack, ui)
    n = ui.state()["toastn"]
    title_menu(ui)
    pick(ui, "Add to queue")
    assert ui.wait_toast(n)["toast"] == "Added 4 to queue"
    assert mpd.queue_files() == ["Long/Long Song.flac", *FIRST_LIGHT]
    assert mpd.status()["state"] == "stop"
    assert ui.state()["nav"] == "home>folders"


def test_title_create_playlist_names_it_after_the_folder(stack, ui, mpd):
    name = "Alpha Band∕First Light"
    first_light(stack, ui)
    n = ui.state()["toastn"]
    title_menu(ui)
    pick(ui, "Create playlist")
    assert ui.wait_toast(n)["toast"] == f'Created playlist "{name}" (4)'
    assert mpd.playlists() == [name]
    assert mpd.playlist(name) == FIRST_LIGHT
    assert os.path.exists(stack.path("data", "mpd", "playlists", f"{name}.m3u"))


def test_create_playlist_twice_numbers_the_name(stack, ui, mpd):
    ui.folder(f"{stack.music}/Long")
    for name in ("Long", "Long (2)"):
        n = ui.state()["toastn"]
        title_menu(ui)
        pick(ui, "Create playlist")
        assert ui.wait_toast(n)["toast"] == f'Created playlist "{name}" (1)'
    assert sorted(mpd.playlists()) == ["Long", "Long (2)"]
    assert mpd.playlist("Long (2)") == ["Long/Long Song.flac"]


def test_title_add_to_loaded_playlist(stack, ui, mpd):
    mpd.cmd('playlistadd "Mix" "Long/Long Song.flac"')
    ui.goto("playlists")
    ui.hold_row("Mix")
    pick(ui, "Play")
    first_light(stack, ui)
    items = title_menu(ui)
    assert items == [*DIR_MENU[:5], 'Add to "Mix"', *DIR_MENU[5:6], "Go to playing track", "Path"]
    n = ui.state()["toastn"]
    pick(ui, 'Add to "Mix"')
    assert ui.wait_toast(n)["toast"] == 'Added 4 to "Mix"'
    assert mpd.playlist("Mix") == ["Long/Long Song.flac", *FIRST_LIGHT]
    assert mpd.queue_files() == ["Long/Long Song.flac", *FIRST_LIGHT]


def test_title_add_to_playlist_new_then_existing(stack, ui, mpd):
    first_light(stack, ui)
    title_menu(ui)
    pick(ui, "Add to playlist…")
    st = ui.state()
    assert (st["modalk"], st["modalt"]) == ("menu", "Add to playlist")
    assert texts(ui)[0].endswith("New playlist…")
    ui.row(0)
    st = ui.state()
    assert (st["modalk"], st["modalt"]) == ("text", "New playlist")
    n = st["toastn"]
    ui.type("Road Trip")
    assert ui.wait_toast(n)["toast"] == 'Created playlist "Road Trip" (4)'
    assert mpd.playlist("Road Trip") == FIRST_LIGHT
    title_menu(ui)
    pick(ui, "Add to playlist…")
    assert texts(ui)[1:] == ["Road Trip"]
    n = ui.state()["toastn"]
    pick(ui, "Road Trip")
    assert ui.wait_toast(n)["toast"] == 'Added 4 to "Road Trip"'
    assert mpd.playlist("Road Trip") == FIRST_LIGHT * 2


@pytest.mark.stack(copy_music=True)
def test_title_rescan_folder_updates_database(stack, ui, mpd):
    dawn = f"{stack.music}/Alpha Band/First Light/01 Dawn.flac"
    shutil.copy(dawn, f"{stack.music}/Alpha Band/First Light/05 Extra.flac")
    shutil.copy(dawn, f"{stack.music}/Beta Duo/Twin Peaks/09 Outside.flac")
    first_light(stack, ui)
    title_menu(ui)
    watch = idle_on(stack, "update")
    n = ui.state()["toastn"]
    pick(ui, "Rescan folder")
    assert ui.wait_toast(n)["toast"] == "Scanning…"
    assert "changed: update" in idle_changes(watch)
    mpd.wait_updated()
    assert mpd.records('find file "Alpha Band/First Light/05 Extra.flac"')
    assert not mpd.records('find file "Beta Duo/Twin Peaks/09 Outside.flac"')


def test_title_path_shows_folder_path(stack, ui):
    first_light(stack, ui)
    title_menu(ui)
    pick(ui, "Path")
    st = ui.state()
    assert (st["modalk"], st["modalt"]) == ("info", "Path")
    assert f"{stack.music}/Alpha Band/First Light" in ui.texts("top")
    ui.back()
    assert ui.state()["modal"] == 0


def test_title_go_to_playing_track(stack, ui, mpd):
    mpd.cmd('add "Long/Long Song.flac"')
    mpd.cmd("play 0")
    ui.goto("folders")
    ui.wait(lambda s: s["title"] == "Long Song", what="song in UI")
    assert title_menu(ui) == [*DIR_MENU[:-1], "Go to playing track", "Path"]
    pick(ui, "Go to playing track")
    assert ui.state()["view"] == f"{stack.music}/Long"
    assert [r.text for r in ui.rows().items if r.active] == ["Long Song.flac"]


def test_playing_folder_is_marked_active(stack, ui, mpd):
    mpd.cmd('add "Long/Long Song.flac"')
    mpd.cmd("play 0")
    ui.goto("folders")
    ui.wait(lambda s: s["title"] == "Long Song", what="song in UI")
    assert [r.text for r in ui.rows().items if r.active] == ["Long"]


@ONCE
def test_folder_hold_menu(stack, ui, mpd):
    ui.folder(f"{stack.music}/Alpha Band")
    ui.holdt("Second Wind")
    st = ui.state()
    assert (st["modalk"], st["modalt"]) == ("menu", "Second Wind")
    assert texts(ui) == DIR_MENU
    pick(ui, "Play")
    assert ui.state()["nav"] == "home>folders>nowplaying"
    assert mpd.status()["song"] == "0"
    assert mpd.queue_files() == [f"Alpha Band/Second Wind/0{i} {t}.mp3" for i, t in
                                     ((1, "Gust"), (2, "Breeze"), (3, "Gale"))]


def test_folder_hold_add_to_queue_includes_subfolders(stack, ui, mpd):
    ui.folder(f"{stack.music}/Folders")
    ui.holdt("A")
    n = ui.state()["toastn"]
    pick(ui, "Add to queue")
    assert ui.wait_toast(n)["toast"] == "Added 2 to queue"
    assert mpd.queue_files() == ["Folders/A/B/C/deep.flac", "Folders/A/B/D/deeper.flac"]


def test_file_hold_menu_items_queue_and_path(stack, ui, mpd):
    first_light(stack, ui)
    ui.holdt("03 High Noon.flac")
    st = ui.state()
    assert (st["modalk"], st["modalt"]) == ("menu", "03 High Noon.flac")
    assert texts(ui) == FILE_MENU
    n = st["toastn"]
    pick(ui, "Add to queue")
    assert ui.wait_toast(n)["toast"] == "Added 1 to queue"
    assert mpd.queue_files() == [FIRST_LIGHT[2]]
    ui.holdt("03 High Noon.flac")
    pick(ui, "Path")
    assert ui.state()["modalk"] == "info"
    assert f"{stack.music}/{FIRST_LIGHT[2]}" in ui.texts("top")


@ONCE
def test_file_hold_play_from_here(stack, ui, mpd):
    first_light(stack, ui)
    ui.holdt("03 High Noon.flac")
    pick(ui, "Play from here")
    assert ui.state()["nav"] == "home>folders>nowplaying"
    assert mpd.queue_files() == FIRST_LIGHT
    assert mpd.current()["file"] == FIRST_LIGHT[2]


@ONCE
def test_tap_file_plays_folder_from_it(stack, ui, mpd):
    first_light(stack, ui)
    ui.tapt("02 Morning Road.flac")
    assert ui.state()["nav"] == "home>folders>nowplaying"
    assert mpd.queue_files() == FIRST_LIGHT
    assert mpd.current()["file"] == FIRST_LIGHT[1]
    assert ui.wait(lambda s: s["pos"] == 1, what="song position in UI")["title"] == "Morning Road"


def test_tap_playing_song_opens_now_playing_without_restart(stack, ui, mpd):
    ui.folder(f"{stack.music}/Long")
    ui.tapt("Long Song.flac")
    ui.wait_nav("nowplaying")
    st = mpd.wait(lambda s: s["state"] == "play" and float(s.get("elapsed", 0)) > 1.0, what="1 s played")
    ui.back()
    assert [r.text for r in ui.rows().items if r.active] == ["Long Song.flac"]
    ui.tapt("Long Song.flac")
    assert ui.state()["nav"] == "home>folders>nowplaying"
    now = mpd.status()
    assert now["songid"] == st["songid"]
    assert float(now["elapsed"]) >= float(st["elapsed"])
    mpd.cmd("pause 1")
    paused = mpd.wait(lambda s: s["state"] == "pause", what="paused")
    ui.wait(lambda s: s["state"] == PAUSE, what="pause in UI")
    ui.back()
    ui.tapt("Long Song.flac")
    assert ui.state()["nav"] == "home>folders>nowplaying"
    now = mpd.wait(lambda s: s["state"] == "play", what="resumed")
    assert now["songid"] == st["songid"]
    assert float(now["elapsed"]) >= float(paused["elapsed"])
    assert ui.wait(lambda s: s["state"] == PLAY)["title"] == "Long Song"


@ONCE
@pytest.mark.patched_mpd
def test_cue_album_shows_its_tracks(stack, ui, mpd):
    ui.folder(f"{stack.music}/Cue Artist/Cue Album")
    assert texts(ui) == ["01. Cue One", "02. Cue Two", "03. Cue Three"]
    ui.tapt("02. Cue Two")
    assert ui.state()["nav"] == "home>folders>nowplaying"
    assert mpd.queue_files() == [f"Cue Artist/Cue Album/album.cue/track000{i}" for i in (1, 2, 3)]
    assert mpd.current()["Title"] == "Cue Two"


FOLDER, SONG, PLAYLIST = "62a0ea", "9a9a9a", "f5c04a"


@pytest.mark.stack(copy_music=True, files={"music/Folders/A/B/C/list.m3u": "deep.flac\n",
                                           "music/Folders/A/B/C/Scans/back.txt": "scan\n",
                                           "data/mpd/playlists/Mix.m3u": "Long/Long Song.flac\n"})
def test_icon_colors_tell_folders_songs_and_playlists_apart(stack, ui):
    ui.folder(f"{stack.music}/Folders/A/B/C")
    assert [(r.text, r.icon) for r in ui.rows().items] == [("Scans", FOLDER), ("deep.flac", SONG), ("list.m3u", PLAYLIST)]
    ui.folder(f"{stack.music}/Cue Artist/Cue Album")
    assert {r.icon for r in ui.rows().items} == {SONG}
    ui.goto("playlists")
    assert [(r.text, r.icon) for r in ui.rows().items] == [("Mix", PLAYLIST)]
    ui.goto("settings")
    assert {r.icon for r in ui.rows().items} == {None}
