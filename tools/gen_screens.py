#!/usr/bin/env python3
"""
Draws the knob's screens as SVG from the same geometry, fonts, colours and icons as
src/ui/ui.cpp: the main screen on its own (named layers, editable) and a sheet explaining
its elements. The numbers are copied from ui.cpp by hand, so change them here as well when
the layout changes.

  docs/screens/  English: main-screen.svg, screen-elements.svg / .png
  docs/ekran/    Polish:  ekran-glowny.svg, elementy-ekranu.svg / .png

Needs Pillow and fontTools, and a built firmware (the symbol font comes with LVGL in .pio).
The PNGs are rendered with macOS Quick Look and are skipped elsewhere.

Usage: python tools/gen_screens.py
"""
import base64
import io
import math
import os
import re
import shutil
import subprocess
import tempfile

import gen_icons as gi
from PIL import Image,ImageDraw
from fontTools import subset
from fontTools.ttLib import TTFont
from fontTools.pens.svgPathPen import SVGPathPen
R=os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CARD,TRACK,TEXT,MUTED='#111827','#1f2937','#f8fafc','#94a3b8'
GREEN,IDLE,ECC,CH,WARN,BT='#c6fe28','#29320d','#f472b6','#a78bfa','#f59e0b','#3b82f6'
HOLD='#1f4e5f'
LH={44:(63,16),14:(20,5),16:(23,6),18:(26,7),22:(32,8),26:(38,10),53:(75,19),64:(91,23),106:(150,38)}
F={'M':TTFont(R+'/tools/Poppins-Medium.ttf'),'B':TTFont(R+'/tools/Poppins-Bold.ttf')}
FA=TTFont(R+'/.pio/libdeps/remote/lvgl/scripts/built_in_font/FontAwesome5-Solid+Brands+Regular.woff')
CHARS=''.join(map(chr,range(32,127)))+'ąćęłńóśźżĄĆĘŁŃÓŚŹŻ−–±×·°„”'
def face(k):
    f=TTFont(R+'/tools/Poppins-%s.ttf'%{'M':'Medium','B':'Bold'}[k])
    o=subset.Options(); s=subset.Subsetter(o); s.populate(text=CHARS); s.subset(f)
    b=io.BytesIO(); f.save(b)
    return "@font-face{font-family:Poppins;font-weight:%d;src:url(data:font/ttf;base64,%s)}"%({'M':500,'B':700}[k],base64.b64encode(b.getvalue()).decode())
STYLE='<style>'+face('M')+face('B')+'text{font-family:Poppins,sans-serif;font-kerning:none}</style>'
def adv(t,k,s):
    f=F[k];c=f.getBestCmap();return sum(f['hmtx'][c[ord(x)]][0] for x in t)*s/f['head'].unitsPerEm
def txt(t,x,base,s,col,k='M',anchor='middle',id=None,extra=''):
    return '<text%s x="%.4g" y="%.4g" font-size="%g" font-weight="%d" fill="%s" text-anchor="%s" xml:space="preserve"%s>%s</text>'%(f' id="{id}"' if id else '',x,base,s,700 if k=='B' else 500,col,anchor,extra,t)
def lab(t,cx,cy,s,col,k='M',**kw):
    l,b=LH[s];return txt(t,cx,cy+l/2-b,s,col,k,**kw)
def fa(code,x,base,s,col,id):
    n=FA.getBestCmap()[code];gs=FA.getGlyphSet();p=SVGPathPen(gs);gs[n].draw(p);u=FA['head'].unitsPerEm
    return f'<path id="{id}" transform="translate({x:.2f} {base:.2f}) scale({s/u:.5f} {-s/u:.5f})" fill="{col}" d="{p.getCommands()}"/>', FA['hmtx'][n][0]*s/u
def bbox(fn):
    k=2;size=1200*k;img=Image.new('L',(size,size),0);d=ImageDraw.Draw(img)
    class Sh:
        def __getattr__(s,name):
            op=getattr(d,name)
            def call(xy,*a,**kw):
                o=size/2
                xy=[(x+o,y+o) for x,y in xy] if isinstance(xy[0],tuple) else [v+o for v in xy]
                return op(xy,*a,**kw)
            return call
    fn(Sh(),k);return [(v-size/2)/k for v in img.getbbox()]
def arc(cx,cy,rx,ry,t,a0,a1,c):
    if a1<a0:a1+=360
    p=[(cx+rx*math.cos(math.radians(a0+(a1-a0)*i/48)),cy+ry*math.sin(math.radians(a0+(a1-a0)*i/48))) for i in range(49)]
    return '<polyline points="%s" fill="none" stroke="%s" stroke-width="%g"/>'%(' '.join('%.1f,%.1f'%q for q in p),c,t)
def chain(w,h,t,bw,c):
    rx=(w-t)/2;ry=(h/2-t)/2;tc=-h/2+t/2+ry;bc=-tc
    y0=tc+ry-t/2;y1=bc-ry+t/2
    return arc(0,tc,rx,ry,t,132,48,c)+arc(0,bc,rx,ry,t,312,228,c)+f'<rect x="{-bw/2}" y="{y0}" width="{bw}" height="{y1-y0}" fill="{c}"/>'
