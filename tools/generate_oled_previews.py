#!/usr/bin/env python3
"""Generate illustrative 128x64 previews of the current OLED layouts."""
from pathlib import Path
import struct, zlib
W,H=128,64
# Adafruit GFX classic ASCII font, BSD license in adafruit_gfx_font_license.txt.
ASCII_FONT = bytes.fromhex(
 '000000000000005f00000007000700147f147f14242a7f2a12231308646236495620500008070300001c2241000041221c00'
 '2a1c7f1c2a08083e080800807030000808080808000060600020100804023e5149453e00427f400072494949462141494d33'
 '1814127f1027454545393c4a49493141211109073649494936464949291e0000140000004034000000081422411414141414'
 '004122140802015909063e415d594e7c1211127c7f494949363e414141227f4141413e7f494949417f090909013e41415173'
 '7f0808087f00417f41002040413f017f081422417f404040407f021c027f7f0408107f3e4141413e7f090909063e4151215e'
 '7f09192946264949493203017f01033f4040403f1f2040201f3f4038403f631408146303047804036159494d43007f414141'
 '0204081020004141417f04020102044040404040000307080020545478407f284444383844444428384444287f3854545418'
 '00087e090218a4a49c787f0804047800447d40002040403d007f1028440000417f40007c047804787c080404783844444438'
 'fc1824241818242418fc7c08040408485454542404043f44243c4040207c1c2040201c3c4030403c44281028444c9090907c'
 '4464544c440008364100000077000000413608000201020402'
)

