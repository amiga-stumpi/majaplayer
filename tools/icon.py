"""Write a classic two-plane Workbench tool icon with its own 8 KiB stack."""
from pathlib import Path
from struct import pack
w,h=64,28
data=bytearray(w*h//4)
def dot(x,y,c):
    for plane in range(2):
        index=(plane*h+y)*8+x//8
        mask=128>>(x%8)
        if c&(1<<plane):
            data[index]|=mask
        else:
            data[index]&=255-mask
def rect(x,y,u,v,c):
    for j in range(y,v+1):
        for i in range(x,u+1):dot(i,j,c)
rect(1,0,62,27,2)
rect(2,1,61,26,1)
for cx in (17,46):
    for y in range(1,16):
        for x in range(cx-14,cx+15):
            r=(x-cx)**2+4*(y-8)**2
            if r<=196:dot(x,y,2 if r>=145 or r<=12 else 0)
    for dx,dy in [(0,-4),(-7,2),(7,2)]:
        rect(cx+dx-2,7+dy,cx+dx+2,9+dy,1)
rect(3,17,60,25,2)
for x in [5,20]:
    rect(x,18,x+12,23,3)
    for i in range(5):dot(x+4+i,23-i,2)
for x in (35,41,47,53):
    rect(x,19,x+4,23,1)
gadget=pack('>I4h3H5IHI',0,0,0,w,h,4,1,1,1,0,0,0,0,0,0)
obj=pack('>HH',0xe310,1)+gadget+pack('>BB7I',3,0,0,0,0x80000000,0x80000000,0,0,8192)
img=pack('>5HI2BI',0,0,w,h,2,1,3,0,0)
assert len(obj)==78 and len(img)==20
Path('build/MajaPlayer.info').write_bytes(obj+img+data)