def pl(p,t,c):return '<polyline points="%s" fill="none" stroke="%s" stroke-width="%g" stroke-miterlimit="10"/>'%(' '.join('%.1f,%.1f'%q for q in p),c,t)
BB={i[0]:(bbox(i[1]),i[2],i[3]) for i in gi.ICONS}
def icon(name,cx,cy,size,c,bg=CARD,id=None):
    (x0,y0,x1,y1),mw,mh=BB[name];k=size/26
    s=min(min(round(mw*k),size)/(x1-x0),min(round(mh*k),size)/(y1-y0))
    if name=='eccentric':g=''.join(pl([(-w,a-w),(0,a),(w,a-w)],34,c) for a,w in((95,47),(185,84),(275,121)))
    elif name=='chains':g=chain(200,290,45,44,c)
    elif name=='inverse chains':g=f'<circle r="180" fill="{c}"/>'+chain(150,230,28,20,bg)
    elif name=='mountain':
        b=36/math.sqrt(2)
        # feet cut off on a common baseline, y = 300
        h=18*math.sqrt(2)
        g=(f'<polygon points="{100-h:.1f},300 150,{250-h:.1f} {200+h:.1f},300 {200-h:.1f},300 150,{250+h:.1f} {100+h:.1f},300" fill="{c}"/>'
           f'<polygon points="{150+b-18/math.sqrt(2):.1f},{250-b-18/math.sqrt(2):.1f} 250,{150-h:.1f} {400+h:.1f},300 {400-h:.1f},300 250,{150+h:.1f} {150+b+18/math.sqrt(2):.1f},{250-b+18/math.sqrt(2):.1f}" fill="{c}"/>')
    elif name in gi.MODE_SHAPES:g=''.join('<polygon points="%s" fill="%s"/>'%(' '.join(f'{x-200:.1f},{y-200:.1f}' for x,y in p),c) for p in gi.MODE_SHAPES[name])
    else:g=''.join(f'<circle cx="{x}" cy="{y}" r="9" fill="{c}"/>' for x,y in((0,0),(-30,0),(30,0),(0,-30),(0,30)))
    return f'<g{" id=%r"%id if id else ""} transform="translate({cx} {cy}) scale({s:.5f}) translate({-(x0+x1)/2:.2f} {-(y0+y1)/2:.2f})">{g}</g>'.replace("'",'"')
def btn(cx,cy,d,border,fill=CARD,op=1):
    return f'<circle cx="{cx}" cy="{cy}" r="{d/2-1}" fill="{fill}" fill-opacity="{op}" stroke="{border}" stroke-width="2"/>'
def g(id,s):return f'<g id="{id}">{s}</g>\n'
def screen(inner):return g('background','<circle cx="180" cy="180" r="180" fill="#000"/>')+inner
def top(p=85):
    base=27;t=f'{p}%';_,wb=fa(0xf293,0,0,16,BT,'')
    x=180-(wb+12+29+6+adv(t,'M',16))/2;b,_=fa(0xf293,x,base,16,BT,'bluetooth-icon');X=x+wb+12
    c='#22c55e' if p>=75 else '#facc15' if p>=25 else '#ef4444'
    bat=(f'<rect x="{X+1:.2f}" y="16" width="24" height="12" rx="3" fill="none" stroke="{MUTED}" stroke-width="2"/>'
         f'<rect x="{X+3:.2f}" y="18" width="{max(2,round(20*p/100))}" height="8" rx="2" fill="{c}"/>'
         f'<rect x="{X+27:.2f}" y="19" width="2" height="6" rx="1" fill="{MUTED}"/>')
    return g('top-bar',b+g('battery-icon',bat)+txt(t,X+35,base,16,TEXT,anchor='start',id='battery-percent'))
def weight(a,b,col,unit='kg'):
    wa,wb=adv(a,'B',106),adv(b,'B',53);x=180-(wa+wb-2)/2;y=173
    return g('weight',txt(a,x,y,106,col,'B','start','weight-whole')+txt(b,x+wa-2,y,53,col,'B','start','weight-decimal')+''.join(txt(u,x+wa+wb+4+((adv('Factor','M',26)-adv(u,'M',26))/2 if 'Factor' in unit else 0),y-1-38*i,26,MUTED,anchor='start',id='weight-unit' if not i else None) for i,u in enumerate(unit.split('|')[::-1])))
def status(t,c):return g('status',lab(t,180,75,14,c,'B'))
def tap_to_load(c=GREEN):
    glow=''.join(f'<circle cx="180" cy="134" r="{r}" fill="{c}" fill-opacity="{o}"/>' for r,o in((10,.08),(8,.12),(6,.2)))
    return g('tap-to-load',glow+f'<circle cx="180" cy="134" r="4" fill="{c}"/>'+lab('Tap to Load',180,152,14,c,'B'))
def nudges(v='0.5',unit='kg'):
    return ''.join(g(i,btn(x,245,78,TRACK)+lab(t+v,x,239,18,TEXT)+lab(unit,x,258,14,MUTED)) for i,x,t in(('minus-button',67,'-'),('plus-button',293,'+')))
