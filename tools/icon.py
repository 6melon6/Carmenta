"""Rebuild the Carmenta icon. Development only, requires Pillow."""
from math import sin, cos, radians
from pathlib import Path
from PIL import Image, ImageDraw

unit = 32
im = Image.new('RGBA', (24 * unit, 24 * unit))
d = ImageDraw.Draw(im)
def points(values):
    return [int(round(unit * v)) for v in values]
d.rounded_rectangle((0, 0, 767, 767), 181, fill='#15181d')
ink = '#8de6c1'
r, stroke = 7.9, 3.72
outer = r + stroke / 2
d.arc(points([11.6 - outer, 12 - outer, 11.6 + outer, 12 + outer]), 40, 320,
      fill=ink, width=round(stroke * unit))
for angle in (40,320):
    x, y = 11.6 + r*cos(radians(angle)), 12 + r*sin(radians(angle))
    d.ellipse(points([x-stroke/2,y-stroke/2,x+stroke/2,y+stroke/2]),fill=ink)
triangle=[(10.05,8.6),(10.05,15.4),(16.65,12)]
d.polygon([tuple(points(p)) for p in triangle], fill=ink)
d.line([tuple(points(p)) for p in triangle + [triangle[0]]],fill=ink,width=42,joint='curve')
for x,y in triangle:
    d.ellipse(points([x-.66,y-.66,x+.66,y+.66]),fill=ink)
im.save(Path(__file__).parents[1]/'src/carmenta.ico',sizes=[(i,i) for i in (16,20,24,32,40,48,64,128,256)])
