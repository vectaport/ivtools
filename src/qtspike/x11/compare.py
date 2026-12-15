# Crops the X11 window out of an xwd root dump and sets it beside the Qt
# render, doubled in size: compare.py x11.xwd qt.png out.png
import struct
import sys
from PIL import Image

data = open(sys.argv[1], 'rb').read()
h = struct.unpack('>25I', data[:100])
header, width, height, bpl, ncolors = h[0], h[4], h[5], h[12], h[19]
start = header + ncolors * 12
root = Image.frombuffer('RGBX', (width, height), data[start:start + bpl * height],
                        'raw', 'BGRX', bpl, 1).convert('RGB')
x11 = root.crop(root.getbbox())
qt = Image.open(sys.argv[2]).convert('RGB')
w, h = x11.width + qt.width + 10, max(x11.height, qt.height)
side = Image.new('RGB', (w, h), 'white')
side.paste(x11, (0, 0))
side.paste(qt, (x11.width + 10, 0))
side.resize((w * 2, h * 2), Image.NEAREST).save(sys.argv[3])
print('X11 window %dx%d, Qt widget %dx%d' % (x11.width, x11.height, qt.width, qt.height))