def named(ic,c,*lines):
    two=len(lines)>1;y=298+(12 if two else 16)
    return g('mode-name',btn(180,298,104,c)+icon(ic,180,298-(25 if two else 14),26,c)+''.join(lab(t,180,y+21*(i-(len(lines)-1)/2),14,TEXT,'B') for i,t in enumerate(lines)))
def gear():return named('weight training',GREEN,'Weight','Training')
def mode():return g('active-mode-button',btn(180,298,104,ECC)+icon('eccentric',180,272,18,ECC)+lab('+25%',180,299,18,TEXT)+lab('+5.0 kg',180,321,14,MUTED))
def under(t):   # digits at 16 px, as tall as the 18 px capitals
    spans=re.sub(r'\d+',lambda m:f'<tspan font-size="16">{m[0]}</tspan>',t)
    return g('line-under-weight',lab(t,180,210,18,MUTED).replace('>'+t+'<','>'+spans+'<'))
MAIN=screen(top()+status('Tap to Unload',TEXT)+weight('20','.0',GREEN)+under('20.0 kg on cable')+nudges()+gear())
IDLES=screen(top()+weight('20','.0',IDLE)+tap_to_load()+nudges()+gear())
def unload_line(t,w,c):return g('auto-unload',icon('auto unload',180-(w+4)/2,231,18,c)+lab(t,189,231,14,c))
MODE=screen(top()+status('Tap to Unload',TEXT)+weight('20','.0',GREEN)+under('20.0 kg on cable')+unload_line('10 reps, 3 s',80,GREEN)+nudges()+mode())
def hold_bar(left=.6):
    q=lambda d:f'{180+169*math.cos(math.radians(d)):.1f} {180+169*math.sin(math.radians(d)):.1f}'
    a=lambda d,c:f'<path d="M{q(d)}A169 169 0 0 1 {q(32)}" fill="none" stroke="{c}" stroke-width="10" stroke-linecap="round"/>'
    return g('holding-time',a(-32,TRACK)+a(32-64*left,TEXT))
def reps_of(c):return g('rep-counter',lab('Reps',244,218,22,MUTED)+lab('8',222,266,64,TEXT,'B')+txt('/10',246,288,26,c,anchor='start'))
SET=screen(top()+status('Tap to Unload',TEXT)+weight('20','.0',GREEN)+g('set-counter',lab('Set',116,218,22,MUTED)+lab('2',116,266,64,TEXT,'B'))+reps_of(GREEN)+hold_bar())
def bub(id,ic,t,x,y,on=False):
    cx,cy=180+x,180+y;s=btn(cx,cy,104,ECC if on else TRACK,ECC if on else CARD,.2 if on else 1)
    s+=icon(ic,cx,cy-30,26,ECC if on else TEXT)+lab(t,cx,cy-8,14,ECC if on else MUTED)+lab('+25%' if on else 'OFF',cx,cy+12,18,TEXT)
    return g(id,s+(lab('+5.0 kg',cx,cy+30,14,MUTED) if on else ''))
def bandb(ic,t,v,x,y,on,vs=18,c='#41fddb',sel=False):
    cx,cy=180+x,180+y;two='|' in t
    s=btn(cx,cy,104,c if on else TRACK,c if on else CARD,.2 if on else 1)
    if sel:s+=f'<circle cx="{cx}" cy="{cy}" r="50" fill="none" stroke="{TEXT}" stroke-width="4"/>'
    s+=icon(ic,cx,cy-(32 if two else 26),26,c if on else TEXT)
    for i,l in enumerate(t.split('|')):s+=lab(l,cx,cy-(2 if two else 0)+16*(i-(.5 if two else 0)),14,c if on else MUTED)
    return s+lab(v,cx,cy+(28 if two else 23 if vs==18 else 19),vs,TEXT)
def unload(c,v='OFF',h='OFF'):return bandb('auto unload','Auto|Unload',v,0,0,v!='OFF',16,c)+bandb('holding time','Holding|Time',h,0,-118,h!='OFF',16,c)
MENU=screen(unload(GREEN,'10 reps','3 s')+bub('eccentric','eccentric','Eccentric',-102,-59,True)+bub('chains','chains','Chains',102,-59)+bub('inverse','inverse chains','Inverse',102,59)+bub('mountain','mountain','Mountain',-102,59)+g('exit',btn(180,298,104,TRACK)+icon('weight training',180,298,34,GREEN)))
def adj(id,ic,t,x,y):
    cx,cy=180+x,180+y
    s=f'<circle cx="{cx}" cy="{cy}" r="50" fill="{ECC}" fill-opacity=".2" stroke="{TEXT}" stroke-width="4"/>'
    return g(id,s+icon(ic,cx,cy-30,26,ECC)+lab(t,cx,cy-8,14,ECC)+lab('+40%',cx,cy+12,22,TEXT)+lab('+8.0 kg',cx,cy+30,14,MUTED))
