# Discord Rich Presence through mpris

> This is a fork of https://github.com/FichteFoll/discordrp-mpris but in C and improved :)

`discordrp-mpris-clang` provides Discord Rich Presence for music and other media
exposed through the [mpris2][] D-Bus interface. It runs in the background
alongside your Discord client and media players. Multiple players are
supported: players with active playback are prioritized, and the most
recently active player is followed until it stops and another one starts.

This is a C implementation: no Python runtime or Python packages are needed.

## Features

- Automatic player selection with per-player overrides
- Discord's **Listening** activity type, with the track in the `details` field
- Artist, title, album, position and duration in the presence fields
- Discord's **native progress bar**, driven by `timestamps.start` and
  `timestamps.end` while a track is playing
- Album covers from `mpris:artUrl`; local covers are uploaded to an image host
  by default
- A configurable fallback large icon when no cover exists; an HTTP(S) URL works
  without uploading an asset to the Discord Developer Portal
- Icons for well-known players, with the playback state as fallback
- Hot-reloading configuration (the file is checked on every poll)
- Short, configurable `details` and `state` templates with automatic
  UTF-8-aware shortening to Discord's field limits

## Requirements

- A POSIX system with D-Bus (Linux is the primary target)
- A C11 compiler
- Development packages for `libdbus-1`, `libcjson` and `libcurl`

On Debian/Ubuntu:

```sh
sudo apt install build-essential pkg-config libdbus-1-dev libcjson-dev libcurl4-openssl-dev
```

On Arch Linux:

```sh
sudo pacman -S base-devel dbus cjson curl
```

## Build and install

```sh
make
make check          # optional unit tests
sudo make install   # installs to /usr/local by default
```

Use `make PREFIX=/usr install` to install into `/usr/bin`, or set `DESTDIR`
for packaging. Meson is supported as an alternative:

```sh
meson setup builddir && ninja -C builddir && ninja -C builddir test
```

## Usage

```sh
discordrp-mpris                 # use defaults / user config
discordrp-mpris --config FILE   # use a specific config file
discordrp-mpris --debug         # verbose logging
```

Run `discordrp-mpris --help` for all options.

### systemd

After installation, the user service can be enabled with:

```sh
systemctl --user enable --now discordrp-mpris.service
```

## Configuration

Configuration is read from the first of these that exists:

1. the path passed with `--config`
2. `$XDG_CONFIG_HOME/discordrp-mpris/config.toml`
3. `$HOME/.config/discordrp-mpris/config.toml`

Any values not present in your file fall back to the built-in defaults, so
the file only needs to contain overrides. See [`config.toml`](config.toml)
for the full list of options.

### Placeholders

`activity_name`, `details`, `state_playing`, `state_paused` and `state_stopped`
support these placeholders:

| Placeholder | Meaning |
|-------------|---------|
| `{title}` | track title (`N/A` if unavailable) |
| `{artist}` | artists joined with ` & ` |
| `{albumArtist}` | album artists joined with ` & ` |
| `{album}` | album name |
| `{position}` | elapsed time as `m:ss` |
| `{length}` | track length as `m:ss` |
| `{state}` | `Playing`, `Paused`, `Stopped` or `Unknown` |
| `{player}` | friendly player name (e.g. `VLC Media Player`) |
| `{bar}` / `{progress}` | legacy text bar (optional, not used by default) |
| `{percent}` | playback percentage (optional, not used by default) |

Any MPRIS metadata key can also be used with `:` replaced by `_`, for example
`{xesam_url}`.

By default, `details` contains only the title. Discord renders
`large_image_text` as the caption directly below the native progress bar, so
the artist and player name live there:

```toml
[options]
activity_name = "{title} (mpris2)"
details = "{title}"
state_playing = "{state}"
large_image_text = "{artist} | {player}"
```

The progress bar is native to Discord: while playing, the presence sends both
timestamps and Discord draws the bar:

```json
"timestamps": {
  "start": 1732906800,
  "end": 1732907015
}
```

The old `{bar}` / `{percent}` placeholders and `progress_bar_*` options remain
available only if you explicitly want a custom text bar in a state template.

### Large icon

The Discord app has no built-in `mpris` asset, so a named MPRIS icon would
normally require uploading one in the Developer Portal. Discord does accept
HTTP(S) image URLs directly, though: it rewrites them to its own `mp:external`
asset IDs automatically.

Cover art from `mpris:artUrl` is used first. Local covers (such as VLC's
`file:///.../art.jpg`) are uploaded through `image_host` (uguu.se by default),
which is enabled by default; set `upload_images = false` if you do not want
local files uploaded. When a player has no cover, the configured fallback icon
is used:

```toml
[options]
large_image = "https://example.com/my-mpris-icon.png"
large_image_text = "{artist} | {player}"  # caption under the progress bar
```

`large_image` also accepts a Discord asset key such as `playing` or `vlc`, or
a local file path. By default it is only a fallback. To force it even when a
cover exists, set:

```toml
[options]
large_image_mode = "override"
```

## Media Players

Known supported players include [Clementine][], [Strawberry][], [cmus][],
[KDE Plasma integration][plasma-integration], [Lollypop][],
[Media Player Classic Qute Theater][mpc-qt], [Media Player Daemon][mpd]
(through [mpDris2][]), [Mozilla Firefox][], [mpv][] (through [mpv-mpris][]),
[SMPlayer][] and [VLC Media Player][vlc]. Firefox does not expose `Position`,
so the progress bar is omitted for it.

Icons are available for Clementine, Lollypop, Media Player Daemon,
Media Player Classic Qute Theater, Mozilla Firefox, mpv, SMPlayer and VLC.
When no player icon is available, the playback state is used as the large
image.

The following players are **not** supported:

- Spotify (conflicts with its own Rich Presence; ignored by default)
- [mps-youtube][] (does not implement introspectable D-Bus properties)

<!-- Resources -->

[img-user-modal]: https://user-images.githubusercontent.com/931051/39368449-e0da4afa-4a39-11e8-8909-2d3b2383ad9f.png
[img-popout-modal]: https://user-images.githubusercontent.com/931051/39368450-e0fb03da-4a39-11e8-8fc3-d6910f097243.png

<!-- Links -->

[mpris2]: https://specifications.freedesktop.org/mpris-spec/2.2/
[Clementine]: https://www.clementine-player.org/
[Strawberry]: https://www.strawberrymusicplayer.org/
[cmus]: https://cmus.github.io/
[plasma-integration]: https://community.kde.org/Plasma/Browser_Integration
[Lollypop]: https://wiki.gnome.org/Apps/Lollypop
[mpc-qt]: https://github.com/cmdrkotori/mpc-qt
[mpd]: https://musicpd.org/
[mpDris2]: https://github.com/eonpatapon/mpDris2
[mpv]: https://mpv.io/
[mpv-mpris]: https://github.com/hoyon/mpv-mpris
[vlc]: https://www.videolan.org/vlc/
[mps-youtube]: https://github.com/mps-youtube/mps-youtube
[SMPlayer]: https://www.smplayer.info/
[Mozilla Firefox]: https://www.mozilla.org/en-US/firefox/new/
