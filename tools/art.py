"""Generate native Amiga planar assets from deck geometry, no input artwork."""
from math import sin, cos, pi, radians, sqrt
from PIL import Image,ImageDraw,ImageFont
from pathlib import Path
import numpy as np
S,K,W,A=range(4)
root=Path(__file__).resolve().parents[1]
def box(x,y,u,v,c):
    d.rectangle((x,y,u,v),fill=c)
def line(p,c,w=1):
    d.line(p,fill=c,width=w)
def disc(x,y,r,c):
    d.ellipse((x-r,y-r//2,x+r,y+r//2),fill=c)
def label(x,y,s,h=9,c=K,face='Sans-Bold',scale=1.35):
    font=ImageFont.truetype('DejaVu'+face+'.ttf',h*4)
    l,t,r,b=font.getbbox(s)
    stamp=Image.new('1',(r-l,b-t))
    ImageDraw.Draw(stamp).text((-l,-t),s,font=font,fill=1)
    w=round((r-l)*scale/4)
    stamp=stamp.convert('L').resize((w,round((b-t)/4))).point(lambda q:255 if q>105 else 0)
    im.paste(c,(x-w//2,y-stamp.height//2,x-w//2+w,y-stamp.height//2+stamp.height),stamp)
def key(x,y,w,h):
    box(x,y,x+w-1,y+h-1,K)
    box(x+2,y+1,x+w-4,y+h-3,W)
    box(x+5,y+2,x+w-5,y+h-4,S)
    line([(x+3,y+h-3),(x+w-5,y+h-3)],S)
def pulley(x,y,r):
    for a,c in [(r+2,K),(r,W),(r-2,S),(r//3,K),(r//5,W)]:disc(x,y,a,c)
def screw(x,y):
    pulley(x,y,5)
    line([(x-2,y+1),(x+2,y-1)],K)
def planar(im,depth):
    a=np.asarray(im)
    return b''.join(np.packbits((a>>i)&1).tobytes() for i in range(depth))
im=Image.new('L',(640,256),S)
d=ImageDraw.Draw(im)
for y in range(12,172,3):
    for x in range(5+y%7,635,13):d.point((x,y),W)
for y in [11,172,232]:
    box(4,y,635,y,K);box(4,y+1,635,y+1,W)
for x in [16,624]:
    for y in [18,165,243]:screw(x,y)
for x in [180,460]:
    sign=1 if x==180 else -1
    line([(x-120*sign,99),(x-88*sign,141),(x-34*sign,157),(320,157)],K,2)
    for r,c in [(130,K),(128,W),(125,K),(123,S),(115,W),(113,S)]:disc(x,79,r,c)
    pulley(x-88*sign,141,11);pulley(x-34*sign,157,13)
    disc(x+10*sign,157,18,K);pulley(x+10*sign,157,10)
for offset,c in [(0,K),(2,W),(4,K)]:
    o=offset
    d.polygon([(214+o,165-o//2),(214+o,149),(244+o,136+o//2),(396-o,136+o//2),(426-o,149),(426-o,165-o//2)],fill=c)
label(320,147,'AKAI',17,W,'Serif-Bold',1.8)
label(320,159,'GX-635DB',10,W,'Sans-Bold',1.55)
for x in [231,409]:screw(x,156)
box(289,120,351,133,W);box(291,121,349,132,K)
for x in [282,358]:screw(x,126)
box(16,177,279,218,K)
for x,side in [(83,'L'),(212,'R')]:
    box(x-61,180,x+61,215,W);box(x-60,181,x+60,214,A)
    for i in range(-48,49):
        y=190+i*i//448
        d.point((x+i,y),K)
        if i>27:d.point((x+i,y+1),K)
        if i%6==0:line([(x+i,y),(x+i+i//14,y-(3 if i%12==0 else 2))],K)
    for dx,s in [(-45,'-20'),(-24,'10'),(-8,'5'),(7,'3'),(24,'0'),(45,'+3')]:
        label(x+dx,184+dx*dx//448,s,6,K,'Sans-Bold',1.1)
    label(x-45,209,side,9)
    label(x+45,209,'VU',7)
for x,s in [(20,'Local'),(80,'Radio'),(141,'Autoplay'),(223,'Loop')]:
    key(x,221,17,9)
    label(x+20+{'Local':18,'Radio':18,'Autoplay':30,'Loop':16}[s],225,s,8,K,'Sans-Bold',1.31)
for x in [285,542]:
    box(x,174,x,231,K);box(x+1,174,x+2,231,W)
for i in range(5):
    x=294+i*48
    key(x,184,47,19)
    box(x+12,177,x+34,181,K)
    box(x+14,178,x+32,179,S)
    x+=23
    if i==1:d.polygon([(x-7,188),(x+9,193),(x-7,198)],fill=K)
    if i==2:
        for a in [-7,2]:box(x+a,189,x+a+4,197,K)
    if i==3:box(x-8,189,x+8,197,K)
    if i in (0,4):
        k=1 if i==4 else -1
        for a in [-9,1]:
            u=x+a*k
            d.polygon([(u,189),(u+9*k,193),(u,197)],fill=K)
        line([(x+11*k,189),(x+11*k,197)],K,2)
for i,s in enumerate(['Archive','ModInfo','Download']):
    key(294+i*80,206,79,22)
    label(333+i*80,216,s,10,K,'Sans-Bold',1.24)
for i in range(17):
    a=radians(-135+i*270/16)
    line([(588+round(sin(a)*r),201-round(cos(a)*r/2)) for r in (36,41)],K,2)
for r,c in [(33,K),(31,W),(28,S)]:disc(588,201,r,c)
label(588,225,'VOLUME',7)
box(29,235,610,251,W);box(30,236,609,250,K)
(root/'src/panel.raw').write_bytes(planar(im,2))
base=im.crop((68,23,292,135))
frames=[]
for frame in range(12):
    im=base.copy()
    d=ImageDraw.Draw(im)
    def pt(r,a):return (112+round(r*cos(a)),56+round(r*sin(a)/2))
    for j in range(3):
        a=radians(90+120*j+frame*10)
        points=[pt(r,a+radians(q)) for r,q in [(53,36),(60,40),(92,31),(97,28)]]
        points+=[pt(98,a+radians(q)) for q in range(26,-27,-2)]
        points+=[pt(r,a+radians(q)) for r,q in [(97,-28),(92,-31),(60,-40),(53,-36)]]
        points+=[pt(52,a+radians(q)) for q in range(-35,36,2)]
        d.polygon(points,fill=K)
        for r in (63,71,81,91):
            line([pt(r,a+radians(q)) for q in range(-27,28,2)],S)
    for r,c in [(48,K),(46,S),(35,K),(31,S),(28,K)]:disc(112,56,r,c)
    for j in range(3):
        a=radians(90+120*j+frame*10)
        x,y=pt(41,a)
        disc(x,y,4,K);disc(x,y,2,S)
        line([pt(0,a),pt(25,a)],S,4)
    disc(112,56,11,S);disc(112,56,7,K)
    frames.append(planar(im,1))
(root/'src/reels.raw').write_bytes(b''.join(frames))
logos=[]
for j in range(36):
    angle=j*10
    a=radians(angle-90)
    tile=Image.new('1',(64,20))
    ImageDraw.Draw(tile).text((32,10),'AKAI',font=ImageFont.truetype('DejaVuSerif-Bold.ttf',19),fill=1,anchor='mm')
    stamp=Image.new('1',(64,64))
    stamp.paste(tile,(0,22))
    stamp=stamp.rotate(-angle).resize((64,32))
    logos.append(bytes([80+round(79*cos(a)),40+round(39.5*sin(a))])+stamp.tobytes())
# Stationary reflections on the brushed aluminium, clipped against moving metal.
glint=Image.new('L',(224,112))
for y in range(112):
    for x in range(224):
        dx=x-112
        dy=2*(y-56)
        rr=dx*dx+dy*dy
        if 49**2<rr<110**2 and (abs(dx+dy*0.52)<abs(dy)*0.43 or abs(dy-0.64*dx)<abs(dx)*0.2):
            if (x+y)%3==0:glint.putpixel((x,y),1)
(root/'src/detail.raw').write_bytes(b''.join(logos)+planar(glint,1))
