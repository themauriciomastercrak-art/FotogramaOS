#!/usr/bin/env python3
"""Genera los sonidos y las flechas de recursos/. Todo es propio: no usa grabaciones de terceros.
Necesita numpy y cairosvg."""
import os, sys, wave
import numpy as np, cairosvg
R=48000; rng=np.random.default_rng(7)
out=sys.argv[1] if len(sys.argv)>1 else os.path.join(os.path.dirname(__file__),"..","recursos")
def t(d): return np.arange(int(R*d))/R
def noise(d): return rng.standard_normal(int(R*d))
def band(x,f0,f1,q=.35):
    """Paso banda móvil (filtro de estado variable) de f0 a f1 Hz."""
    f=2*np.sin(np.pi*np.minimum(np.geomspace(f0,f1,len(x)),R/6.5)/R); lo=bp=0.; y=np.empty_like(x)
    for i in range(len(x)):
        lo+=f[i]*bp; hi=x[i]-lo-q*bp; bp+=f[i]*hi; y[i]=bp
    return y
def sweep(f0,f1,d): return np.sin(2*np.pi*np.cumsum(np.geomspace(f0,f1,int(R*d)))/R)
def exp(d,k): return np.exp(-t(d)*k)
def bell(f,d,k,parts=((1,1),(2.76,.5),(5.4,.25),(8.9,.12))):
    return sum(a*np.sin(2*np.pi*f*m*t(d))*np.exp(-t(d)*k*(1+.6*i)) for i,(m,a) in enumerate(parts))
def mix(*xs):
    n=max(int(o*R)+len(x) for o,x in xs); y=np.zeros(n)
    for o,x in xs: y[int(o*R):int(o*R)+len(x)]+=x
    return y
def hump(d,peak=.6,p=2): u=t(d)/d; return np.where(u<peak,(u/peak)**p,((1-u)/(1-peak))**1.3)
click=lambda f=2500,d=.03: np.sin(2*np.pi*f*t(d))*exp(d,180)
S={
 "barrido":("Barrido",lambda:band(noise(.55),300,5000)*hump(.55)),
 "barrido_corto":("Barrido corto",lambda:band(noise(.28),900,7000)*hump(.28,.5)),
 "barrido_grave":("Barrido grave",lambda:band(noise(.9),2500,120)*hump(.9,.35)),
 "pop":("Pop",lambda:sweep(420,1100,.09)*exp(.09,28)),
 "burbuja":("Burbuja",lambda:mix((0,sweep(300,900,.1)*exp(.1,25)),(.11,sweep(450,1400,.09)*exp(.09,28)*.8))),
 "clic":("Clic",lambda:mix((0,click()),(.05,click(1800)*.6))),
 "campanita":("Campanita",lambda:bell(1318,1.6,3.2)),
 "exito":("Éxito",lambda:mix(*[(i*.09,bell(f,1.1,4)) for i,f in enumerate((784,988,1175,1568))])),
 "error":("Error",lambda:mix(*[(o,np.sign(np.sin(2*np.pi*f*t(.18)))*.5*hump(.18,.05,1)) for o,f in ((0,196),(.2,147))])),
 "notificacion":("Notificación",lambda:mix((0,bell(880,.7,6)),(.14,bell(1175,.9,5)))),
 "golpe":("Golpe",lambda:mix((0,sweep(170,38,.7)*exp(.7,6)*1.3),(0,noise(.05)*exp(.05,90)*.5))),
 "impacto":("Impacto de cine",lambda:mix((0,sweep(110,28,2.2)*exp(2.2,1.8)*1.3),(0,band(noise(1.6),900,90)*exp(1.6,3.5)*.9))),
 "tension":("Subida de tensión",lambda:mix((0,band(noise(2.2),200,7000)*(t(2.2)/2.2)**2),(0,sweep(110,880,2.2)*(t(2.2)/2.2)**2*.35))),
 "camara":("Foto",lambda:mix((0,band(noise(.05),3500,2500)*exp(.05,60)*2),(.09,band(noise(.07),2800,1800)*exp(.07,45)*2))),
 "tecla":("Tecla",lambda:mix((0,band(noise(.03),4000,2200)*exp(.03,130)*2),(.012,np.sin(2*np.pi*190*t(.05))*exp(.05,70)*.5))),
 "tictac":("Tictac",lambda:mix(*[(i*.5,click(2100 if i%2 else 2700,.04)) for i in range(6)])),
 "caja":("Caja registradora",lambda:mix((0,band(noise(.08),3000,2000)*exp(.08,40)),(.1,bell(2093,1.2,4)),(.17,bell(2637,1.2,4)))),
 "magia":("Magia",lambda:mix(*[(i*.055,bell(f,.9,5)*.7) for i,f in enumerate((1047,1319,1568,2093,2637,3136,4186))])),
 "redoble":("Redoble",lambda:mix(*[(i*.045,band(noise(.09),1200,700)*exp(.09,35)*(.35+.65*i/40)) for i in range(40)],(1.8,sweep(170,38,.7)*exp(.7,6)),(1.8,noise(1.2)*exp(1.2,4)*.25))),
 "bocina":("Bocina",lambda:mix(*[(o,sum(np.sign(np.sin(2*np.pi*f*t(d)))*.3 for f in (311,392,466))*hump(d,.03,1)) for o,d in ((0,.14),(.18,.14),(.36,.75))])),
}
d=os.path.join(out,"sonidos"); os.makedirs(d,exist_ok=True); names=[]
for k,(n,f) in S.items():
    x=f(); e=int(R*.004); x[:e]*=np.linspace(0,1,e); e=min(len(x),int(R*.02)); x[-e:]*=np.linspace(1,0,e)
    x=x/np.abs(x).max()*.72
    with wave.open(os.path.join(d,k+".wav"),"wb") as w:
        w.setnchannels(1); w.setsampwidth(2); w.setframerate(R); w.writeframes((x*32767).astype("<i2").tobytes())
    names.append(f"{k}|{n}")