def dim(s):return '<g opacity=".4">'+s+'</g>'
ADJ=screen(adj('eccentric','eccentric','Eccentric',-102,-59)+dim(unload(GREEN)+bub('chains','chains','Chains',102,-59)+bub('inverse','inverse chains','Inverse',102,59)+bub('mountain','mountain','Mountain',-102,59))+g('exit',btn(180,298,104,TRACK)+icon('weight training',180,298,34,GREEN)))
# Auto load, step by step
def ring(n):
    return g('hold-ring',''.join(f'<circle cx="{180+80*math.sin(math.pi*i/5):.0f}" cy="{140-80*math.cos(math.pi*i/5):.0f}" r="13" fill="{TEXT if i<n else HOLD}"/>' for i in range(10)))
def title(t,c=TEXT):return g('status',lab(t,180,75,18,c,'B'))
def dots():return g('step-dots',''.join(f'<circle cx="{158+22*i}" cy="210" r="6" fill="{TEXT}" fill-opacity="{o}"/>' for i,o in((0,.3),(1,.6),(2,1))))
def tick():
    _,w=fa(0xf00c,0,0,22,GREEN,'');return g('tick',fa(0xf00c,180-w/2,218,22,GREEN,'tick-icon')[0])
HOLDING=screen(weight('20','.0',IDLE)+tap_to_load()+dim(nudges()+gear())+lab('Long Press to',180,16,14,TEXT,'B')+lab('Engage Auto Load',180,33,14,TEXT,'B')+ring(6))
PULL=screen(top()+title('Pull &amp; Stabilize')+weight('20','.0',IDLE)+dots()+nudges()+gear())
COUNT=screen(top()+title('Pull &amp; Stabilize')+weight('20','.0',IDLE)+txt('3',180,156.5,64,TEXT,'B')+nudges()+gear())
DONE=screen(top()+title('Pull &amp; Stabilize')+weight('20','.0',GREEN)+tick()+nudges()+gear())
PROG=screen(top()+title('Progressive Loading',GREEN)+weight('20','.0',GREEN)+dots()+nudges()+gear())
# The other workout modes, opened on the Voltra
UNLOAD=status('Tap to Unload',TEXT)
BAND=screen(top()+UNLOAD+weight('2','.0','#41fddb','kg|/12.5')+under('Set 1   Reps 8')+nudges()+named('resistance band','#41fddb','Resistance','Band'))
ISO=screen(top()+UNLOAD+weight('6','.5','#fde82e','kg')+under('Set 1   Reps 8')+nudges('0.05','m/s')+named('isokinetic','#fde82e','Isokinetic'))
IUP=screen(top()+weight('0','.50','#332e09','m/s')+tap_to_load('#fde82e')+nudges('0.05','m/s')+named('isokinetic','#fde82e','Isokinetic'))
SLED=screen(top()+UNLOAD.replace('Tap to Unload','Tap to Stop')+weight('8','.4','#feec1c','m')+under('Reps 8')+named('sled pull','#feec1c','Sled','Pull'))
GOAL=screen(top()+UNLOAD.replace('Tap to Unload','Tap to Stop')+weight('4','.1','#feec1c','m')+under('8.4 of 12.5 m')+named('sled pull','#feec1c','Sled','Pull'))
GR='#84fea7'
OTHER=screen(top()+tap_to_load()+g('mode-name',btn(180,298,104,TRACK)+lab('Custom',180,287.5,14,TEXT,'B')+lab('Curves',180,308.5,14,TEXT,'B')))
CA='#25e5cb'
def choice(n,k,c):return g('choice-dots',''.join(f'<circle cx="{180+(2*i-n+1)*9}" cy="230" r="4" fill="{c if i==k else TRACK}"/>' for i in range(n)))
def side(i,x,t,on):return g(i,btn(x,245,78,CA if on else TRACK)+icon(t.lower(),x,233,34,CA if on else MUTED)+lab(t,x,263,18,TEXT if on else MUTED))
RS=side('row-button',67,'Row',True)+side('ski-button',293,'Ski',False)
CUP=screen(top()+weight('3','','#072e29','')+tap_to_load(CA).replace('Tap to Load','Tap to Start')+under('Resistance')+RS+named('cardio',CA,'Cardio'))
CSET=screen(top()+status('Tap to Stop',TEXT)+g('weight',txt('4:24',180,173,106,CA,'B'))+under('/500m   26 s/m')+g('set-counter',lab('Time',116,286,22,MUTED)+lab('0:14',116,250,44,TEXT,'B'))+g('rep-counter',lab('Meters',244,286,22,MUTED)+lab('26',244,250,44,TEXT,'B')))
CRES=screen(top()+weight('3','','#072e29','')+tap_to_load(CA).replace('Tap to Load','Tap to Start')+under('50 m   0:21')+RS+named('cardio',CA,'Cardio'))
def sign(x,plus):return f'<path d="M{x-8.5} 245h17'+(f'M{x} 236.5v17' if plus else '')+f'" stroke="{TEXT}" stroke-width="3"/>'
CDIST=screen(g('title',lab('Distance',180,40,18,TEXT,'B'))+status('Tap to Start',CA)+weight('500','',CA,'m')+lab('Target',180,206,18,TEXT)+choice(6,2,CA)+g('minus-button',btn(67,245,78,TRACK)+sign(67,False))+g('plus-button',btn(293,245,78,TRACK)+sign(293,True))+btn(180,298,104,TRACK)+icon('cardio',180,298,34,CA))
IM='#7fe8e7';IMN=named('isometric test',IM,'Isometric','Test')
MUP=screen(top()+weight('181','','#192e2e')+tap_to_load(IM)+under('Max time 15 s')+choice(5,4,IM)+nudges('1','Range')+IMN)
MSET=screen(top()+UNLOAD+weight('128','',IM,'N')+g('set-counter',lab('Time',116,218,22,MUTED)+lab('5',116,266,64,TEXT,'B'))+g('rep-counter',lab('Peak',244,218,22,MUTED)+lab('134',244,266,64,TEXT,'B')))
MRES=screen(top()+UNLOAD+weight('134','',IM,'N')+under('Peak   22%')+nudges('1','Range')+IMN)
COUNTS=g('set-counter',lab('Set',116,218,22,MUTED)+lab('1',116,266,64,TEXT,'B'))+g('rep-counter',lab('Reps',244,218,22,MUTED)+lab('8',244,266,64,TEXT,'B'))
DUP=screen(top()+weight('27','','#1a3321','Factor|VII')+tap_to_load(GR)+nudges('1','Level')+named('damper',GR,'Damper'))
DSET=screen(top()+UNLOAD+weight('74','',GR,'W|Peak')+COUNTS)
BUP=screen(top()+weight('5','.0','#083329')+tap_to_load('#41fddb')+nudges()+named('resistance band','#41fddb','Resistance','Band'))
BSET=screen(top()+UNLOAD+weight('3','.5','#41fddb','kg|/5.0')+g('set-counter',lab('Set',116,218,22,MUTED)+lab('1',116,266,64,TEXT,'B'))+g('rep-counter',lab('Reps',244,218,22,MUTED)+lab('8',244,266,64,TEXT,'B')))
def bmenu(rom,inv):return screen(unload('#41fddb','15 reps' if rom else 'OFF','3 s' if rom else 'OFF')+bandb('band length','Length','100 cm',-102,-59,not rom)+bandb('inverse band','Inverse','ON' if inv else 'OFF',102,59,inv)+bandb('range of motion','Range of|Motion','ON' if rom else 'OFF',102,-59,rom)+bandb('power law' if inv else 'logarithm','Curve','Power Law' if inv else 'Logarithm',-102,59,False,14)+btn(180,298,104,TRACK)+icon('resistance band',180,298,34,'#41fddb'))
YE='#fde82e'
def imenu(sp,mx,const,sel):
    a=[bandb('isokinetic return','Return|Speed',sp,-102,-59,not const,14,YE,sel==0),bandb('max load','Max|Return',mx,0,-118,not const,16,YE,sel==1),bandb('constant','Constant|Return','20.0 kg',102,-59,const,16,YE,sel==2),bandb('hold','Eccentric|Hold','ON' if sel==1 else 'OFF',-102,59,sel==1,18,YE),bandb('metrics','Metrics','Force' if sel==2 else 'Weight',102,59,False,18,YE)]
    return screen(''.join(a)+btn(180,298,104,TRACK)+icon('isokinetic',180,298,34,YE))
