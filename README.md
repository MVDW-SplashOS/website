# SplashOS website

The website of SplashOS is a libadwaita app. The real GTK 4 and
[SplashAdwaita](https://github.com/MVDW-SplashOS/SplashAdwaita), the libadwaita
of SplashOS, are compiled to WebAssembly and drawn with WebGPU. There are no web
components and no style sheets for them: a change in SplashAdwaita changes the
desktop, the apps and this site alike.

## Changing things

| What | Where |
|------|-------|
| Text, apps, links, features | `content/site.ini` |
| Layout | `app/window.ui` (GtkBuilder), `app/main.c` |
| The Apps page | the Store in [SplashKit](https://github.com/MVDW-SplashOS/SplashKit), then `cargo update` in `store/`; what differs on the site is in `store/src/lib.rs` |
| The Account page | `splash-account` in SplashKit, `store/src/account.rs` |
| The server of both | `web/settings.mjs`; without one the page lists the apps in `site.ini` |
| Look | SplashAdwaita, not here |
| Pictures and icons | `web/images`, `app/apps`, `app/icons` |
| Versions of GTK and the other libraries | `versions`, then `make fetch` |

A newer SplashAdwaita needs nothing but a new build. A newer GTK is a new line in
`versions`; when a patch in `port/patches` no longer fits, change the source in
`_work/src/<package>` and run `scripts/mkpatch.sh <package>`.

## Building

Needs [Emscripten](https://emscripten.org) 7.0.5, meson, ninja, cmake, node, the
tools of GLib (`glib-compile-resources`, `gdbus-codegen`, ...), sassc, gettext,
`rsvg-convert`, `pyftsubset` (fonttools),
[naga](https://crates.io/crates/naga-cli) and Rust with the target
`wasm32-unknown-emscripten`. SplashAdwaita is expected next to this
folder (`SPLASHADWAITA=` for another place).

```sh
npm install --prefix port/webgpu
make fetch           # downloads the sources into _work/
make J=8             # the libraries (minutes, once) and the site, into _site/
python3 -m http.server -d _site
```

`_site/` is plain files for any web server. `test/smoke.mjs` opens it in headless
Chromium. A push to `main` builds and tests it, and keeps it as an artifact.

To see the Store and the Account page, run [SplashCloud](https://github.com/MVDW-SplashOS/SplashCloud)
and open `http://localhost:8000/?service=http://localhost:8080`. The address in
the query only counts on localhost.

## How it works

- **`store`** is Rust: the pages of the Store app and the account, from SplashKit,
  linked into the same WebAssembly. The app asks flatpak what there is, the site
  asks SplashCloud. Passwords and keys stay in the page; a tab forgets who signed
  in when it closes, unless "Stay Signed In" was on, as it is on a phone. "Get"
  asks on which computer an app has to come, sends it there, and says when it is
  installed.
- **`port/gdk-web`** is a GDK backend, as there are for Wayland and X11. Every
  surface (the window, a popover, a tooltip) is a `<canvas>`; the page passes on
  input and runs GLib's main loop a few milliseconds at a time.
- **`web/keyboard.mjs`** is for the keyboard of a phone. That only opens for a
  field of the page, so there is one nobody sees while a GTK entry has the focus.
- **`port/webgpu`** does the OpenGL that GTK's renderer uses with WebGPU
  (`gl.mjs`). GTK's own shaders are translated to WGSL while building
  (`shaders.mjs`), so GTK's renderer is unchanged.
- **`port/svg`** is a small SVG loader for the icons, instead of librsvg.
- **`port/patches`** has the few changes the libraries need: no threads, no
  programs, and the new backend in GTK's build files.
- **Without WebGPU**, or when it stops, GTK draws with Cairo. `?cairo` shows that.
- **Without JavaScript or WebAssembly**, and for search engines and screen
  readers, `index.html` has the same text, made from `content/site.ini`.

The clipboard is the browser's, for text. What does not work: selecting the text
of the page, finding text in it, drag and drop.

## License

GPL 3, see `LICENSE`. GTK, libadwaita and the other libraries have their own
licenses (mostly LGPL 2.1 or later). The symbolic icons are from
[adwaita-icon-theme](https://gitlab.gnome.org/GNOME/adwaita-icon-theme)
(LGPL 3 or CC BY-SA 3.0).
