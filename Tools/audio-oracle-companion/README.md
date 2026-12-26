# Audio Oracle Companion for Aurora DX

A native Linux desktop app that writes `cookies-youtube.txt` for Audio Oracle. The executable uses the system's Qt 6 WebEngine and libyaml. Qt WebEngine uses Chromium and gets updates from the OS.

## Run

1. Copy `dist/audio-oracle-companion` and `dist/config.yml` into the same folder on your desktop machine.
2. Set `dataPath` to the **host directory** mounted as `/data` in Audio Oracle. Relative paths start at the config file's directory. The sample writes to a `data` subdirectory.

   ```yaml
   dataPath: "./data"
   ```

3. Run as your desktop user in a graphical session.

   ```sh
   chmod +x audio-oracle-companion
   ./audio-oracle-companion
   ```

   To use a separate config, pass `--config=/absolute/path/to/config.yml`. Restart after editing it.

4. Complete the YouTube Music prompts in the separate sign-in window. Once signed in, that window hides and the app saves the file. The main window shows the export status, file path and **Refresh now** button.

Passkeys and WebAuthn security keys are disabled inside the companion to prevent sign-in from hanging on an authenticator prompt. If Google offers **Try another way**, choose an available alternative. This leaves your Google account, other browsers and system passkeys unchanged.

## Startup and system tray

Both settings are off by default. Changes save immediately for your desktop user without modifying the YAML file.

- **Start automatically when I log in** creates an [XDG autostart entry](https://specifications.freedesktop.org/autostart/latest/) in `$XDG_CONFIG_HOME/autostart/` (normally `~/.config/autostart/`). It records the current executable and absolute config path. Toggle it off and on after moving either file.
- **Start in the system tray** hides the main window on both manual and automatic launches. This setting lives in `$XDG_CONFIG_HOME/audio-oracle-companion/settings.ini`.

Closing the main window keeps refreshes running. Left-click the tray icon to reopen the window, or right-click for **Open** and **Exit**. If no tray is available, the app shows the main window and closing it exits.

Whenever sign-in is needed, the browser opens even if the main window is hidden. Closing the browser pauses sign-in. Choose **Resume sign-in** in the main window to return to the same page.

## Behavior and privacy

- The companion checks Music on startup and 30 minutes after each successful export. It unloads the page between checks. Keep it running in your desktop session.
- Once Music reports a signed-in session, the companion takes a fresh snapshot of the cookies applicable to `https://music.youtube.com/`. This includes unchanged and HttpOnly cookies. The previous export is never read. Removing or editing it does not affect the next snapshot.
- Qt 6.11's cookie notifications can omit restored cookies. To query the live store the app uses [Qt's in-process DevTools page](https://doc.qt.io/qt-6/qwebenginepage.html#setDevToolsPage) on a temporary blank page in the companion profile. The query is scoped to the Music home page. No debugging port is opened. The interface depends on Qt's bundled Chromium frontend. If a future change breaks it, the companion reports a snapshot error and retries without overwriting the file.
- If Music reports a signed-in session but repeated snapshots lack a matching pair of session cookies, the companion keeps the existing file. Choose **Sign in again** and confirm to clear only this companion's browser cookies and sign in afresh.
- Sign-out pauses automatic refresh until you sign in again. If the page's sign-in state is unclear, the app shows the page and waits. [Google may restrict embedded sign-ins](https://support.google.com/accounts/answer/7675428?hl=en).
- Background load or write errors retry after one minute. During interactive sign-in, use **Refresh now** to restart a failed check. The last successful file stays in place during errors and sign-out.
- A separate Qt profile named `youtube-music` persists under the app's local data directory. Only cookies applicable to the Music home page are exported. The Netscape file includes HttpOnly cookies without the optional `#HttpOnly_` prefix because Audio Oracle skips all comment lines.
- **Treat the file as a password.** It contains plaintext session data. The app replaces it atomically with mode `0600`. Mount the containing directory so Audio Oracle sees replacements. Ensure the consuming process can read files owned by your desktop user. Keep the folder private and out of version control. Quitting leaves the profile and export on disk.

## Compatibility and build

The x86-64 build targets Aurora DX with Fedora 45 libraries. Check installed versions with `rpm -q qt6-qtwebengine qt6-qtbase libyaml`. The app uses [QWebEngineView](https://doc.qt.io/qt-6/qwebengineview.html) to access [the same engine Qt WebView uses on Linux](https://doc.qt.io/qt-6/qtwebview-index.html).

Fedora distributes [Qt's DevTools resources](https://doc.qt.io/qt-6/qtwebengine-deploying.html) separately. Aurora DX stable `45.20261214.0` omits `qtwebengine_devtools_resources.pak`. The companion uses the system pack when available. Otherwise, on Chromium 140 it supplies the matching pack from the executable in a private temporary directory. The browser engine and its other resources still come from the system.

If an older build reports **Could not read the browser cookie snapshot**, first choose **Exit** from the tray and replace the binary. Keep the existing profile and YAML. A missing resource cannot be fixed by signing in again.

To start with a fresh browser profile for a separate sign-in problem, exit the app and rename `${XDG_DATA_HOME:-$HOME/.local/share}/audio-oracle-companion/QtWebEngine/youtube-music` before relaunching. Keep the backup private because it contains session data. The existing export and desktop preferences are separate.

Build and run the offline test from this directory on an x86-64 Docker host.

```sh
docker build --output type=local,dest=dist .
```

The build copies the binary and sample config into `dist/`. Keep your runtime config separately to avoid overwriting it on rebuild. The offline test uses a temporary settings directory, simulated tray events, local web pages and synthetic cookies. It checks startup preferences, window behavior, sign-in resumption, output format, permissions, refresh and expiry. Separate processes test a persisted Qt profile with missing and externally changed exports, cookie rotation and deletion, and recovery after an incomplete session. Only the network-isolated build test disables Chromium sandboxing. The desktop executable uses the system default.
