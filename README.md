# TinTin++ Enhanced for Mac · Walter build

Resize panels with the mouse, scroll chat independently and preview routes on a map with door markers and zone labels. The engine includes shared SQLite maps and door-aware travel. The starter uses simulated data. Connecting your own MUD requires adapting its events and scripts.

[Install with Codex](prompts/INSTALL.md) · [User guide](docs/TINTIN-UI-USER-MANUAL.md) · [Command list](docs/TINTIN-COMMANDS.md) · [Mapper](docs/TINTIN-MAPPER.md) · [Integration](docs/INTEGRATION.md) · [Customize with Codex](prompts/INTEGRATE.md)

## Build and try it

Use macOS with Xcode Command Line Tools, Homebrew, Python 3.9+ and a UTF-8 terminal. Tested on Apple silicon. Intel builds are unverified. Run from the project directory.

```sh
xcode-select -p
brew install pcre gnutls
bash build.sh
python3 tests/smoke.py
bash demo.sh
```

If the first command fails, run `xcode-select --install` and finish setup first. This client uses PCRE 8 (pcre.h). PCRE2 alone is incompatible. If using existing libraries, set PCRE_PREFIX and TLS_PREFIX to their respective install prefixes before building.

Try a 168 × 48 window. Type `#panel on`, drag a divider and type `#panel off` to lock the layout. Scroll over chat. Try `mapzoom 150`, `mapcenter` and `mapdb status`. Exit with `#end`. The demo discards edits on exit.

## Make it your default

```sh
python3 install.py
```

This rebuilds and tests, installs under ~/.local/share/tintin-enhanced and appends a PATH entry to your zsh startup file after backing up any existing file. Open a new zsh window. Check `type -a tt++` for the enhanced launcher first. Existing aliases, functions and hardcoded launchers may still point elsewhere. The official installation remains available for rollback. Existing sessions stay open. No game profile is loaded by the installer.

Run `python3 install.py --uninstall` from this directory and open a new window to restore normal command lookup. Maps, panel preferences, scripts and startup backups remain. Run `bash tests/install.sh` to test the full cycle under a temporary home.

The release ZIP also contains an ad hoc signed arm64 build targeting macOS 26+, linked to Homebrew PCRE and GnuTLS under /opt/homebrew. Verify with `shasum -a 256 -c TinTin-Enhanced-Mac-v1.0.0.zip.sha256` beside the ZIP before extracting. Use `python3 install.py --prebuilt` only on compatible systems. It is not notarized. If blocked, build from reviewed source and leave Gatekeeper enabled.

## Source and attribution

Walter's modified TinTin++ 2.02.41 distribution (December 2026) includes panel rendering, mapper, speedwalk, performance and macOS build changes. TinTin++ by Igor van den Hoven and contributors, GPL v3 or later. See [license](LICENSE) and source headers. The NukeFire reference scripts use the tintin-helper layout conventions. The optional item catalogue helper is offline by default in the installer launcher.
