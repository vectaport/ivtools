#!/bin/sh
# Renders the demo tree with X11 InterViews under Xvfb and with the Qt
# backend offscreen, and writes the two side by side to $1.  Run from
# src/qtspike after building build/qtspike; needs XQuartz or Xvfb, the
# installed libIV, and Python with PIL.
set -e
out=${1:-compare.png}
tmp=$(mktemp -d)
pids=
# stops what this run started and removes its files, on failure as on success
cleanup() {
    [ -n "$pids" ] && kill $pids 2>/dev/null
    rm -rf "$tmp"
}
trap cleanup EXIT
trap 'exit 1' INT TERM
X=${XBIN:-/opt/X11/bin}
c++ -std=c++17 -w -Dcplusplus_2_1 -I/usr/local/include -I/usr/local/include/ivstd \
    -I/opt/X11/include x11/xtree.cpp tree.cpp -L/usr/local/lib -lIV \
    -L/opt/X11/lib -lX11 -o build/xtree
QT_QPA_PLATFORM=offscreen ./build/qtspike --grab "$tmp/qt.png" 2>/dev/null
$X/Xvfb :57 -screen 0 800x600x24 -dpi 72 -nolisten tcp >/dev/null 2>&1 &
pids="$!"
sleep 2
# dpi 72 gives X11 InterViews the spike's one point per pixel
DISPLAY=:57 ./build/xtree -xrm '*dpi: 72' &
pids="$pids $!"
sleep 3
DISPLAY=:57 $X/xwd -root -silent -out "$tmp/x11.xwd"
python3 x11/compare.py "$tmp/x11.xwd" "$tmp/qt.png" "$out"
