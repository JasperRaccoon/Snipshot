#!/usr/bin/env bash
# Run all input, file writes and clipboard operations on a throwaway desktop.
set -euo pipefail

if [[ ${2-} != --inside ]]; then
    bin=$(realpath "$1")
    temp=$(mktemp -d)
    trap 'rm -rf "$temp"' EXIT
    PYTHONPATH="$(python3 -m site --user-site):${PYTHONPATH:-}"
    export PYTHONPATH
    unset XDG_CONFIG_HOME XDG_DATA_HOME XDG_CACHE_HOME XDG_CURRENT_DESKTOP QT_QPA_PLATFORMTHEME
    export HOME="$temp" XDG_RUNTIME_DIR="$temp" XDG_SESSION_TYPE=x11
    result=0
    xvfb-run -a -n 399 -s "-screen 0 1280x800x24 -nolisten tcp ${SNIPSHOT_XVFB_ARGS:-}" \
        dbus-run-session -- bash "$0" "$bin" --inside > "$temp/test.log" 2>&1 || result=$?
    cat "$temp/test.log"
    exit "$result"
fi
bin=$1
export LC_ALL=C.UTF-8
fail() {
    echo "$* on line ${BASH_LINENO[1]}" >&2; xdotool getactivewindow getwindowname || true
    cat "$HOME/wm.log" "$HOME/app.log" >&2 || true
    xwininfo -root -tree | head -30 >&2
    exit 1
}
wait_for() {
    for _ in {1..100}; do
        if "$@" >/dev/null 2>&1; then return; fi
        sleep .03
    done
    fail "Timed out waiting for $*"
}
visible() { xdotool search --onlyvisible --name "$1"; }
gone() { ! visible "$1"; }
active() { xdotool getactivewindow getwindowname | grep -q "$1"; }
panel() { wait_for active 'Snipshot .* Screenshot'; }
dismissed() { wait_for gone 'Snipshot .* Screenshot'; }
shot() { "$bin" "$1"; panel; }
assert_image() {
    python3 - "$@" <<'PY'
from PIL import Image
import sys
im = Image.open(sys.argv[1])
assert im.format == 'PNG'
assert im.size == tuple(map(int, sys.argv[2:4])), im.size
if len(sys.argv) > 4:
    rgb = tuple(bytes.fromhex(sys.argv[4]))
    assert im.convert('RGB').getcolors(1) == [(im.width * im.height, rgb)], im.getpixel((0,0))
PY
}
if [[ ${SNIPSHOT_WM:-openbox} == kwin ]]; then
    export KWIN_COMPOSE="${KWIN_COMPOSE:-N}" XDG_CURRENT_DESKTOP=KDE QT_QPA_PLATFORMTHEME=kde
    kwin_x11 --replace >"$HOME/wm.log" 2>&1 &
else
    openbox >"$HOME/wm.log" 2>&1 &
fi
wm=$!
trap 'kill "$wm" 2>/dev/null || true' EXIT
wait_for sh -c 'xprop -root _NET_SUPPORTING_WM_CHECK | grep -q "window id"'
xsetroot -solid '#426590'
"$bin" --daemon >"$HOME/app.log" 2>&1 &
app=$!
wait_for "$bin" --status
[[ $("$bin" --status | grep -c ready) == 4 ]] || fail 'Shortcut not registered'
"$bin" --benchmark

# A reversed drag, with the desktop changing after the freeze.
xdotool key Super_L+Shift_L+4
wait_for visible 'Select area'
xsetroot -solid '#4b317b'
xdotool mousemove 550 318 mousedown 1 mousemove 100 88 mouseup 1
panel
xdotool key Return
dismissed
images=("$HOME"/Pictures/Screenshots/*.png)
assert_image "${images[0]}" 450 230 426590
echo 'PASS  region, frozen pixels, reverse drag, quick save'

# A copied frame must survive a second capture of the exact same size.
sleep .2
xdotool key Super_L+Shift_L+3
panel
xdotool key c
dismissed
xsetroot -solid '#ed8753'
shot --full
xdotool key Escape
dismissed
xclip -selection clipboard -o -t image/png > "$HOME/paste.png"
assert_image "$HOME/paste.png" 1280 800 4b317b
echo 'PASS  whole desktop, clipboard lifetime, no overlay in rapid captures'

# Cancel the file picker, then retry with a custom path and no suffix.
sleep .2
xdotool key Super_L+Shift_L+6
panel
xdotool key s
wait_for active '^Save screenshot'
xdotool key Escape
panel
xdotool key ctrl+shift+s
wait_for active '^Save screenshot'
mkdir "$HOME/Other folder"
xdotool key ctrl+a
xdotool type --delay 2 "$HOME/Other folder/custom"
xdotool key Return
dismissed
assert_image "$HOME/Other folder/custom.png" 1280 800 ed8753
echo 'PASS  monitor, cancel Save As, custom PNG path'

# X11 window managers add different borders. Check the content bounds.
xmessage -geometry 460x260+110+135 'Test window' > /dev/null 2>&1 &
msg=$!
wait_for active xmessage
sleep .2
xdotool key Super_L+Shift_L+5
panel
xdotool key ctrl+c
dismissed
xclip -selection clipboard -o -t image/png > "$HOME/window.png"
python3 - "$HOME/window.png" <<'PY'
from PIL import Image
import sys
im = Image.open(sys.argv[1])
assert 460 <= im.width < 525 and 260 <= im.height < 330, im.size
assert im.getpixel((im.width//2, im.height//2))[:3] == (255,255,255)
PY
kill "$msg"
echo 'PASS  active window, Ctrl+C'

"$bin" --region
wait_for visible 'Select area'
xdotool key Escape
wait_for gone 'Select area'
"$bin" --region
wait_for visible 'Select area'
xdotool mousemove 130 111 mousedown 1 mousemove 250 190
sleep .1
xdotool keydown space mousemove 330 390
sleep .1
xdotool keyup space mouseup 1
panel
# Exercise the clickable Copy button on the mapped panel.
id=$(visible 'Snipshot .* Screenshot' | head -1)
eval "$(xdotool getwindowgeometry --shell "$id")"
xdotool mousemove --window "$id" 84 "$((HEIGHT-50))" click 1
dismissed
xclip -selection clipboard -o -t image/png > "$HOME/moved.png"
assert_image "$HOME/moved.png" 120 79 ed8753
echo 'PASS  cancel, Space reposition, mouse action'

# A failed write must leave the capture available for a different action.
mv "$HOME/Pictures/Screenshots" "$HOME/Pictures/original"
touch "$HOME/Pictures/Screenshots"
shot --screen
xdotool key Return
wait_for active 'Could not save screenshot'
xdotool key Escape
panel
xdotool key c
dismissed
xclip -selection clipboard -o -t image/png > "$HOME/recovered.png"
assert_image "$HOME/recovered.png" 1280 800 ed8753
echo 'PASS  save error preserves image for retry'

"$bin" --quit
wait "$app"
