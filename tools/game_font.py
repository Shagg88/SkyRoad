#!/usr/bin/env python3
"""Letters the game's English fonts lack, for the translations (game_text.cpp): Polish, Russian (Cyrillic), Turkish, the
punctuation they use, and the accents impact24bold lacks. Each is drawn from an open font that looks like the game's
(PT Sans Narrow for Gill Sans, Oswald for Impact and the titles' Anna, Arimo for Arial; all SIL OFL 1.1, licenses/), at the
size where its capital H is as tall as the game font's, and written in the game's own glyph format (XFONT, "TN"
version 2: run lengths of the background and the ink, with antialiased pixels between). Every glyph is read back with
the same decoder before it is kept. The game's fonts are only measured, never copied: the output holds our glyphs only.

The TTFs: the npm packages @fontsource/pt-sans-narrow, @fontsource/oswald and @fontsource/arimo 5.3.0 (their latin,
latin-ext and cyrillic .woff files converted to .ttf with fontTools, named <face><weight>-<subset>.ttf, as
ptnarrow400-cyrillic.ttf). Needs Pillow and fontTools.
"""
import sys, struct
class Font:
    def __init__(self, d):
        self.d=d
        assert d[:2]==b'TN' and struct.unpack_from('<H',d,2)[0]==2
        self.n,self.nr,self.default=struct.unpack_from('<HHH',d,4)
        self.hdr=list(d[10:16])
        self.offs=list(struct.unpack_from('<%dI'%self.n,d,16))
        ro=16+4*self.n
        self.ranges=[struct.unpack_from('<HHH',d,ro+6*i) for i in range(self.nr)]
        self.bo=ro+6*self.nr
        nb=max(r[2]+r[1] for r in self.ranges)
        self.blocks=[struct.unpack_from('<HH',d,self.bo+4*i) for i in range(nb)]
        self.ends=sorted(self.offs)+[len(d)]
    def glyph_index(self,c):
        blk,low=c>>4,c&15
        for first,count,bi in self.ranges:
            if first<=blk<first+count:
                base,mask=self.blocks[bi+blk-first]
                if not mask>>low&1: return None
                return base+bin(mask&((1<<low)-1)).count('1')
        return None
    def glyph(self,c):
        i=self.glyph_index(c)
        if i is None: return None
        o=self.offs[i]; e=min(x for x in self.ends if x>o)
        return self.d[o:e]
    def chars(self):
        out=[]
        for first,count,bi in self.ranges:
            for b in range(count):
                base,mask=self.blocks[bi+b]
                for low in range(16):
                    if mask>>low&1: out.append((first+b)*16+low)
        return out
def decode(g,R,A):
    h,w,adv,xo,yo=g[0],g[1],g[2],struct.unpack('b',g[3:4])[0],struct.unpack('b',g[4:5])[0]
    bits=int.from_bytes(g[5:]+b'\0'*8,'little'); pos=0
    def take(n):
        nonlocal bits,pos
        v=(bits>>pos)&((1<<n)-1); pos+=n; return v
    px=[0]*(w*h); i=0; on=False; mask=(1<<R)-1
    while i<w*h:
        run=0
        while True:
            c=take(R); run+=c
            if c!=mask: break
        v=0; cnt=run
        if run==0 and A>0:
            v=take(A)
            if v: cnt=1
        if v:
            px[i]=v; i+=1; continue
        if on:
            for k in range(cnt):
                if i+k<len(px): px[i+k]=(1<<A)-1 if A else 1
        i+=cnt
        on=not on
    return h,w,adv,xo,yo,px

from PIL import Image, ImageDraw, ImageFont
T = GF = ''  # set by main: the open fonts' TTFs, the game's own fonts (its fonts.zip unpacked)
WANT=('ąćęłńśźżĄĆĘŁŃŚŹŻóÓ«»—–№ёЁ'+''.join(chr(c) for c in range(0x410,0x450))
      +'áéíóúñÁÉÍÓÚÑ¡¿üàèìòùÀÈÌÒÙãõçâêôÃÕÇÂÊÔ'
      +'ğĞşŞıİöÖÜ')  # Turkish
# each game font: its look-alike (open fonts with Cyrillic), slant
LOOK={'anna38Bold':('oswald700',0.30),'impact16Normal':('oswald700',0),'impact19Normal':('oswald700',0),
      'impact24Normal':('oswald700',0),'impact24bold':('oswald700',0),'arial16':('arimo700',0),'arial16normal':('arimo400',0),
      'arial19normal':('arimo400',0),'arialnb16Bold':('arimo700',0),'asia18Normal':('arimo400',0),'asia19bold':('arimo700',0),
      'asia19bolditalic':('arimo700',0.2),'gillsans14normal':('ptnarrow700',0),'gillsans16normal':('ptnarrow700',0),
      'gillsans19normal':('ptnarrow700',0)}
def sub(c):
    if 0x400<=c<0x530 or c==0x2116: return 'cyrillic'
    if c==0x131: return 'latin'  # dotless i: in the fonts' latin file
    if c>=0x100 and c<0x250: return 'latin-ext'
    return 'latin'
