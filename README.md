# Snipshot

A small C++17 and Qt 5 screenshot tool for Linux X11, tested on KDE Plasma 5.27 with Ubuntu 24.04. A shortcut freezes the screen immediately. A preview stays open until you copy, save, discard, or take another shot.

![Snipshot preview with Copy, Save and Save As actions](docs/preview.png)

## Capture

Use the Super key (also called Meta or the Windows key) with Shift and a number.

| Shortcut | Capture | Command |
| --- | --- | --- |
| Super + Shift + 3 | Entire desktop across all monitors | `--full` |
| Super + Shift + 4 | Drag a rectangle, then release | `--region` |
| Super + Shift + 5 | Visible area of the active window, including its frame | `--window` |
| Super + Shift + 6 | Monitor under the pointer | `--screen` |

Hold **Space** while dragging to reposition the selection. **Esc** or right-click cancels. The area selector uses a frozen frame so moving content stays put. Window capture crops the visible desktop, including anything covering the window. The mouse pointer is excluded.

## Choose what happens next

- **C** or **Ctrl+C** copies the image to the clipboard.
- **Enter** or **Ctrl+S** saves a lossless PNG to the Screenshots folder inside your XDG Pictures directory, normally `~/Pictures/Screenshots`. Names include milliseconds, with an extra suffix on collisions.
- **S** or **Ctrl+Shift+S** opens Save As and remembers the last folder. Canceling returns to the preview.
- **Esc** discards the capture. A fresh capture shortcut replaces a pending preview.

You can also click the buttons or use Tab and Enter. Snipshot writes a file only on Save or Save As. Clipboard managers may keep their own history.

## Install on Ubuntu 24.04

Use an X11 login. Wayland sessions are unsupported. Install any missing build dependencies first.

```sh
sudo apt install build-essential cmake pkg-config qtbase5-dev libqt5x11extras5-dev libxcb1-dev libxcb-shm0-dev
./install.sh
```

The installer builds in `build/`, places the binary in `~/.local/bin`, adds a Snipshot application launcher and enables a systemd user service for graphical logins. It leaves Spectacle and Print Screen unchanged. The service uses the desktop session's display and registers only available shortcuts. Run the following in a terminal on that desktop to check it.

```sh
~/.local/bin/snipshot --status
systemctl --user status snipshot.service
```

The shortcut listener sleeps until X11 sends an event. XCB reads the screen only on request, using MIT-SHM when available. It reuses a private buffer and clears used pixels once all readers release the image. PNG compression and disk writes run off the UI thread. A local per-display socket lets the launcher and terminal commands reach the existing process.

To build and run manually without enabling login startup, use the commands below. A capture command starts the listener if one is not already running.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
./build/snipshot --daemon
```

Run `./install.sh --uninstall` to remove the user service, launcher and installed binary. Existing images and the remembered folder are preserved.

## Tests and performance

```sh
sudo apt install xvfb xauth x11-utils x11-xserver-utils openbox dbus-daemon xdotool xclip python3-pil
ctest --test-dir build --output-on-failure
SNIPSHOT_XVFB_ARGS='-extension MIT-SHM' ctest --test-dir build --output-on-failure
# Optional on KDE with kwin_x11 installed
SNIPSHOT_WM=kwin ctest --test-dir build --output-on-failure
```

The desktop test runs under Xvfb with a temporary home, clipboard and D-Bus session. It exercises all four shortcuts, checks PNG pixels and dimensions, moves a selection, verifies the clipboard across consecutive shots, cancels and retries Save As, and recovers from a failed save.

Run `~/.local/bin/snipshot --benchmark` on the real desktop for one first capture and 30 warm captures. It reports full-desktop pixel readback time, excluding startup, preview painting, encoding and saving. The benchmark discards the frames in memory.