def dmenu(i):return screen(bandb('intense' if i else 'standard','Experience','Intense' if i else 'Standard',0,-30,i,16,GR)+btn(180,298,104,TRACK)+icon('damper',180,298,34,GR))
MMENU=screen(bandb('body weight','Body|Weight','60.0 kg',-69,-30,True,16,IM,True)+bandb('metrics','Metrics','Force',69,-30,False,18,IM)+btn(180,298,104,TRACK)+icon('isometric test',180,298,34,IM))
CMENU=screen(bandb('chains','Wear|Level','7',0,-30,True,18,CA,True)+btn(180,298,104,TRACK)+icon('cardio',180,298,34,CA))
# Start screen: until a mode is open on the Voltra
LINK='#8be09a'
def pill(t,y,w,h,c,s):return f'<rect x="{181-w/2}" y="{y-h/2+1}" width="{w-2}" height="{h-2}" rx="{h/2-1}" fill="{CARD}" stroke="{TRACK}" stroke-width="2"/>'+lab(t,180,y,s,c)
def big_ring(p,c,start=-90):
    q=lambda d:f'{180+51.5*math.cos(math.radians(d)):.1f} {128+51.5*math.sin(math.radians(d)):.1f}'
    return (f'<circle cx="180" cy="128" r="51.5" fill="none" stroke="{TRACK}" stroke-width="11"/>'
            f'<path d="M{q(start)}A51.5 51.5 0 {int(p>50)} 1 {q(start+3.6*p)}" fill="none" stroke="{c}" stroke-width="11" stroke-linecap="round"/>')
def turn_arrow(mid):
    q=lambda r,d:f'{180+r*math.cos(math.radians(d)):.1f},{180+r*math.sin(math.radians(d)):.1f}'
    return (f'<path d="M{q(162,mid-15)}A162 162 0 0 1 {q(162,mid+15)}" fill="none" stroke="{MUTED}" stroke-width="5"/>'
            +''.join(f'<polygon points="{q(154,mid+s*14)} {q(170,mid+s*14)} {q(162,mid+s*20)}" fill="{MUTED}"/>' for s in (-1,1)))