def render(face,size,ch,slant,sx=1.0):
    f=ImageFont.truetype(T+'%s-%s.ttf'%(face,sub(ord(ch))),size)
    asc,desc=f.getmetrics()
    W=size*3; H=asc+desc+4
    im=Image.new('L',(W,H),0); ImageDraw.Draw(im).text((size,2),ch,font=f,fill=255)
    if slant:
        im=im.transform(im.size,Image.AFFINE,(1,slant,-slant*(asc+2),0,1,0),Image.BICUBIC)
    adv=f.getlength(ch)
    if sx!=1.0:  # as wide as the game's letters (its wrapping measures them)
        im=im.resize((max(1,round(W*sx)),H),Image.BICUBIC)
        return im,asc+2,round(size*sx),adv*sx
    return im,asc+2,size,adv  # baseline row, x origin
def cap_height(face,size):
    im,base,x0,adv=render(face,size,'H',0); bb=im.getbbox(); return base-bb[1]
def encode(px,w,h,R,A):
    mask=(1<<R)-1; out=[]  # list of (value,bits)
    def run(L):
        while L>=mask: out.append((mask,R)); L-=mask
        out.append((L,R))
    state=False; i=0; top=(1<<A)-1 if A else 1
    while i<w*h:
        v=px[i]
        if A and 0<v<top:
            out.append((0,R)); out.append((v,A)); i+=1; continue
        want=v>0
        j=i
        while j<w*h and ((px[j]>=top) if want else px[j]==0): j+=1
        if state!=want:
            out.append((0,R)); out.append((0,A)) if A else None
            if not A:  # 1-bit fonts: a zero run toggles
                pass
            state=want
        run(j-i); state=not state; i=j
    bits=0; pos=0
    for v,n in out: bits|=v<<pos; pos+=n
    nb=(pos+31)//32*4+4
    return bits.to_bytes(nb,'little')
def make(name):
    f=Font(open(GF+name+'.bmf','rb').read())
    R,A=f.hdr[3],f.hdr[2]
    have=set(f.chars())
    face,slant=LOOK[name]
    hh,hw,hadv,hx,hy,_=decode(f.glyph(ord('H')),R,A)
    size=6
    while cap_height(face,size+1)<=hy: size+=1
    # the width: the open font's lower-case letters scaled to the game's own (their advances)
    probe='aeonrstu'
    game=sum(decode(f.glyph(ord(c)),R,A)[2] for c in probe)
    ours=sum(render(face,size,c,slant)[3] for c in probe)
    sx=min(1.3,max(0.7,game/ours)) if ours else 1.0
    glyphs=[]
    for ch in WANT:
        c=ord(ch)
        if c in have or any(g[0]==c for g in glyphs): continue
        im,base,x0,adv=render(face,size,ch,slant,sx)
        bb=im.getbbox()
        if not bb: continue
        im=im.crop(bb); w,h=im.size
        yoff=base-bb[1]; xoff=bb[0]-x0
        top=(1<<A)-1 if A else 1
        px=[(p*top+127)//255 if A else (1 if p>=176 else 0) for p in im.tobytes()]
        if A: px=[top if p>=top-1 else p for p in px]
        rec=bytes([h,w,max(1,round(adv)),xoff&255,yoff&255])+encode(px,w,h,R,A)
        # check: our decoder reads it back
        dh,dw,da,dx,dy,dpx=decode(rec,R,A)
        assert (dh,dw)==(h,w) and dpx==px, (name,ch)
        glyphs.append((c,rec))
    return glyphs,size
def header(path):
    out=['// made by tools/game_font.py: letters the game\'s English fonts lack (Polish, Russian, Turkish, some punctuation, and the',
         '// accents of impact24bold), drawn from open fonts (PT Sans Narrow, Oswald, Arimo: SIL OFL 1.1) in the',
         '// game\'s own glyph format (XFONT run-length, as its fonts.zip .bmf files). Do not edit.',
         '#pragma once','#include <cstdint>','','namespace cs::font {',
         'struct Glyph { uint32_t code; uint32_t size; const unsigned char* data; };',
         'struct Added { const char* name; const Glyph* glyphs; uint32_t count; };']
    names=[]
    for n in LOOK:
        g,_=make(n)
        for c,rec in g:
            out.append('inline const unsigned char k_%s_%04x[] = {%s};'%(n,c,','.join(str(b) for b in rec)))
        out.append('inline const Glyph k_%s[] = {'%n)
        out+=['    {0x%04x, %d, k_%s_%04x},'%(c,len(rec),n,c) for c,rec in g]
        out.append('};')
        names.append(n)
    out.append('inline const Added k_added[] = {')
    out+=['    {"%s.bmf", k_%s, %d},'%(n.lower(),n,len(make(n)[0])) for n in names]
    out.append('};')
    out.append('}  // namespace cs::font')
    open(path,'w').write('\n'.join(out)+'\n')
if __name__=='__main__':
    if len(sys.argv)!=4:
        sys.exit('usage: game_font.py <the game\'s fonts folder (ca/res/art/fonts from fonts.zip)> <ttf folder> <out .h>')
    GF=sys.argv[1].rstrip('/\\')+'/'; T=sys.argv[2].rstrip('/\\')+'/'
    header(sys.argv[3])