class Canvas:
 def __init__(self): self.p=bytearray(W*H)
 def px(self,x,y,v=255):
  if 0<=x<W and 0<=y<H:self.p[y*W+x]=v
 def rect(self,x,y,w,h,v=255,fill=False):
  if fill:
   for yy in range(y,y+h):
    for xx in range(x,x+w):self.px(xx,yy,v)
  else:
   for xx in range(x,x+w):self.px(xx,y,v);self.px(xx,y+h-1,v)
   for yy in range(y,y+h):self.px(x,yy,v);self.px(x+w-1,yy,v)
 def line(self,x0,y0,x1,y1,v=255):
  dx=abs(x1-x0);sx=1 if x0<x1 else -1;dy=-abs(y1-y0);sy=1 if y0<y1 else -1;err=dx+dy
  while True:
   self.px(x0,y0,v)
   if (x0,y0)==(x1,y1):break
   e=2*err
   if e>=dy:err+=dy;x0+=sx
   if e<=dx:err+=dx;y0+=sy
 def text(self,s,x,y,v=255,scale=1):
  for ch in str(s):
   code=ord(ch)
   if 32<=code<127:
    columns=ASCII_FONT[(code-32)*5:(code-31)*5]
    for xx,col in enumerate(columns):
     for yy in range(8):
      if col & (1<<yy):self.rect(x+xx*scale,y+yy*scale,scale,scale,v,True)
   x+=6*scale
 def invert(self,x,y,w,h):
  for yy in range(y,y+h):
   for xx in range(x,x+w):
    if 0<=xx<W and 0<=yy<H:self.p[yy*W+xx]=255-self.p[yy*W+xx]
 def png(self,path,scale=1):
  rows=[]
  for y in range(H):
   row=b'\0'+bytes(q for p in self.p[y*W:(y+1)*W] for _ in range(scale) for q in (p,p,p))
   rows.extend([row]*scale)
  raw=b''.join(rows)
  def chunk(t,d):return struct.pack('>I',len(d))+t+d+struct.pack('>I',zlib.crc32(t+d)&0xffffffff)
  Path(path).write_bytes(b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>IIBBBBB',W*scale,H*scale,8,2,0,0,0))+chunk(b'IDAT',zlib.compress(raw,9))+chunk(b'IEND',b''))
def setup_image():
 c=Canvas()
 c.text('18s',4,3)
 px=[0,2,4,6,6,6,6,4,2,0,0,0]
 py=[0,0,0,0,2,4,6,6,6,6,4,0]
 for i,(x,y) in enumerate(zip(px,py)):
  if (i-4)%12>=3:c.rect(116+x,y,2,2,255,True)
 c.line(4,13,123,13)
 for i,(label,state) in enumerate([('INTERNET','READY'),('TIME','READY'),('WEATHER','READY'),('LIBRE LINKUP','PENDING')]):
  c.text(label,5,17+i*11);c.text(state,85,17+i*11)
 c.invert(0,49,128,10)
 return c

def main_image():
 c=Canvas()
 c.text('11.9',78,2,scale=2)
 draw_arrow(c,94,18,3)
 c.text('8h',78,38);c.text('0-20',78,47);c.text('32s',78,56)
 # Example glucose samples, plotted over the eight-hour window.
 values=[9.8,10.1,10.0,10.5,10.8,10.4,10.0,9.5,9.7,10.3,10.7,11.1,10.9,11.4,11.9]
 pts=[(round(i*73/(len(values)-1)),63-round(v*63/20)) for i,v in enumerate(values)]
 for i in range(1,4):
  c.line(i*74//4,0,i*74//4,63)
  c.line(0,i*64//4,73,i*64//4)
 trace=set()
 for (x0,y0),(x1,y1) in zip(pts,pts[1:]):
  steep=abs(y1-y0)>abs(x1-x0)
  dx=abs(x1-x0);sx=1 if x0<x1 else -1
  dy=-abs(y1-y0);sy=1 if y0<y1 else -1;err=dx+dy
  while True:
   for offset in range(-1,2):
    x=x0+(offset if steep else 0);y=y0+(0 if steep else offset)
    if 0<=x<74 and 0<=y<64:trace.add((x,y))
   if (x0,y0)==(x1,y1):break
   twice=2*err
   if twice>=dy:err+=dy;x0+=sx
   if twice<=dx:err+=dx;y0+=sy
 for x,y in trace:
  for xx in range(max(0,x-3),min(73,x+3)+1):
   for yy in range(max(0,y-3),min(63,y+3)+1):
    c.p[yy*W+xx]=0
 for x,y in trace:c.p[y*W+x]=255
 return c

def draw_arrow(c,x,y,trend):
 from generate_trend_atlas import sprite
 for dx,dy in sprite(trend):
  c.px(x+dx-1,y+dy-1)


def time_image():
 c=Canvas()
 x=(128-(6*17+2*8))//2
 for ch in '14:32:08':
  if ch==':':
   c.rect(x+2,20,3,3,255,True);c.rect(x+2,29,3,3,255,True);x+=8
  else:
   c.text(ch,x,14,scale=3);x+=17
 date='Wed 23 Dec'
 c.text(date,(128-len(date)*12)//2,42,scale=2)
 return c


def weather_image():
 from generate_glyph_atlas import weather
 c=Canvas()
 for x,y in weather('partly_cloudy'):c.px(3+x,3+y)
 temp='12.4';size=3
 width=len(temp)*6*size+8+6*size
 x=26+(128-26-width)//2
 c.text(temp,x,4,scale=size)
 # OLED degree symbol and unit.
 degree=x+len(temp)*6*size
 for xx,yy in ((-1,-2),(0,-2),(1,-2),(2,-1),(2,0),(2,1),(1,2),(0,2),(-1,2),(-2,1),(-2,0),(-2,-1)):
  c.px(degree+3+xx,6+yy)
 c.text('C',degree+8,4,scale=size)
 c.text('PARTLY CLOUDY',(128-len('PARTLY CLOUDY')*6)//2,28)
 for text,y in (('35% 12mph',38),('8-14C 10-60% 12-20mph',54)):
  advance=min(6,max(4,128//len(text)))
  x=(128-(len(text)*advance-1))//2
  for ch in text:
   c.text(ch,x,y);x+=advance
 return c


def detail_image():
 c=Canvas()
 reading='11.9';x=(128-len(reading)*18-21)//2
 c.text(reading,x,0,scale=3)
 draw_arrow(c,x+len(reading)*18+4,1,3)
 c.text('11.5',8,32,scale=2);c.text('10.8',72,32,scale=2)
 c.text('32s',(128-3*6)//2,54)
 return c


if __name__=='__main__':
 out=Path(__file__).resolve().parent.parent / "docs" / "generated" / "previews"
 oled=out/'oled'
 native=out/'native'
 oled.mkdir(parents=True, exist_ok=True)
 native.mkdir(parents=True, exist_ok=True)
 for name, image in (('startup',setup_image()),('time',time_image()),
                     ('weather',weather_image()),('glucose',main_image()),
                     ('glucose_detail',detail_image())):
  image.png(native/(name+'_screen.png'))
  image.png(oled/(name+'_preview.png'),scale=4)
 print(f'Wrote 128x64 PNG previews in {out}')