def start(connected,back=False):
    if connected:s=big_ring(61,LINK)+txt('61%',180,138,28,TEXT,'B')
    else:
        _,w=fa(0xf293,0,0,40,TEXT,'');s=big_ring(17,BT,200)+fa(0xf293,180-w/2,143,40,TEXT,'link')[0]
    s+=lab('VTR-012345',180,206,22,TEXT)+lab('Connected' if connected else 'Connecting...',180,231,16,LINK if connected else MUTED)
    if connected:s+=lab('Turn for modes, tap to go back' if back else 'Turn to choose a mode',180,254,14,MUTED)
    s+=pill('Disconnect',296,150,44,'#ef4444',16)
    if connected:s+=g('turn-arrows',turn_arrow(180)+turn_arrow(0))
    return screen(top()+g('link',s))
CHOOSE=screen(top()+g('list',lab('Choose your Voltra',180,80,18,TEXT,'B')+lab('Searching...',180,104,14,MUTED)+pill('VTR-012345',146,236,50,TEXT,18)+pill('VTR-067890',204,236,50,TEXT,18)))
PICKS=(('weight training','#c6fe28','Weight|Training'),('resistance band','#41fddb','Resistance|Band'),('isokinetic','#fde82e','Isokinetic'),('damper','#84fea7','Damper'),('isometric test','#7fe8e7','Isometric|Test'),('cardio','#25e5cb','Cardio'),('sled pull','#feec1c','Sled|Pull'),('knob settings',TEXT,'Knob|Settings'),('main menu',TEXT,'Main|Menu'))
def ring(on,n,hint):
    s=''
    for i,(ic,c,_) in enumerate(PICKS[:n]):
        x,y=180+137*math.sin(2*math.pi*i/n),180-137*math.cos(2*math.pi*i/n)
        s+=f'<g opacity="{1 if i==on else .5}">'+btn(x,y,76,c if i==on else TRACK)+icon(ic,x,y,34,c)+'</g>'
    ic,c,name=PICKS[on];l=name.split('|')
    s+=icon(ic,180,130,44,c,'#000')+''.join(lab(t,180,186+(k-(len(l)-1)/2)*21,18,TEXT,'B') for k,t in enumerate(l))+lab(hint,180,240,14,TEXT,'B')
    return screen(g('modes',s))
def option(t,i,y,on):return f'<rect x="{139+(i-1)*92}" y="{y-23}" width="82" height="46" rx="23" fill="{CARD}" stroke="{TEXT if on else TRACK}" stroke-width="2"/>'+lab(t,180+(i-1)*92,y,18,TEXT if on else MUTED)
KNOB=screen(lab('Clicks per step',180,62,18,TEXT,'B')+''.join(option(t.replace('>','&gt;'),i,102,i==1) for i,t in enumerate(('1','2','2 > 1')))+lab('Every second click counts',180,140,14,MUTED)
    +lab('Brightness',180,182,18,TEXT,'B')+''.join(option(t,i,222,i==2) for i,t in enumerate(('100%','60%','20%')))+btn(180,308,84,TRACK)+icon('knob settings',180,308,34,TEXT))
def svg(w,h,vb,body):return f'<svg xmlns="http://www.w3.org/2000/svg" width="{w}" height="{h}" viewBox="{vb}">{STYLE}\n{body}</svg>\n'

INK,SUB='#111827','#4b5563'
W,H=1560,4730
PL_IDS={'background':'tlo','bluetooth-icon':'ikona-bluetooth','top-bar':'gorny-pasek','battery-icon':'ikona-baterii',
 'battery-percent':'bateria-procent','weight':'ciezar','weight-whole':'ciezar-calkowite','weight-decimal':'ciezar-dziesietne',
 'weight-unit':'ciezar-jednostka','minus-button':'przycisk-minus','plus-button':'przycisk-plus','settings-button':'przycisk-ustawien',
 'line-under-weight':'linia-pod-ciezarem'}
