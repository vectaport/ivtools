#!/bin/sh
# Runs dclock with X11 InterViews under Xvfb and with the Qt backend
# offscreen, and writes the two side by side to $1.  Run from src/qtspike
# after building build/dclock; needs the installed X11 dclock, XQuartz or
# Xvfb, and Python with PIL.  Both show the same minute only if the run
# doesn't straddle one.
set -e
out=${1:-compare-dclock.png}
args="size=300,110 -b"
tmp=$(mktemp -d)
X=${XBIN:-/opt/X11/bin}
IVQT_GRAB_MS=3000 IVQT_GRAB="$tmp/qt.png" QT_QPA_PLATFORM=offscreen ./build/dclock $args 2>/dev/null
$X/Xvfb :57 -screen 0 800x600x24 -dpi 72 -nolisten tcp >/dev/null 2>&1 &
xvfb=$!
sleep 2
DISPLAY=:57 ${DCLOCK:-/usr/local/bin/dclock} $args -xrm '*dpi: 72' 2>/dev/null &
dclock=$!
sleep 4
DISPLAY=:57 $X/xwd -root -silent -out "$tmp/x11.xwd"
kill $dclock $xvfb
python3 x11/compare.py "$tmp/x11.xwd" "$tmp/qt.png" "$out"
rm -rf "$tmp"
