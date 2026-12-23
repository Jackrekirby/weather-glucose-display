#!/usr/bin/env python3
"""Generate illustrative 128x64 previews of the current OLED layouts."""
from pathlib import Path
import struct, zlib
W,H=128,64
FONT={
'A':[14,17,17,31,17,17,17],'B':[30,17,17,30,17,17,30],'C':[14,17,16,16,16,17,14],'D':[30,17,17,17,17,17,30],'E':[31,16,16,30,16,16,31],'F':[31,16,16,30,16,16,16],'G':[14,17,16,23,17,17,15],'H':[17,17,17,31,17,17,17],'I':[14,4,4,4,4,4,14],'J':[7,2,2,2,18,18,12],'K':[17,18,20,24,20,18,17],'L':[16,16,16,16,16,16,31],'M':[17,27,21,21,17,17,17],'N':[17,25,21,19,17,17,17],'O':[14,17,17,17,17,17,14],'P':[30,17,17,30,16,16,16],'Q':[14,17,17,17,21,18,13],'R':[30,17,17,30,20,18,17],'S':[15,16,16,14,1,1,30],'T':[31,4,4,4,4,4,4],'U':[17,17,17,17,17,17,14],'V':[17,17,17,17,17,10,4],'W':[17,17,17,21,21,21,10],'X':[17,17,10,4,10,17,17],'Y':[17,17,10,4,4,4,4],'Z':[31,1,2,4,8,16,31],
'0':[14,17,19,21,25,17,14],'1':[4,12,4,4,4,4,14],'2':[14,17,1,2,4,8,31],'3':[30,1,1,14,1,1,30],'4':[2,6,10,18,31,2,2],'5':[31,16,16,30,1,1,30],'6':[14,16,16,30,17,17,14],'7':[31,1,2,4,8,8,8],'8':[14,17,17,14,17,17,14],'9':[14,17,17,15,1,1,14],'-':[0,0,0,31,0,0,0],'.':[0,0,0,0,0,12,12],'%':[17,2,4,8,17,0,0],':':[0,12,12,0,12,12,0],' ':[0]*7}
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
  for ch in s.upper():
   for yy,row in enumerate(FONT.get(ch,FONT[' '])):
    for xx in range(5):
     if row&(1<<(4-xx)):self.rect(x+xx*scale,y+yy*scale,scale,scale,v,True)
   x+=6*scale
 def invert(self,x,y,w,h):
  for yy in range(y,y+h):
   for xx in range(x,x+w):
    if 0<=xx<W and 0<=yy<H:self.p[yy*W+xx]=255-self.p[yy*W+xx]
 def png(self,path):
  raw=b''.join(b'\0'+bytes(q for p in self.p[y*W:(y+1)*W] for q in (p,p,p)) for y in range(H))
  def chunk(t,d):return struct.pack('>I',len(d))+t+d+struct.pack('>I',zlib.crc32(t+d)&0xffffffff)
  Path(path).write_bytes(b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>IIBBBBB',W,H,8,2,0,0,0))+chunk(b'IDAT',zlib.compress(raw,9))+chunk(b'IEND',b''))
def setup_image():
 c=Canvas()
 c.text('18S',4,3)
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
 c.line(96,26,108,26)
 c.text('8H',78,38);c.text('0-20',78,47);c.text('32S',78,56)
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

if __name__=='__main__':
 out=Path(__file__).resolve().parent.parent / "docs" / "previews"
 out.mkdir(parents=True, exist_ok=True)
 setup_image().png(out/'startup_screen.png')
 main_image().png(out/'glucose_screen.png')
 print(f'Wrote 128x64 PNG previews in {out}')