EN=dict(dir='screens',main='main-screen',sheet='screen-elements',ids={},
title='Voltra Dial: main screen',
note='Sizes in pixels of the 360 × 360 screen. Positions are element centres relative to the screen centre (x right, y down).',
others='Other views',
views=('Unloaded','Eccentric on','During a set','Mode settings','Setting a percentage'),
auto='Auto load: hold the weight',
steps=('Holding, about 1.6 s','Pull the cable out','Hold still: 3, 2, 1','Countdown done','Weight coming on'),
band='Resistance Band: tap the button for its settings',
band_names=('Unloaded: set the maximum','During a set: force now','Settings: band length','Settings: range of motion'),
iso='Isokinetic: tap the button for the return phase',
damper='Damper: tap the button for its settings',
damper_names=('Unloaded: set the level','During a set: peak power','Settings: Standard','Settings: Intense'),
iso_names=('Unloaded: set the speed','Return at a set speed','Limit of the return load','Return at a constant load'),
isom='Isometric Test: tap the button for its settings',
isom_names=('Unloaded: set the force range','During a test: force now','After it: peak, % of body weight','Settings: turn for body weight'),
cardio='Cardio: Row or Ski',
cardio_names=('Before: set the resistance','Hold the number: distances','During a session: pace','After it: distance and time','Row settings: turn for wear level'),
start='Start screen: the Voltra\'s battery and connection',
start_names=('Switched on: connecting','Connected: choose a mode','Opened from the top bar','First use, or disconnected'),
modes='Other modes',
pick='Choosing a mode: turn the knob on the start screen',
pick_names=('No mode open yet','Changing the mode','Another mode','Back to the Voltra\'s menu','The knob\'s own settings'),
mode_names=('Resistance Band: force','Isokinetic: resistance now','Sled Pull: distance','Sled Pull: left to the goal','Any other mode'),
items=[('Bluetooth','Blue: connected, white: not. Tap: start screen.','icon 16 px · touch area 220 × 44'),
('Knob battery','Green from 75%, yellow from 25%, red below, blinks below 10%.','icon 29 × 14 px, font 16 px · USB symbol while on USB power'),
('Status','Tap to Unload, loading, messages. Tap to Load is over the weight.','font 14 px · y −105'),
('Weight','Turn: 2.5 / 5 kg. Tap: load or unload. Hold: auto load.','106 px, decimal 53 px · touch area 236 × 162, y −34'),
('Unit','kg or lb, as set on the Voltra.','font 26 px'),
('Line under the weight','Force on the cable (positive only), or Set and Reps, once loaded.','font 18 px · y +30'),
('−0.5 kg button','Lowers the weight by the smallest step.','78 px · x −113, y +65'),
('+0.5 kg button','Raises the weight by the smallest step.','78 px · x +113, y +65'),
('Settings / active mode','Opens the mode settings. A mode that is on replaces the icon.','104 px · y +118 · 10 px from the bottom')])
PL=dict(dir='ekran',main='ekran-glowny',sheet='elementy-ekranu',ids=PL_IDS,
title='Voltra Dial: ekran główny',
note='Wymiary w pikselach ekranu 360 × 360. Pozycja = środek elementu względem środka ekranu (x w prawo, y w dół).',
others='Pozostałe widoki',
views=('Ciężar zwolniony','Włączony tryb Eccentric','W trakcie serii','Menu ustawień','Ustawianie procentu'),
auto='Auto load: przytrzymaj ciężar',
steps=('Trzymanie, około 1,6 s','Wyciągnij linkę','Trzymaj nieruchomo: 3, 2, 1','Koniec odliczania','Dokładanie ciężaru'),
band='Resistance Band: ustawienia pod dolnym przyciskiem',
band_names=('Zwolnione: ustaw maksimum','W serii: bieżący opór','Ustawienia: długość gumy','Ustawienia: zakres ruchu'),
iso='Isokinetic: faza powrotu pod dolnym przyciskiem',
damper='Damper: ustawienia pod dolnym przyciskiem',
damper_names=('Zwolnione: ustaw poziom','W serii: moc szczytowa','Ustawienia: Standard','Ustawienia: Intense'),
iso_names=('Zwolnione: ustaw prędkość','Powrót: prędkość','Powrót: największy opór','Powrót: stały opór'),
isom='Isometric Test: ustawienia pod dolnym przyciskiem',
isom_names=('Zwolnione: ustaw zakres siły','W teście: bieżąca siła','Po teście: szczyt, % wagi ciała','Ustawienia: obrót zmienia wagę'),
cardio='Cardio: Row albo Ski',
cardio_names=('Przed startem: ustaw opór','Przytrzymaj: dystanse','W trakcie: tempo','Po treningu: dystans i czas','Ustawienia Row: zużycie'),
start='Ekran startowy: bateria Voltry i połączenie',
start_names=('Po włączeniu: łączy się','Połączono: wybierz tryb','Z górnego paska','Pierwsze użycie lub rozłączono'),
modes='Inne tryby',
pick='Wybór trybu: obróć pokrętło na ekranie startowym',
pick_names=('Żaden tryb nie jest włączony','Zmiana trybu','Inny tryb','Wyjście do menu Voltry','Ustawienia pokrętła'),
mode_names=('Resistance Band: siła','Isokinetic: bieżący opór','Sled Pull: dystans','Sled Pull: zostało do celu','Każdy inny tryb'),
items=[('Bluetooth','Niebieski: połączono, biały: brak. Dotknij: ekran startowy.','ikona 16 px · pole dotyku 220 × 44'),
('Bateria pokrętła','Zielona od 75%, żółta od 25%, niżej czerwona, poniżej 10% mruga.','ikona 29 × 14 px, czcionka 16 px · na kablu symbol USB'),
('Status','Tap to Unload, ładowanie, komunikaty. Tap to Load jest na ciężarze.','czcionka 14 px · y −105'),
('Ciężar','Obrót: 2.5 / 5 kg. Dotknij: załaduj lub zwolnij. Przytrzymaj: auto load.','106 px, po kropce 53 px · pole 236 × 162, y −34'),
('Jednostka','kg albo lb, zgodnie z ustawieniem Voltry.','czcionka 26 px'),
('Linia pod ciężarem','Siła na lince (tylko dodatnia) albo Set i Reps, po załadowaniu.','czcionka 18 px · y +30'),
('Przycisk −0.5 kg','Zmniejsza ciężar o najmniejszy krok.','78 px · x −113, y +65'),
('Przycisk +0.5 kg','Zwiększa ciężar o najmniejszy krok.','78 px · x +113, y +65'),
('Ustawienia / aktywny tryb','Otwiera menu trybów. Włączony tryb zastępuje ikonę.','104 px · y +118 · 10 px od dołu')])
ox,oy,z=100,140,2
def P(p):return ' '.join(f'{ox+x*z:.0f},{oy+y*z:.0f}' for x,y in p)
def badge(n,x,y):return f'<circle cx="{x}" cy="{y}" r="16" fill="{BT}"/>'+txt(str(n),x,y+5.5,16,'#fff','B')
call=[(1,[(128,21),(12,21)]),(2,[(232,21),(348,21)]),(3,[(124,75),(-6,75)]),(4,[(90,140),(-14,140)]),(5,[(311,166),(374,166)]),(6,[(258,204),(268,196),(374,196)]),(7,[(28,245),(-10,245)]),(8,[(332,245),(370,245)]),(9,[(232,298),(352,298)])]