open(os.path.join(d,"lista.txt"),"w",encoding="utf-8").write("\n".join(names))
W='fill="none" stroke-linecap="round" stroke-linejoin="round"'
def two(p,c,w=26): return f'<g {W}><g stroke="#fff" stroke-width="{w+16}">{p}</g><g stroke="{c}" stroke-width="{w}">{p}</g></g>'
V={
 "dib_flecha":("Flecha",two('<path d="M40 330C120 150 260 110 420 190"/><path d="M330 110L428 192L322 262"/>',"#ff3b4e")),
 "dib_flecha_abajo":("Flecha abajo",two('<path d="M256 60C220 190 290 260 256 440"/><path d="M160 350L256 446L352 350"/>',"#ff3b4e")),
 "dib_circulo":("Círculo",two('<path d="M400 120C300 40 110 70 70 220C40 350 160 450 290 430C430 410 480 270 420 170C390 120 330 90 250 92"/>',"#ff3b4e",20)),
 "dib_subrayado":("Subrayado",two('<path d="M40 230C180 200 330 200 472 222"/><path d="M90 300C220 276 320 278 430 292"/>',"#ffc531")),
 "dib_tacha":("Tachado",two('<path d="M90 90L422 422"/><path d="M422 90L90 422"/>',"#ff3b4e",34)),
 "dib_visto":("Visto",two('<path d="M80 270L205 395L440 110"/>',"#25c26e",38)),
 "dib_globo":("Globo de texto",'<path d="M256 60C120 60 40 132 40 222c0 60 34 108 90 138l-24 92 108-68c14 2 28 2 42 2 136 0 216-74 216-164S392 60 256 60Z" fill="#fff" stroke="#16171b" stroke-width="14" stroke-linejoin="round"/>'),
 "dib_estallido":("Estallido",'<path d="'+"M"+"L".join(f"{256+(236 if i%2==0 else 158)*np.cos(i*np.pi/14):.0f} {256+(236 if i%2==0 else 158)*np.sin(i*np.pi/14):.0f}" for i in range(28))+'Z" fill="#ffc531" stroke="#fff" stroke-width="14" stroke-linejoin="round"/>'),
}
d=os.path.join(out,"stickers"); lst=[]
for k,(n,s) in V.items():
    cairosvg.svg2png(bytestring=f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 512 512">{s}</svg>'.encode(),write_to=os.path.join(d,k+".png"),output_width=512); lst.append(f"{k}|{n}")
p=os.path.join(d,"emojis.txt")
open(os.path.join(d,"lista.txt"),"w",encoding="utf-8").write("\n".join(lst)+"\n"+open(p,encoding="utf-8").read())
