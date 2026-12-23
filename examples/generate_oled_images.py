#!/usr/bin/env python3
"""Generate exact 128x64 monochrome previews of setup and main OLED screens."""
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
 def text(self,s,x,y,v=255):
  for ch in s.upper():
   for yy,row in enumerate(FONT.get(ch,FONT[' '])):
    for xx in range(5):
     if row&(1<<(4-xx)):self.px(x+xx,y+yy,v)
   x+=6
 def png(self,path):
  raw=b''.join(b'\0'+bytes(q for p in self.p[y*W:(y+1)*W] for q in (p,p,p)) for y in range(H))
  def chunk(t,d):return struct.pack('>I',len(d))+t+d+struct.pack('>I',zlib.crc32(t+d)&0xffffffff)
  Path(path).write_bytes(b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>IIBBBBB',W,H,8,2,0,0,0))+chunk(b'IDAT',zlib.compress(raw,9))+chunk(b'IEND',b''))
def spinner(c,frame=8):
 x,y=114,0;c.rect(x,y,10,10,255,True);c.rect(x+2,y+2,6,6,0,True);p=frame%32
 if p<8:c.rect(x+1+p,y,2,2,0,True)
 elif p<16:c.rect(x+8,y+1+p-8,2,2,0,True)
 elif p<24:c.rect(x+7-(p-16),y+8,2,2,0,True)
 else:c.rect(x,y+7-(p-24),2,2,0,True)
def setup_image():
 c=Canvas();c.text('18S',4,3);spinner(c);c.line(4,13,123,13)
 for i,(a,b) in enumerate([('INTERNET','READY'),('TIME','READY'),('WEATHER','READY'),('LIBRE LINKUP','CONNECTING')]):
  y=17+i*11;v=0 if i==3 else 255
  if i==3:c.rect(4,49,120,10,255,True)
  c.text(a,5,y,v);c.text(b,85,y,v)
 return c
def main_image():
 c=Canvas();c.text('21:13:46',0,1);c.text('TUE 22 DEC',78,1);c.line(0,9,127,9);c.text('11.9',0,11)
 c.line(30,15,38,15);c.line(38,15,35,13);c.line(38,15,35,17);c.text('0-20',42,11);c.text('8H',72,11);c.text('32S',108,11)
 gx,gy,gw,gh=2,22,124,23;c.line(gx,gy,gx,gy+gh)
 for i in range(5):c.line(gx,gy+gh-i*gh//4,gx+3,gy+gh-i*gh//4);c.line(gx+i*gw//4,46,gx+i*gw//4,48)
 vals=[10,11,10,12,13,12,14,13,15,14,15,17,16,18,17,19,18,17,19,20,18,19,18,19,20,21,19,20,21,20,22,21,20,22,23,22,21,23,22,24]
 pts=[(gx+i*gw//(len(vals)-1),gy+gh-min(gh,v)) for i,v in enumerate(vals)]
 for a,b in zip(pts,pts[1:]):c.line(*a,*b)
 c.line(0,48,127,48);c.text('6C',12,53);c.text('3-8C',50,53);c.text('60%',100,53)
 c.rect(2,56,7,2,255,True);c.px(3,55);c.px(6,54);c.px(8,55);return c
if __name__=='__main__':
 out=Path(__file__).parent;setup_image().png(out/'setup_screen.png');main_image().png(out/'main_screen.png');print(f'Wrote 128x64 PNGs in {out}')