def sheet(L):
    b=f'<rect width="{W}" height="{H}" fill="#eef0f3"/>'
    b+=txt(L['title'],60,72,34,INK,'B','start')+txt(L['note'],60,104,16,SUB,anchor='start')
    b+=f'<g transform="translate({ox} {oy}) scale({z})">{MAIN}</g>'
    for n,p in call:
        b+=f'<polyline points="{P(p)}" fill="none" stroke="#7c8798" stroke-width="1.5"/>'+f'<circle cx="{ox+p[0][0]*z:.0f}" cy="{oy+p[0][1]*z:.0f}" r="3" fill="#7c8798"/>'
        b+=badge(n,ox+p[-1][0]*z,oy+p[-1][1]*z)
    for i,(t,d,m) in enumerate(L['items']):
        y=160+i*78;b+=badge(i+1,926,y)+txt(t,956,y+6,18,INK,'B','start')+txt(d,956,y+28,14.5,INK,anchor='start')+txt(m,956,y+48,13,SUB,anchor='start')
        assert 956+adv(d,'M',14.5)<W-40,d
    for y,head,names,views in ((926,L['others'],L['views'],(IDLES,MODE,SET,MENU,ADJ)),(1306,L['auto'],L['steps'],(HOLDING,PULL,COUNT,DONE,PROG)),(1686,L['modes'],L['mode_names'],(BAND,ISO,SLED,GOAL,OTHER)),(2066,L['start'],L['start_names'],(start(False),start(True),start(True,True),CHOOSE)),(2446,L['band'],L['band_names'],(BUP,BSET,bmenu(False,False),bmenu(True,True))),(2826,L['iso'],L['iso_names'],(IUP,imenu('Auto','10.0 kg',False,0),imenu('0.50 m/s','10.0 kg',False,1),imenu('Auto','10.0 kg',True,2))),(3206,L['damper'],L['damper_names'],(DUP,DSET,dmenu(False),dmenu(True))),(3586,L['isom'],L['isom_names'],(MUP,MSET,MRES,MMENU)),(3966,L['cardio'],L['cardio_names'],(CUP,CDIST,CSET,CRES,CMENU)),(4346,L['pick'],L['pick_names'],(ring(0,8,'Tap to open'),ring(3,9,'Tap to open'),ring(4,9,'Tap to open'),ring(8,9,'Tap to open'),KNOB))):
        b+=txt(head,60,y,24,INK,'B','start')
        for i,(t,s) in enumerate(zip(names,views)):
            x=60+i*292;b+=f'<g transform="translate({x} {y+24}) scale(.7556)">{s}</g>'+txt(t,x+136,y+330,16,INK,'B')
    return re.sub(r' id="[^"]*"','',b)   # the screens repeat, ids must not

def png(body,out):
    """Quick Look draws a square thumbnail, so draw on a square page and crop it."""
    if not shutil.which('qlmanage'):
        print('no qlmanage, skipped',out);return
    N=max(W,H)
    with tempfile.TemporaryDirectory() as d:
        open(d+'/s.svg','w').write(svg(N,N,f'0 0 {N} {N}',body))
        subprocess.run(['qlmanage','-t','-s',str(2*N),'-o',d,d+'/s.svg'],check=True,capture_output=True)
        Image.open(d+'/s.svg.png').convert('RGB').crop((0,0,2*W,2*H)).save(out,optimize=True)

for L in (EN,PL):
    out=f"{R}/docs/{L['dir']}/"
    os.makedirs(out,exist_ok=True)
    main=re.sub(r' id="([^"]*)"',lambda m:' id="%s"'%L['ids'].get(m[1],m[1]),MAIN)
    open(out+L['main']+'.svg','w').write(svg(360,360,'0 0 360 360',main))
    body=sheet(L)
    open(out+L['sheet']+'.svg','w').write(svg(W,H,f'0 0 {W} {H}',body))
    png(body,out+L['sheet']+'.png')
    print('wrote',out)
