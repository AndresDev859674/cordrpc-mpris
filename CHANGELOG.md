v1.0.0 (2026-11-29)
-------------------

* Rewritten from scratch in C; no language runtime is required at runtime
* Added a configurable text progress bar with percentage for the state field
* Added configurable `details`, `state_playing`, `state_paused` and
  `state_stopped` templates, plus a `{progress}` alias for `{bar}`
* Added a configurable `large_image`/`large_image_text` fallback for players
  without cover art; HTTP(S) URLs work without the Developer Portal
* Cover art now takes precedence over the fallback icon; local covers are
  uploaded by default, and `large_image_mode = "override"` forces the icon
* Switched the default image host to uguu.se and validate that the host
  returns an actual HTTP(S) URL
* Shortened the default progress bar to ten characters so it fits the
  presence description
* Removed the secondary small state icon overlay from the presence
* Set the Discord activity type to Listening (`2`) so the presence appears as
  "Listening to ..." with the track in the `details` field
* Moved the artist out of `details`; `large_image_text` now renders as
  `Artist | Player` on the caption line below the progress bar
* Added a configurable `activity_name` so the header reads
  `Listening to <track> (mpris2)` instead of `Media (mpris2)`
* Replaced the text progress bar with Discord's native bar: presence now sends
  both `timestamps.start` and `timestamps.end` while playing
* Added generic MPRIS metadata placeholders and a title length limit
* Fixed player prioritization so the last active player wins within a group
* Configuration now merges user values with built-in defaults and reloads
  automatically when the file changes
* Added command line options (`--config`, `--debug`, `--verbose`, `--quiet`)
* Added unit tests and a Meson build alongside the Makefile
* Graceful handling of missing `Position`, broken players and Discord
  reconnects, including cached album art uploads

Earlier 0.x releases were the original implementation of this tool and
introduced MPRIS player selection, per-player configuration, album art
support and UTF-8-safe field shortening.
