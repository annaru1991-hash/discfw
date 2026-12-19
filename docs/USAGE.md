# How to use discfw

This page shows how to use the UI, the buttons, the settings, the network, Bluetooth and the command-line tools. The "On the player" commands run in the shell of the player: `scripts/disc-sh` over USB, or SSH. The `scripts/...` commands run on the PC, in this repository. For these commands, the player must have a USB connection to the PC.

## UI

- **Screens:** Home, Folders, Now playing, Queue, Playlists, Library, Settings.
- **Back:** swipe right from the left edge. This works on all screens, menus and dialogs, but not on the lock screen. A bulge at the edge shows the progress of the swipe.
- **Shade:** swipe down from the top edge.
  - The shade shows the current song, the player controls, the volume, the brightness, the Wi-Fi and Bluetooth toggles, Home and Settings.
  - Tap the current song to open Now playing.
  - Hold the Wi-Fi or Bluetooth toggle to open its settings.
- **Lock screen:** it shows when the screen comes on. The `lock.*` settings control it. Swipe up to unlock.
- **Long names:** they scroll automatically. `ui.marquee` sets which names scroll: all, only the song that plays, or off. To scroll a name manually, hold its row and drag sideways.
- **Current song:** tap it in a list to open Now playing. This works in Folders, Library, Queue and playlists. Playback continues from the current position. If the song is paused, it continues.
- **Now playing:** to seek, hold the cover and turn it. 1 full turn = 1 minute. `ui.cover_mode` sets the cover style: none, static, rotating or vinyl. Tap ≡ to open the menu.
- **Cover and lyrics:**
  - Tap the cover to show it full screen.
  - If the song has [lyrics](#lyrics), swipe left or tap the dots to show them. The view opens on the page that you saw last.
  - Synced lyrics scroll with playback. Drag them to read ahead. The automatic scroll starts again after 4 s.
  - Hold a line to seek to it.
  - To close the view, tap or swipe back.
  - "Lyrics" in the ≡ menu opens the lyrics page directly. "Song info" shows the source of the lyrics.
- **Screen rotation:** `ui.rotation` turns the picture and the touch input by 0°, 90°, 180° or 270°, as the stock firmware does. The boot logo and the buttons do not turn.
- **Accent color:** `ui.accent` sets the accent color: teal, cyan, blue, purple, pink, red, orange, amber or green. A change of `ui.accent` or `ui.font` restarts the UI.
- If the UI crashes 2 times in 10 s, it starts in safe mode.

### Folders

- The letter strip on the side scrolls the list to a first letter. Each folder keeps its scroll position.
- Hold a row to open its menu: play, shuffle, add to queue, create playlist, add to playlist. Shuffle starts at a random song.
- A folder that is not yet in the library plays immediately. The player adds it to the library in the background.
- `play.recursive`: the subfolders play after the songs of the folder, in the same sequence as on the screen.
- `play.through_folders` is on by default. It works with the play orders Sequential and "Sequential, no loop":
  - While the last song of a folder plays, the player adds the folder after it to the queue.
  - The player removes the folder that played from the queue.
  - At the end of the microSD card, Sequential starts again from the first folder. "Sequential, no loop" stops.

### Library

- The sections are:
  - Search.
  - Artists. `lib.artist_tag` sets the tag.
  - Albums.
  - Songs: all songs, by title.
  - Genres, Composers and Years.
  - Recently added.
  - Hi-res: songs above 48 kHz, or with 24-bit or 32-bit samples.
- The "Scan for changes" row shows the song count or the progress of the scan.
- An album is the album name plus the album artist. If there is no album artist, the player uses the artist.
- Search looks in the artist, album and title. It ignores the letter case only for Latin letters.
- Recently added uses the "added" time of MPD. After a full scan or a reset, it shows the songs in the sequence of the scan.
- To open the menu of a row, hold the row. To open the menu of the list, tap the title. The menus have: play, shuffle, add to queue, add to playlist, open folder.
- Hold Songs, Recently added or Hi-res to open a menu for all of their songs.

### Queue and playlists

- The playlists are MPD stored playlists. Each playlist has its own play order.
- The queue holds a maximum of 65,536 songs.
- The Queue and the playlists load 100 songs at a time while you scroll. A queue with the full library also opens immediately.
- Album or folder headers (`pl.group`) show only for lists of 2,000 songs or fewer. Sort works for a maximum of 5,000 songs.
- Create playlist, or Add to playlist → New playlist, makes a playlist from a folder:
  - By default, the playlist keeps the sequence of the folder.
  - If `lib.playlist_sort` is Tags, the player sorts it by folder, disc and track number. This works for a maximum of 5,000 songs.
- Playlists from the Library are always in the sequence of album, disc and track.

#### Playlists from .m3u files

- The player imports each `.m3u` and `.m3u8` file in the `Playlists` folder at the root of the card. The playlist gets the file name without the extension. The player does this at start, when you put in a card and after each library scan.
  - If a playlist with that name exists, the player does not import the file. A playlist that you delete comes back at the next import, while its file is on the card.
  - The player ignores subfolders and files with names that start with a dot (`._Mix.m3u` from macOS). If `Mix.m3u` and `Mix.m3u8` are both there, `Mix.m3u8` is used.
- Folders shows `.m3u` and `.m3u8` files after the songs. Tap a file to import it: Import, or Import and open. Hold a file for the same actions and its path. If a playlist with that name exists, select one:
  - Merge: the player adds the songs that are not yet in the playlist, at the end.
  - Replace: the songs of the file replace the playlist.
- The player finds the songs also when the file was made on a computer or a phone:
  - Paths can be relative to the `.m3u` file, or absolute: `C:\Music\…`, `\\server\share\…`, `/home/…`, `/Users/…`, `/storage/…`, `file:///…` URLs.
  - The player compares the end of each path with the songs in the library. The file name must agree, and if more songs have that file name, also the folders above it. Letter case and accents count only when two songs differ in nothing else.
  - When a file name and the two folders above it agree, the player learns where the music folder of the computer is on the card and looks there first for the next songs. A song in another folder must then agree in the file name and two folders.
  - If no song has that file name, the player tries the name without the extension (a `.flac` file in the playlist finds the `.mp3` copy on the card).
  - A song on the card that is not yet in the library stays in the playlist by its path.
  - Lines with web addresses (`http://…`) are ignored. The player has no network playback.
  - Text encodings: UTF-8 (always for `.m3u8`), UTF-16 with a byte order mark, and older encodings such as Windows-1251 or 1252 (found automatically).
- The message after the import shows the number of songs that are not on the card.

## Buttons

The default actions:

| Button | Push | Push 2 times | Hold |
|---|---|---|---|
| Play | play or pause | next track | previous track |
| Volume + | volume up | next track | volume up, repeats |
| Volume − | volume down | previous track | volume down, repeats |
| Power | screen off or on | None | power off, after you release it |

- Each button, push type and screen state has its own setting: `keys.<play|volup|voldown|power>.<short|double|long>.<on|off>`. In the key, `on` means that the screen is on.
- Power has no `long` setting. If you hold Power for `keys.power_long_ms` (1.5–4 s), the player always powers off.
- The time settings are `keys.double_ms`, `keys.long_ms` and `keys.repeat_ms`.
- On the player, `discfw list keys.` shows these settings.
- `lock.buttons` (off by default): when the screen is locked, the Play button and the volume buttons do not operate. The Power button, the buttons of a USB DAC and the buttons of the headphones continue to operate.

## Keyboard and mouse

In Player mode, connect a USB keyboard or mouse to the USB-C port, directly or through a hub. The other modes do not accept them.

- **Mouse:**
  - While a mouse is connected, the screen shows a pointer.
  - The left button operates as a finger: push to select, hold for the menus, drag to scroll. A drag from the left edge goes back. A drag from the top opens the quick settings.
  - The right button and the back button on the side go back.
  - The wheel scrolls the list below the pointer.
- **Keyboard:**
  - In a text field, type with the US layout. Backspace, Delete, the arrow keys, Home and End edit the text. Enter is OK. Esc closes the field.
  - In a list, Up, Down, Page Up, Page Down, Home and End scroll.
  - Esc goes back.
  - There is no navigation from item to item. Use the touch screen or the mouse.
- **Media keys** on a keyboard or on a USB DAC control playback, also when the screen is off. Refer to [External USB DAC](#external-usb-dac) for the keys.
- When the screen is off, the player ignores the keyboard and the mouse, but not the media keys. When the screen is dim, a key or a mouse movement makes it bright again.
- When the screen is locked, the player ignores the keyboard. The mouse can unlock the screen like a finger.

## Settings

The player keeps the settings in `/usr/data/discfw/settings`. The file has `key=value` lines, only for values that are different from the default. For the full list with ranges and choices, refer to [`src/common/settings_schema.c`](../src/common/settings_schema.c). Changes take effect immediately.

On the player:

```
discfw list [PREFIX]      # all settings, or those that start with PREFIX
discfw get KEY
discfw set KEY VALUE
discfw reset KEY
discfw cfg KEY            # read the file directly, without the daemon
```

Settings → About shows:

- The version and the git commit. A nightly build shows its build time in place of the version. `/etc/discfw-release` and `/etc/os-release` also have them.
- The source link. Tap it to show a QR code.
- The license.
- The kernel, the host name, the IP address, the Wi-Fi MAC address and the Bluetooth address.
- The uptime, the free memory and the storage.
- The FiiO parts that discfw uses, with their licenses.
- All open-source packages in the image, with their versions and licenses.

## Music and library

- Put music on a microSD card with exFAT or FAT32. Use a card reader, or [USB storage mode](#modes).
- The player mounts the microSD card read-only at `/media/sd`.
- For the formats, refer to [README](../README.md#status).
- The player plays PCM from 32 kHz to 384 kHz. MPD resamples other rates to 44.1 kHz.
- Folders shows M3U files to import. Refer to [Playlists from .m3u files](#playlists-from-m3u-files).
- The library is the MPD database in `/usr/data/discfw/mpd/`.
- `lib.scan` sets when MPD scans: when the microSD card changes (default), at each mount, or only manually.
- Scans run at low priority. No scan runs while the microSD card is out of the player.
- On the player:
  - `discfw library scan` scans new and changed files.
  - `discfw library rescan` scans all files.
  - `discfw library reset` deletes the database.
- Some updates add tags to `metadata_to_use` in `mpd-run`. After such an update, MPD builds the database again, once.
- The player keeps the queue, the position and the current folder when it powers off.

### ReplayGain

The player sets the level of each song from its ReplayGain tags. The player does not measure the loudness.

- Settings → Playback → ReplayGain (`play.replaygain`) has Off (the default), Track, Album and Auto. Auto uses the track gain in Shuffle and the album gain in the other play orders.
- The player reads the `REPLAYGAIN_*` tags. In Opus files, it reads only `R128_TRACK_GAIN` and `R128_ALBUM_GAIN`.
- A song without tags is louder than a song with tags. Add the tags to all songs.
- New tags apply at the next play. It is not necessary to scan the library again.
- A CUE image has 1 gain for all its tracks.
- If your folders do not contain albums, set ReplayGain to Track.

To add the tags to all songs on the card, use [rsgain](https://github.com/complexlogic/rsgain) on a Linux PC. Debian 13, Ubuntu 24.04 and Fedora have it in their repositories. rsgain uses each folder as 1 album. `CARD` is the folder where the PC mounts the card, for example `/run/media/USER/DISC`.

1. Put the card in a card reader. The USB storage mode of the player is slow (approximately 6 MB/s).
2. Add the tags to all songs on the card:
   ```
   rsgain easy -S -m MAX CARD
   ```
3. Add the R128 tags to the Opus files. `find` starts rsgain 1 time for each folder:
   ```
   find CARD -iname '*.opus' -execdir rsgain custom -a -s i -c p -o r {} +
   ```
4. After you add music to the card, do steps 2 and 3 again. `-S` skips the songs that have tags.

- In step 2, rsgain reads all files on the card. The first time, this takes approximately the same time as a copy of all music to the card.
- If you copy music to the card with rsync, use `-u`. Without `-u`, rsync replaces the songs with tags with the songs from the PC.
- To see the tags of a file: `ffprobe -v error -show_entries format_tags:stream_tags FILE | grep -i -E 'replaygain|r128'`.

### Crossfade

- Settings → Playback → Crossfade opens the Crossfade page. Its Crossfade row (`play.crossfade`) sets the overlap of two songs, from 0 to 12 s. With 0 (Off, the default), the songs play gapless, and the other rows on the page are gray and cannot be changed.
- Skip crossfade within albums (`play.crossfade_skip_album`, off by default) plays the next track of the same album gapless. Other song changes continue to fade.
- The next track of the same album has:
  - The same album tag. If the two songs have an album artist tag, this tag is also the same.
  - The next track number on the same disc, or track 1 on the next disc.
- The option does not apply to songs without an album tag or a track number.
- MPD does not crossfade a song that is shorter than 20 s. MPD also does not crossfade two songs with different sample rates, sample formats or numbers of channels.

#### MixRamp

MixRamp starts the next song where the current song becomes quiet and the next song becomes loud. Each song change gets its own overlap.

- Settings → Playback → Crossfade → MixRamp (`play.mixramp`, off by default). You can turn on MixRamp only when Crossfade is on.
- MixRamp level (`play.mixramp_db`, from −40 to 0 dB, default −17 dB; you can change it only when MixRamp is on) is the loudness where the two songs meet. 0 dB is the ReplayGain reference loudness. A higher level gives a longer overlap. With ReplayGain on, the level applies after ReplayGain.
- The player measures the end of each song and the start of the next song during playback. You do not have to prepare the music. If a song has `MIXRAMP_START` and `MIXRAMP_END` tags, the player uses the tags.
- The two songs overlap at full volume, without a fade. The overlap is 1 s shorter than the measured value. If no overlap is left, the songs play gapless.
- The Crossfade time does not limit the overlap. The player uses the Crossfade time only for a song that it cannot measure.
- The audio buffer limits the overlap: approximately 34 s for 16-bit 44.1 kHz, 16 s for 24-bit 44.1 kHz and 7 s for 24-bit 96 kHz.
- The player measures the last 20 s of a song and the start of the next song: approximately 12 s for 16-bit 44.1 kHz, 6 s for 24-bit 44.1 kHz and 3 s for 24-bit 96 kHz. If the next song becomes loud later, the songs play gapless.

### CUE sheets

- A CUE sheet can be a `.cue` file. It can also be a sheet in a music file of 10 minutes or longer.
- The tracks of the sheet replace the image file in Folders and in the Library.
- The player reads sheets that are not UTF-8 with the character set in `lib.cue_charset`. "Auto" selects Western or Cyrillic.
- The player reads sheets with these common errors:
  - An incorrect extension or letter case in FILE (`x.wav` for `x.flac`).
  - Renamed files.
  - Windows paths.
  - Quotes in titles.
  - "Gaps appended" sheets.
- If a file was already in the library, its embedded sheet shows after you run `discfw library rescan` once.

### Lyrics

The player reads lyrics only from the microSD card. It does not use the internet. Synced lyrics have priority over plain text. In each of the 2 kinds, a lyrics file next to the song has priority over tags.

- **Files:** `.lrc`, `.txt`, `.rtf` and `.htm` files.
  - The file has the name of the song file (`01 - Song.lrc`), or the title (`Song.txt`, `03. Song.rtf`, `Artist - Song.lrc`, `Song - Album.txt`).
  - The file is in the folder of the song, or in a `Lyrics`, `Text`, `LRC` or `Тексты` subfolder of it. 1 more folder level also works, for example `Scans/Lyrics`.
  - The file can also be in a parallel tree: `Album/Sound/CD1/03-Song.mp3` ↔ `Album/Text/CD1/03-Song.rtf`, or `Songs/trck0107.mp3` ↔ `Text/Book0107.rtf`.
  - The file can also be `<card>/Lyrics/Artist - Song.lrc` or `<card>/Lyrics/Artist/Song.lrc`.
- **Album documents:** a file with the lyrics of all songs. Examples: `Lyrics.txt`, `BAND LYRICS - Album.txt`, `Тексты.txt`, `lyrics.htm`, or a file with the name of the album. The player cuts the file at the heading of the song: `3. Song`, or the title on its own line.
- **Tags:**
  - ID3v2.2–2.4: `USLT`, synced `SYLT`, and `TXXX` LYRICS or UNSYNCEDLYRICS.
  - Vorbis comments in FLAC, Ogg and Opus: `LYRICS`, `UNSYNCEDLYRICS`.
  - MP4 `©lyr`, APEv2 `Lyrics`, Lyrics3, WMA `WM/Lyrics`, Matroska `LYRICS`.
  - ID3 in WAV and AIFF.
  - CUE images: `CUE_TRACKnn_LYRICS` for each track, or the synced lyrics of the image, cut to the track.
- **LRC:**
  - The player reads `[mm:ss.xx]` stamps. A line can have more than 1 stamp. The player also reads `[offset:]` and word stamps.
  - Lines with the same stamp show together, for example translations.
  - The player does not show credits and "pure music" placeholders.
- **Encodings:**
  - UTF-8, UTF-16 and UTF-32, with or without BOM.
  - Legacy code pages. The player finds the code page from the text:
    - Windows Cyrillic, KOI8-R, KOI8-U, DOS 866, ISO-8859-5.
    - Western (Windows, DOS 850), Central European, Greek, Turkish, Baltic.
    - Shift-JIS, EUC-JP, GBK, GB18030, Big5, Korean.
  - RTF and HTML files use the code pages that they declare.
  - If a file shows incorrect characters, set `lyrics.charset` (Settings → Library → Lyrics encoding). This setting also has Mac, DOS 437, Hebrew and Arabic.
- Chinese, Japanese and Korean text uses the Droid Sans Fallback font. The player shapes Arabic and Hebrew text and shows it from right to left.

## Wi-Fi

- On the player, go to Settings → Wi-Fi → Networks.
  - You can scan, connect, change the password, forget a network, use hidden networks and see the status.
  - When you connect, a keyboard opens for the password.
  - The player does not keep the password. It keeps only the WPA key that it calculates from the password.
- The status page shows the IP address and the host name `snowsky-disk-XXXX`. XXXX is the last 4 hex digits of the Wi-Fi MAC address.
- mDNS announces `snowsky-disk-XXXX.local` with the SSH, SFTP and MPD services. It also announces `_discfw._tcp` with the TXT records `model` and `version`. `version` is the release version, or the build time of a nightly build.
- `avahi-browse -rt _discfw._tcp` lists all players on the network.
- NTP sets the clock after each DHCP lease. `time.ntp` controls this. It is on by default.
- On the player: `discfw wifi status | scan | list | connect ssid=S [pass=P] [hidden=1] | forget ssid=S`.

## Firmware update over Wi-Fi

The player can download and install new versions from GitHub. It sends no request until you tap **Check for updates**.

1. Connect the player to Wi-Fi.
2. Go to Settings → About and tap **Version**.
3. Select the **Channel**:
   - **Stable**: releases. The player shows a release only if its version is newer than the installed version.
   - **Nightly**: the newest build of `master`. The player shows it only if it is newer than the installed build.
4. Tap **Check for updates**. If there is a newer version, the player asks you to install it. After a check, the Version row on the About page shows "Update available" until you change the channel or restart the player.
   - **What's new** (in that question and on the Version page) shows the changelog of the new version, as it is on GitHub. If GitHub has no changelog for that version, the button is not shown.
5. Tap **Install**. The battery must be at more than 40 %, or USB must be connected.

The **Changelog** row under **Installed** on the Version page shows the changes in each version, up to the installed one.

Then:

1. The player downloads the image (approximately 26 MB) to `/usr/data/discfw/boot` and checks its SHA-256.
2. The player restarts into the new version. It shows a disc and the progress in percent. Do not turn off the player. The screen stays on until the end.
   - **Trying the new version**: the new version operates for 30 seconds. A dot moves around the disc.
   - **Installing update**: the new version writes itself to the flash memory. Each part of the disc is a part of the firmware. Parts that changed show in the accent color. Parts that did not change show in gray.
   - **Checking the update**: the player reads all the parts again. Each part becomes brighter after the check.
3. The player restarts again and shows "Updated to …".

If the new version does not start in 5 minutes, the watchdog restarts the player into the old version, and the player shows "Update failed". If the battery goes below 40 % before the write, the player stops the update. If the write fails 3 times, the player continues to start the new version from `/usr/data`; write it with the flasher app.

If the player does not respond, hold **Power** for approximately 6 seconds.

On the player: `discfw ota status | check | install | cancel`.

## SSH and SFTP

- Connect with `ssh -4 root@snowsky-disk-XXXX.local`. Because the player has no IPv6, use `-4` or `AddressFamily inet`.
- **Password:**
  - Settings → Wi-Fi → SSH password (`net.ssh_password`) lets root log in with a password.
  - If it is empty (the default), only keys can log in.
  - The player keeps it as plain text in `settings`, as it does the MPD password.
  - The USB shell does not ask for it.
- **Keys:** there are 3 ways to add a key:
  - After you set the SSH password, run `ssh-copy-id -o AddressFamily=inet root@snowsky-disk-XXXX.local`.
  - Put the public key file, for example `id_ed25519.pub`, into the folder `SSH` on the microSD card. When the player mounts the microSD card, it adds all new keys from that folder. The player does not remove keys. To remove a key, delete its file from the microSD card. Then delete its line from `/usr/data/discfw/ssh/root/authorized_keys`.
  - On the PC, run `scripts/disc-ssh-key [PUBKEY]` over USB. The default key is `~/.ssh/id_ed25519.pub`, `id_ecdsa.pub` or `id_rsa.pub`.
- SFTP starts in `/root`. There are links to the microSD card (`sd`) and to the settings and state (`discfw`).
- With kio-zeroconf, KDE Dolphin shows the player under Network. On openSUSE, the package is `kdnssd`.
- `net.ssh` turns the SSH server on or off.

## MPD

- MPD listens on TCP port 6600 and on `/run/mpd.sock`. `net.mpd` controls the TCP port. `net.mpd_password` sets an optional password.
- Any MPD client can control the player.
- The volume is the MPD volume, and all clients control it. `audio.dac_range` (dB) and `audio.vol_max` map it to the DAC.
- The player keeps a separate volume for each output, each set of Bluetooth headphones and each external USB DAC.
- With Bluetooth absolute volume, or with the volume control of an external USB DAC, the MPD volume stays at 100 %. Refer to [Bluetooth headphones](#bluetooth-headphones) and [External USB DAC](#external-usb-dac).
- On the player: `mpc -h /run/mpd.sock status`.

## Bluetooth headphones

- On the player, go to Settings → Bluetooth → Devices. You can search, pair, connect, disconnect and forget.
- When you pair headphones, the player also marks them as trusted and connects them.
- The pair operation works only for 35 s after you start it on the player.
- When Bluetooth headphones connect, MPD switches to them. This does not occur while an [external USB DAC](#external-usb-dac) is connected.
- When the Bluetooth headphones disconnect, playback pauses. This prevents unexpected sound from the jack. `audio.pause_bt_loss` controls this. If it is off, playback continues on the internal DAC.
- `bt.autoreconnect` is on by default. When it is on:
  - When Bluetooth starts, the player connects the first paired headphones that are on.
  - After a lost link, BlueZ connects the headphones again.
  - After a restart of bluetoothd, discsys connects the headphones again.
- When `bt.autoreconnect` is off, the player does not connect by itself. Headphones can still connect to the player.
- A change of `bt.autoreconnect` restarts bluetoothd. This disconnects the headphones.
- **Headphone battery:** the status bar, the lock screen and the device list show it. A warning shows at 20 %.
  - Headphones send the battery level over the hands-free link (HFP). For this, `bt.battery` also opens an HFP link, with no call audio.
  - `bt.battery` is on by default. To use only A2DP, turn it off.
- **Headphone buttons (AVRCP):** play, pause, next track and previous track.
- **AVRCP metadata:** the player sends the title, artist, album, track number and duration of the current song to each connected AVRCP device. A car head unit shows them on its display, and the display follows each track change. Headphones and speakers ignore these data.
- **Absolute volume** (`bt.abs_volume`) is off by default.
  - The player sends the volume to the amplifier of the headphones over AVRCP (0–127). It does not scale the audio.
  - The volume buttons of the headphones change the volume of the player.
  - It starts approximately 3 s after the headphones connect, when they send their volume.
  - When you turn it on, the sound can be louder at the same percentage, because the software attenuation stops. Before you turn it on, decrease the volume.
  - The MPD volume for Bluetooth then stays at 100 %, and other MPD clients show 100. A volume that they set still goes to the headphones.
  - Headphones without absolute volume use software volume. The toast shows "no absolute volume".
  - When you turn the setting off, the player sets the headphones to full volume. Then it uses software volume again.
  - Devices → Details shows the state. On the player, use `discfw bt absvol`.

### Codecs

The default is "Best available": aptX HD, then aptX, then AAC, then SBC. It never selects LDAC or Opus. To select a different codec, hold the row of the headphones in Devices, then select Codec. The menu shows the codecs that the headphones support. Playback pauses for approximately 2 s while the codec changes.

The player keeps the codec for each set of headphones (`bt.codec.<MAC>` in `state`). The link runs at 48 kHz stereo. MPD resamples other rates. This lets tracks at different rates play without a gap.

| Codec | Quality |
|---|---|
| SBC | `bt.sbc_quality`: High (default, 345 kbps), XQ (452 kbps) or XQ+ (551 kbps). Not all headphones accept XQ+. |
| AAC | FDK AAC, 220 kbps |
| aptX, aptX HD | |
| LDAC | 48 kHz. `bt.ldac_quality`: Adaptive (default), High (990 kbps), Standard (660 kbps) or Mobile (330 kbps). Adaptive starts at 990 kbps. When the link is weak, it goes down to 330 kbps or lower. |
| Opus | |

A change of `bt.sbc_quality` or `bt.ldac_quality` restarts Bluetooth.

### Commands

- On the player: `discfw bt list | scan [SECS] | pair|connect|disconnect|forget MAC | codec MAC auto|SBC|AAC|aptX|aptX-HD|LDAC|Opus`.

## Modes

In addition to Player mode, there are 5 modes: USB storage, USB DAC, Bluetooth receiver, AirPlay receiver and RTP receiver. To go into a mode, the player restarts. There are 2 options:

- **Once:** after a restart or a power-off, the player is in Player mode again.
- **Always:** the player starts in that mode at each power-on, until you tap "Back to player".

To go into a mode, use Settings → System → USB storage…, USB DAC…, Bluetooth receiver…, AirPlay receiver… or RTP receiver…. On the player, you can also use `discfw mode storage|usbdac|btrx|airplay|rtp [once|always]`. `discfw mode player` goes back to Player mode.

- **USB storage:**
  - The PC sees the full microSD card as a removable drive, with read and write access.
  - The USB shell stays available. Nothing plays.
  - To go out of the mode, eject the drive on the PC. Then tap "Back to player".
  - In Once mode, the player also goes out of the mode when the PC ejects the drive or when you disconnect the cable.
  - After the mode, the player scans the library. `lib.scan_after_usb` controls this. It is on by default.
- **USB DAC:**
  - The player is a USB Audio Class 2 sound card, "discfw USB DAC": stereo, 32-bit, 32–384 kHz, no DSD.
  - The volume buttons and the slider on the screen set the volume of the internal DAC. The volume of the PC scales the signal.
  - The output goes to the internal DAC. With `audio.spdif`, it goes to S/PDIF. For S/PDIF, the player divides 352.8 and 384 kHz by 2.
  - This mode has no USB shell. Use SSH.
  - To go out of the mode, tap "Back to player".
- **Bluetooth receiver:** a phone plays through the player, as through Bluetooth headphones.
  - The codecs are SBC, AAC, aptX and aptX HD. LDAC is not available.
  - Bluetooth is always on in this mode. `bt.enabled` has no effect.
  - **To pair:** if no phone is paired yet, the player is visible for 3 minutes after the start. In other cases, tap "Pair a phone". Then select the name of the player on the phone. Paired phones connect without this step.
  - The screen shows the phone, the codec, the sample rate and the song from the phone. It also has previous, play and pause, and next buttons.
  - The Play button controls the phone in the same way: push, push 2 times, hold.
  - Only the internal DAC changes the level. The volume of the phone (absolute volume) and the buttons and slider of the player change the same level (`vol.btrx` in `state`).
  - If a second phone connects, it replaces the first phone. If headphones try to connect, the player disconnects them.
  - The output goes to the internal DAC, with the Headphones EQ preset of the active jack. With `audio.spdif`, it goes to S/PDIF, at the volume of the phone.
  - If you remove the headphone plug, the phone pauses (`audio.pause_jack_out`). The sleep timer also pauses the phone.
  - While a phone is connected, there is no idle power-off. The USB shell stays available.
  - On the player: `discfw bt visible on|off`.
- **AirPlay receiver:** a Mac, iPhone or iPad on the same Wi-Fi network plays through the player, as through an AirPlay 2 speaker. Refer to [AirPlay receiver](#airplay-receiver).
- **RTP receiver:** a Linux PC with PipeWire on the same Wi-Fi network plays through the player, as through a sound card. Refer to [RTP receiver](#rtp-receiver).
- On USB power, these modes do not power off when idle.

### AirPlay receiver

- The mode must have a saved Wi-Fi network, because it has no settings screens.
- In this mode, Wi-Fi is always on and Bluetooth is always off. `wifi.enabled` and `bt.enabled` have no effect.
- The player shows as "Snowsky Disc XXXX". XXXX is the end of its Wi-Fi MAC address. `net.airplay_name` (Settings → Wi-Fi → AirPlay name) changes the name.
- AirPlay 1 senders also work, for example the PipeWire RAOP sink on Linux (`pactl load-module module-raop-discover`).
- There is no password.
- The screen shows the name, the sender, the song and the Wi-Fi network. The song shows only from apps that send it, for example Music.
- **Volume:** there are 2 separate levels, as on all AirPlay speakers.
  - The buttons and the slider of the player set the headphone level (`vol.airplay` in `state`).
  - The slider of the sender attenuates below that level. The full slider gives the level of the player. Half gives ≈ −10 dB.
  - The slider of the sender does not change the volume of the player.
- Control playback on the sender. AirPlay 2 gives the receiver no remote control. For this reason, play, next and previous on the player show only a hint.
- The sleep timer ends the session.
- The output goes to the internal DAC, with the Headphones EQ preset of the active jack. With `audio.spdif`, it goes to S/PDIF.
- The rate is 44.1 kHz, as AirPlay sends it.
- Idle power-off occurs only while no sender plays. The USB shell stays available.
- On the player, `discfw airplay` shows the state.

Do a test with a Mac:

1. Put the Mac and the player on the same network:
   1. Connect the Mac and the player to the same Wi-Fi router. Do not use a guest network. Guest networks often isolate devices from each other.
   2. On the Mac, use only Wi-Fi. Disconnect all Ethernet adapters.
2. On the player, select Settings → System → AirPlay receiver… → Once. The player restarts and shows "Waiting for a Mac or iPhone".
3. Optional: do a check of the network.
   1. On the Mac, open Terminal: push ⌘ Space, type `Terminal`, then push Enter.
   2. Run `dns-sd -B _airplay._tcp local.`. A line with "Snowsky Disc XXXX" shows.
   3. Push Ctrl+C to stop the command.
   4. On a Linux PC, do the same check with `avahi-browse -rt _airplay._tcp`.
4. Send all sound of the Mac to the player:
   1. Click the Control Center icon. It shows 2 small switches, at the top right of the screen.
   2. Click the arrow or the AirPlay icon near Sound.
   3. Click "Snowsky Disc XXXX". You can also use Apple menu  → System Settings → Sound → Output.
   4. Play a sound, for example a video in Safari. The sound comes from the player approximately 2 s late. This delay is normal for this type of AirPlay stream.
   5. Set the headphone level with the buttons of the player. The volume keys of the Mac (F11, F12) attenuate below the level of the player.
   6. To go back, select Control Center → Sound → the speakers of the Mac.
5. Use the Music app:
   1. Play a song.
   2. Click the AirPlay button in the toolbar of the Music window. It shows a triangle under curved lines.
   3. Select "Snowsky Disc XXXX". The song title shows on the player.
   4. To play on the Mac and the player at the same time, also select the speakers of the Mac.
6. On an iPhone, select Control Center → AirPlay icon on the music card → "Snowsky Disc XXXX".
7. If there is a problem:
   - If the player is not in the list, make sure that both are on the same network. On the player, use `ip addr show wlan0`.
   - Then, on the player, look at `logread | grep -E 'avahi|nqptp|shairport'`.
   - If the Mac shows "Unable to connect", turn off the firewall of the Mac for a test (System Settings → Network → Firewall).
   - If Control Center shows the player but Music does not, go to System Settings → Privacy & Security → Local Network. Turn on Music.

On the player, `/usr/libexec/discfw-test/airplaytest.sh` does the same steps and checks each step. Run it over SSH.

### RTP receiver

A Linux PC with PipeWire sees the player as a sound output. It uses the PipeWire module `module-rtp-session`. The stream is uncompressed 24-bit PCM. It is bit-perfect when the PC does not change the samples. The PC must have 1 configuration file and no other software.

- The mode must have a saved Wi-Fi network.
- In this mode, Wi-Fi is always on and Bluetooth is always off. `wifi.enabled` and `bt.enabled` have no effect.
- The player announces 1 output for each sample rate over mDNS: "Snowsky Disc XXXX 44.1 kHz" and "… 48 kHz".
- `net.rtp_rates` (Settings → Wi-Fi → RTP sample rates) adds more rates. `hires` adds 88.2 and 96 kHz. `all` adds all rates up to 192 kHz.
- `net.rtp_name` changes the name.
- There is no password. Anyone on the network can play.
- The latency is `net.rtp_buffer_ms`: 100–1000 ms, 250 ms by default. The sound is late to the video by this time. If the sound stops for short periods on a busy Wi-Fi network, increase this value.
- The clock of the PC and the clock of the internal DAC are different by a few dozen ppm.
  - To follow the PC, the player sometimes drops or repeats 1 frame. At 50 ppm, this occurs approximately 2 times a second.
  - The output is bit-perfect only between these frames.
- **Volume:** the buttons and the slider of the player set the volume of the internal DAC (`vol.rtp` in `state`). For bit-perfect output, keep the volume of the PC at 100 %.
- Play or pause on the player holds the stream. The PC continues to send, but the player stays silent. The player stays silent until the next play or pause, or until the PC stops.
- Next and previous show a hint.
- If you remove the headphone plug (`audio.pause_jack_out`), the player also holds the stream. The sleep timer also holds it.
- The output goes to the internal DAC, with the Headphones EQ preset of the active jack. With `audio.spdif`, it goes to S/PDIF.
- Idle power-off occurs only while nothing plays. The USB shell stays available.
- On the player, `discfw rtp` shows the state. `discfw rtp stats` shows the counters of the receiver.

On the PC, do these steps once. They add the 48 kHz output of the player.

1. Save this text as `~/.config/pipewire/pipewire.conf.d/60-snowsky-disc.conf`:

   ```
   context.modules = [
       {   name = libpipewire-module-rtp-session
           args = {
               sess.media = "audio"
               stream.props = {
                   audio.format = "S24BE"
                   audio.rate = 48000
                   audio.channels = 2
                   node.group = "snowsky-disc"
               }
           }
       }
   ]
   ```

2. Run `systemctl --user restart pipewire`.

About the configuration:

- The module uses only the player output with the same format, rate and channels. The "… 44.1 kHz" output stays unused. The PC resamples 44.1 kHz files to 48 kHz.
- For bit-perfect 44.1 kHz or hi-res audio:
  - Add 1 module for each rate (`audio.rate = 44100`, `96000` …). Give each module its own `node.group`.
  - Add `context.properties = { default.clock.allowed-rates = [ 44100 48000 ] }`. This lets the graph change the rate.
  - For 176.4 and 192 kHz, also add `sess.min-ptime = 1` in `args`.
- Keep `node.group`, and give each module its own group.
  - Without `node.group`, the module puts all its nodes in 1 group with the name of the PC.
  - All nodes in a group run when 1 of them runs. An idle output then also sends silence.
  - The player can then follow the idle output, and not the output that plays.
- Do not use `pipewire.dummy` as the `node.group`. It is the group of the dummy driver. With it, the output sends a stream each time something uses that driver.
- A client, for example a level meter, can link the output to a real sound card. Then the output can move to the clock of that sound card. The player then synchronizes again, with a short gap.
- For bit-perfect output, these conditions are necessary:
  - The graph rate of the PC, the rate of the output and the rate of the file are the same.
  - The PC volume and the app volume are at 100 %.
  - Nothing else plays.
- The firewall must let mDNS through, for example with `firewall-cmd --permanent --add-service=mdns && firewall-cmd --reload`. Other ports are not necessary, because the player only replies to packets from the PC.
- These side effects cause no problem:
  - The module also announces the PC with its host name.
  - The player output also makes an unused input device on the PC.

Do a test:

1. On the player, select Settings → System → RTP receiver… → Once. The player restarts and shows "Waiting for a PC".
2. On the PC, open the sound settings. In a few seconds, they show "Snowsky Disc XXXX 48 kHz". `pactl list short sinks` and `wpctl status` also show it.
3. Select "Snowsky Disc XXXX 48 kHz".
4. Play a sound. The player shows "Playing from" and the name of the PC. `avahi-browse -rt _pipewire-audio._udp` shows what the player announces.
5. If the player is not in the list, do these checks:
   - Make sure that the PC and the player are on the same network, not on a guest network.
   - Make sure that the firewall of the PC lets mDNS through.
   - On the player, look at `logread | grep -E 'avahi|discrtp'`.
6. Go out of the mode, or power off the player normally. The PC removes the output immediately.

The player sends an mDNS goodbye before Wi-Fi stops. If the goodbye does not arrive, the PC keeps the output until its mDNS record expires, a maximum of 75 minutes. This occurs after an empty battery or a hard reset, or if the goodbye packet is lost. PipeWire has no timeout of its own.

On the player, `/usr/libexec/discfw-test/rtptest.sh [SOAK_MIN]` does the same steps and checks each step. Run it over SSH. With SOAK_MIN, it also prints the counters of the receiver each minute.

## Battery and power

- The battery indicator is at the top of the screen. Settings → Battery shows more data.
- The charge limit is `battery.limit` (50–100 %). While USB power is connected, the player starts to charge again when the charge level decreases by `battery.resume_drop` %.
- If a limit is set, the ⚡ button in the shade charges to 100 % once. After you disconnect USB power, the limit is active again. On the player: `discfw charge full|limit`.
- `battery.current` sets the charge current: normal (1.3 A) or reduced (0.6 A).
- `battery.temp_max` stops the charge above this battery temperature. The value 0 turns this function off. For more data, refer to [STOCK_KERNEL.md](STOCK_KERNEL.md#charger-sgm41513).
- **Low battery:** a warning shows at `power.lowbat_warn` %. At `power.lowbat_off` % or below `power.lowbat_mv`, a 30 s countdown starts. Then the player powers off.
- **Power profiles:**
  - `power.battery` and `power.charger` select saver, balanced, performance or custom.
  - `power.<profile>.*` sets the dim and off timeouts, idle power-off, Wi-Fi and Bluetooth off when unused, DAC power-down and animations.
  - `dac_off_s` powers the internal DAC down after that number of seconds without a DAC stream. The count also starts at boot.
  - The defaults of `dac_off_s` are: Saver and Balanced 60, Performance and Custom 0. 0 means never.
  - After a power-down, the first track starts approximately 1.3 s late, because the internal DAC does a full initialization.
- `wifi_idle_min` and `bt_idle_min`:
  - They turn Wi-Fi or Bluetooth off after that number of minutes without use, as the shade toggle does. 0 means never.
  - They work only in Player mode.
  - Wi-Fi is in use while an SSH, SFTP or MPD client is connected, or while its settings screen is open. MPD clients count only with `net.mpd`.
  - Bluetooth is in use while headphones are connected, while a search or a pair operation runs, or while its settings screen is open.
  - A toast tells you when a radio goes off. To turn the radio on again, use the shade.
- While no saved network is in range, Wi-Fi scans at intervals. The interval starts at 3 s and becomes 3 times longer each time, to a maximum of 5 min. This is `autoscan` in `wpa_supplicant.conf`. The player adds it when Wi-Fi starts.
- While the screen is off, the display engine also stops. This decreases the current by 3–4 mA.
- Standby is a clean power-off. At the next start, the player restores the queue, the position, the folder and the screen.
- **Sleep timer:** on the player, use `discfw sleep MIN`. `play.sleep_action` selects pause or power-off.
- On the player, `discctl battery` shows `cap mv ma temp limit skip state vbus stage cycles health typec ichg`.
- The states are `battery`, `charging`, `full`, `held`, `hot` and `idle`. `held` means that the charge stopped at the limit.

## DAC and outputs

- When you disconnect the last headphone plug (3.5 mm or 4.4 mm), playback pauses. `audio.pause_jack_out` controls this. It is on by default.
- When you connect the plug again, playback does not continue. This has no effect on Bluetooth.
- `audio.balance` sets the DAC balance. `audio.filter` and `audio.dre` set the digital filter and the DRE of the internal DAC.
- When the output changes to Bluetooth or to an external USB DAC, the internal DAC powers down immediately.
- **S/PDIF:**
  - `audio.spdif` sends coaxial S/PDIF out of the 3.5 mm jack, instead of analog audio.
  - To connect an external DAC, use a 3.5 mm to RCA coax cable.
  - Disconnect the headphones first.
  - The internal DAC is off, and the 4.4 mm jack is also silent.
  - The output is 24-bit, 44.1–192 kHz, at a fixed level. MPD resamples higher rates. The volume does not change the level.
  - A change of the setting restarts MPD.
- On the player, `discctl` sends commands to `discd`:

```
discctl status | rate HZ | mute | unmute | release | vol 0..255|+|- | volpct 0..100 | off | reload | watch | battery | charge full|limit | usbdac | usbvol 0..100
```

- `discctl status` shows:
  - `jack=1` while a plug is in.
  - `jack35` and `jack44`, the state of each jack.
  - `jack44mv`, the detect voltage of the 4.4 mm jack. It is approximately 1240 with no plug and 1660 with a plug.
- `vol` is the attenuation in steps of 0.5 dB.

## External USB DAC

In Player mode, you can connect an external USB DAC to the USB-C port. It must be USB Audio Class 1 or 2, for example a USB-C dongle. This is not [USB DAC mode](#modes). In that mode, the player is the DAC for a PC.

- 1–2 s after you connect it, playback moves to it. The toast shows "USB DAC: NAME". If a song played, it continues to play.
- The priority is: external USB DAC, then Bluetooth headphones, then the internal DAC.
- When you disconnect it, playback pauses. `audio.pause_usb_loss` controls this. It is on by default. If it is off, playback continues on the Bluetooth headphones or the internal DAC.
- **Volume:**
  - The volume of the player sets the volume control of the external USB DAC. It uses the curve of the internal DAC (`audio.vol_max`, `audio.dac_range`) and `audio.balance`.
  - The MPD volume stays at 100 %.
  - Some DACs have no volume control in dB with a range of 30 dB or more. These DACs get the MPD software volume. The toast then shows "software volume".
  - Each external USB DAC keeps its own level (`vol.usb.<VID:PID>` in `state`).
- If the DAC supports the rate and format of a file, MPD sends the file at that rate and format.
- 16-bit files arrive as 24-bit, with the same samples. This is because the MPD software volume stays in the chain.
- If you connect the DAC directly or through a hub without a charger, the player supplies power to it from its battery and does not charge.
- With a FiiO KA5, the current is approximately 250 mA idle and 340 mA during playback. Without it, the current is approximately 100 mA.
- While the DAC is connected, there is no USB serial shell. Use SSH. After you disconnect the DAC, a PC works as before: the shell and the charge are available.
- You can connect the DAC through a USB hub. The player also accepts a hub, a keyboard, a mouse or USB storage without a DAC (refer to [Keyboard and mouse](#keyboard-and-mouse)). It does not use USB storage at this time.
- A USB-C hub with Power Delivery and a charger supplies the player. Then the player charges while the DAC is connected. We did a test of this with a keyboard on the hub.
- The player does not accept a device that has no driver in the player, or a port with no device for 10 s. The screen shows "USB device not supported". The port stays off until you disconnect the device.
- **Buttons** on the DAC, on its cable or on a USB keyboard control the player, also when the screen is off. These are standard USB media keys.
  - Volume changes by `audio.vol_step`. When you hold the button, the change repeats after `keys.long_ms`, each `keys.repeat_ms`.
  - Play or pause: push 2 times for the next track. Push 3 times for the previous track (`keys.double_ms`).
  - Next and previous do what their labels show.
  - Stop and mute pause playback. Mute again continues playback.
  - If a DAC uses its volume buttons for its own volume, it sends nothing to the player.
- **EQ:** use the "USB DAC" row (`eq.usb`). Refer to [Equalizer](#equalizer).
- On the player, `discfw usb` shows the state, the name and the hardware volume. `discctl usbdac` also shows the sound card and its volume control.
- To do an ALSA test, use `aplay -D disc FILE.wav` or `speaker-test -D disc -c 2 -r 44100 -F S32_LE`.

## Equalizer

Settings → Audio → Equalizer.

- **For each output:**
  - Headphones 3.5 mm, Headphones 4.4 mm, S/PDIF, USB DAC and Bluetooth each get a preset or Off (`eq.jack35`, `eq.jack44`, `eq.spdif`, `eq.usb`, `eq.bt`).
  - Because the 2 jacks play the same signal, only the preset of 1 jack is active at a time. This is the jack that you connected last, or the only jack with a plug in it.
  - The active jack stays when you disconnect the 2 plugs. It also stays after a restart. `discfw jack` shows it.
  - With "Remember per headset" (`eq.bt_per_device`), the connected Bluetooth headphones get their own row. This setting is on by default.
  - The player keeps this choice by the name of the headphones. It uses the choice each time they connect.
  - "Bluetooth default" is for Bluetooth headphones without their own choice.
  - USB DAC mode uses the Headphones preset of the active jack, or the S/PDIF preset. For bit-perfect output, set it to Off.
- **AutoEQ presets:**
  - Download the "Parametric EQ" file for your headphones from [autoeq.app](https://autoeq.app/) or from the AutoEq repository.
  - Copy it to the `EQ` folder on the microSD card. Put it directly in that folder, or 1 folder deeper, as in AutoEQ downloads.
  - All EqualizerAPO `ParametricEQ.txt` files work: `Preamp:` plus `Filter N: ON PK|LSC|HSC|LPQ|HPQ Fc … Hz Gain … dB Q …`.
  - The player ignores `GraphicEQ.txt` files.
  - Folders does not show the `EQ` folder.
- **My presets:**
  - "Customize…" on an AutoEQ preset makes a copy that you can edit.
  - "New preset" starts flat.
  - A preset has a maximum of 20 parametric filters, plus a 10-band graphic EQ on top of them (31.5 Hz–16 kHz, ±12 dB).
  - This lets you keep the AutoEQ correction and add your own bass or treble.
  - Hold a preset to rename, duplicate or delete it.
- **Edit:**
  - Tap + or −. Hold + or − to repeat.
  - "Parametric" shows the list of filters. Tap a filter to edit it.
  - Hold a filter to turn it off, duplicate it or delete it.
  - The curve shows the total response. The dim line shows only the parametric part.
  - You hear the changes immediately.
- **Preamp:**
  - Auto is the default. It decreases the level by the highest boost of the curve, and the EQ never clips.
  - + or − changes to a manual preamp. The player limits the samples that clip.
  - To go back to Auto, tap the preamp value.
- The player keeps the presets in `/usr/data/discfw/eq/NAME.txt`, in EqualizerAPO format. mpz and EqualizerAPO can also load them.
- Because the EQ runs in ALSA, it works for all audio sources: MPD, USB DAC mode and `aplay`.

## Other commands on the player

```
discfw state | watch
discfw screen on|off|lock|unlock|toggle
discfw key KEY [short|double|long]      # act as if a button was pressed
discfw vol PCT|+N|-N
discfw toast TEXT
discfw poweroff | reboot
discfw ui state | dump [top] | tap X Y | hold X Y [MS] | swipe X1 Y1 X2 Y2 [MS] | back | home | goto SCREEN | folder PATH | shot PATH
```

For `discfw mode`, refer to [Modes](#modes). `discfw ui` sends commands to the debug socket of the UI, `/run/discui.sock`. `shot` saves a PNG. From the PC, `scripts/disc-shot FILE.png` makes a screenshot.

## Time

- `time.zone` sets the time zone. The list is in `/usr/share/discfw/zones.tsv`.
- NTP sets the clock (`time.ntp`). The RTC keeps the time while the player is off.
- To set the time manually, use Settings → Time → Set date and time…. Enter the local time. On the player, use `discfw time set EPOCH`.
  - The player writes the time to the RTC. The time is then set, and the clock shows no `?`.
  - The earliest time that you can set is the build time of the image.
  - If Wi-Fi is connected and NTP is on, the next DHCP lease corrects the time.
- The RTC stops in mask-ROM mode. It resets when you hold Power for 6 s.
  - Then the player uses the last saved time, but not earlier than the build time of the image.
  - The clock shows `?` until the next NTP sync.
  - `clock.log` shows the time that each boot used.

## Logs and state

- `logread` shows the system log: a ring buffer of 256 KB in RAM.
- `crash.log`: if programs crash again and again, this file keeps the log and the kernel messages of the first such burst in a boot.

The player keeps its state in `/usr/data/discfw/`. This is UBIFS, mounted with `sync`. The FiiO files there do not change. If the partition does not mount, the player uses a RAM disk. It formats nothing.

| Path | Content |
|---|---|
| `settings` | the settings |
| `state` | the discsys state: the volume for each output and each set of headphones, the codec for each set of headphones, … |
| `wifi/` | the Wi-Fi networks |
| `bluetooth/`, `bluealsa/` | the paired devices, the bluez-alsa state |
| `ssh/` | the host keys, `root/authorized_keys` |
| `mpd/` | the library database, the playback state, the playlists |
| `eq/` | your EQ presets |
| `hostname`, `TZ` | the host name, the time zone |
| `clock` | the last known time. The player saves it at shutdown, after each NTP sync and every 10 minutes. |
| `clock.log` | the clock decision of the last 20 boots |
| `clock.rtc` | is present when the RTC holds the network time |
| `mode.next`, `mode.default` | the boot mode for the next boot only, or for all boots |
| `boot/` | a test boot that runs once ([DEVELOPMENT.md](DEVELOPMENT.md#test-without-flashing)) |
