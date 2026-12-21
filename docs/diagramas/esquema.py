"""Genera docs/img/esquema.svg: esquema de conexiones de MARCHA v0.3.0.
Uso: python docs/diagramas/esquema.py   (pines en components/board_pins/include/board_pins.h)"""
import os
W,H=1600,1620;o=[];a=o.append
def T(x,y,s,z=16,an='start',c='#0B1640',w=400):a(f'<text x="{x}" y="{y}" font-size="{z}" text-anchor="{an}" fill="{c}" font-weight="{w}">{s}</text>')
def L(p,c='#0B1640',w=3.2):a(f'<polyline points="{p}" fill="none" stroke="{c}" stroke-width="{w}" stroke-linejoin="round"/>')
def dot(x,y,c='#0B1640',r=5):a(f'<circle cx="{x}" cy="{y}" r="{r}" fill="{c}"/>')
def box(x,y,w,h,t,sub=''):
  a(f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="10" fill="#fff" stroke="#0B1640" stroke-width="2.5"/>');T(x+12,y+26,t,17,w=700)
  if sub:T(x+12,y+46,sub,13,c='#475569')
def G(x,y):
  L(f'{x},{y} {x},{y+12}','#334155',3)
  for i,k in enumerate((14,9,4)):L(f'{x-k},{y+12+i*5} {x+k},{y+12+i*5}','#334155',3)
def V(x,y):L(f'{x},{y} {x},{y-12}','#d11a2a',3);L(f'{x-11},{y-12} {x+11},{y-12}','#d11a2a',3);T(x,y-18,'3V3',13,'middle','#d11a2a',700)
def Rh(x,y,t):a(f'<rect x="{x-32}" y="{y-11}" width="64" height="22" fill="#fff" stroke="#0B1640" stroke-width="2.2"/>');T(x,y-17,t,13,'middle')
def Rv(x,y,t):a(f'<rect x="{x-11}" y="{y-28}" width="22" height="56" fill="#fff" stroke="#0B1640" stroke-width="2.2"/>');T(x+18,y+5,t,13)
def pwr(x,y,lbl,kind):  # pin de alimentacion a la derecha de un modulo
  L(f'{x},{y} {x+40},{y}','#d11a2a' if kind=='v' else '#334155',2.5);T(x+6,y-6,lbl,12)
  (V if kind=='v' else (lambda X,Y:G(X,Y)))(x+40,y) if kind=='g' else (L(f'{x+40},{y} {x+40},{y-14}','#d11a2a',2.5),V(x+40,y-14))
T(40,46,'MARCHA v0.3.0: esquema de conexiones',28,w=700)
T(40,74,'Placa AZ-Delivery ESP32 NodeMCU (WROOM-32) alimentada por una batería externa por micro-USB. Pines en components/board_pins/include/board_pins.h',14,c='#475569')
EX,EY=50,100
a(f'<rect x="{EX}" y="{EY}" width="240" height="1480" rx="10" fill="#eef2ff" stroke="#0B1640" stroke-width="2.5"/>');T(EX+12,EY+28,'ESP32-WROOM-32',17,w=700);T(EX+12,EY+48,'AZ-Delivery NodeMCU',13,c='#475569')
P=dict(GPIO21=280,GPIO22=320,GPIO34=390,GPIO39=430,GPIO16=570,GPIO17=610,GPIO25=650,GPIO36=795,GPIO33=970,GPIO32=1070,GPIO19=1280,GPIO18=1480)
X0=EX+240
for n,y in P.items():T(X0-12,y+6,n,16,'end',w=700);dot(X0,y)
T(EX+12,EY+90,'3V3 y GND: a los',13,c='#475569');T(EX+12,EY+108,'símbolos de cada bloque',13,c='#475569')
# I2C
box(620,110,250,100,'OLED 128×64 (I²C)','0x3C · en el mango')
L(f'{X0},280 1100,280','#8b3fd1');L(f'{X0},320 1100,320','#2350F5')
L('690,280 690,210','#8b3fd1');dot(690,280,'#8b3fd1');dot(690,210,'#8b3fd1');T(682,232,'SDA',12,'end',w=700)
L('780,320 780,210','#2350F5');dot(780,320,'#2350F5');dot(780,210,'#2350F5');T(788,232,'SCL',12,w=700)
pwr(870,140,'VCC','v');pwr(870,180,'GND','g')
T(330,270,'SDA',13,c='#8b3fd1',w=700);T(330,310,'SCL',13,c='#2350F5',w=700);T(450,300,'bus I²C compartido · 400 kHz',12,c='#475569')
box(1100,200,280,290,'IMU (I²C)','en la caja')
for n,y,c in(('SDA',280,'#8b3fd1'),('SCL',320,'#2350F5'),('INT1',390,'#0f766e'),('INT2 (sin uso)',430,'#64748b')):dot(1100,y,c);T(1112,y+5,n,13,w=700)
L(f'{X0},390 1100,390','#0f766e');L(f'{X0},430 1100,430','#64748b')
T(330,380,'despierta del deep sleep (ext1)',12,c='#0f766e')
T(1112,470,'SA0',13,w=700);L('1100,465 1070,465 1070,470','#334155',2.5);G(1070,470)
pwr(1380,280,'VCC','v');pwr(1380,320,'GND','g')
# GPS
box(860,505,430,200,'GPS Adafruit 746','UART2 · 9600 baudios · en la caja')
for n,y,c in(('TX (sale del GPS)',570,'#c2410c'),('RX (entra al GPS)',610,'#ea580c'),('EN (nivel bajo = apagado)',650,'#a16207')):L(f'{X0},{y} 860,{y}',c);dot(860,y,c);T(872,y+5,n,13,w=700)
pwr(1290,590,'VIN','v');pwr(1290,630,'GND','g')
T(872,690,'VIN a 3V3 (admite 3,0-5,5 V). No usar su pin «3.3V», es una salida',12,c='#b91c1c')
# FSR
y=P['GPIO36'];L(f'{X0},{y} 700,{y}','#0e7490');dot(700,y)
L(f'700,{y} 700,{y-30}');a(f'<rect x="686" y="{y-72}" width="28" height="42" rx="14" fill="#fff" stroke="#0B1640" stroke-width="2.2"/>');L(f'700,{y-72} 700,{y-92}','#d11a2a',2.5);V(700,y-92)
L(f'700,{y} 700,{y+18}');Rv(700,y+46,'10 kΩ');L(f'700,{y+74} 700,{y+80}');G(700,y+80)
T(740,y-44,'FSR402 en la empuñadura',15,w=700);T(740,y-22,'Divisor: 3V3 → FSR → GPIO36 (ADC1_CH0) → 10 kΩ → GND',13,c='#475569')
# Pulsadores
for k,t,c,s in(('GPIO33','Pulsador SOS: lateral izquierdo, atrás','#dc2626','GPIO33 es RTC: despierta del deep sleep (ext0)'),('GPIO32','Pulsador AUX: lateral derecho, delante','#2350F5','Pull-up interna. Activos a nivel bajo')):
  y=P[k];L(f'{X0},{y} 700,{y}',c);L(f'700,{y} 746,{y-20}',c);L(f'754,{y} 800,{y}','#334155');L(f'800,{y} 800,{y+2}','#334155');G(800,y+2)
  dot(700,y);dot(754,y);T(850,y+6,t,15,w=700);T(850,y+28,s,12,c='#475569')
y=P['GPIO33'];L(f'560,{y} 560,{y-22}');dot(560,y);Rv(560,y-50,'10 kΩ');L(f'560,{y-78} 560,{y-86}','#d11a2a',2.5);V(560,y-86)
# Etapas con BC337
def stage(k,name,notes):
  y0=P[k];L(f'{X0},{y0} 470,{y0}','#FF5A1F');Rh(510,y0,'1 kΩ');L(f'542,{y0} 690,{y0}','#FF5A1F')
  L(f'600,{y0} 600,{y0+18}');dot(600,y0);Rv(600,y0+46,'10 kΩ');L(f'600,{y0+74} 600,{y0+90} 740,{y0+90}');G(740,y0+90)
  a(f'<circle cx="720" cy="{y0}" r="36" fill="#fff" stroke="#0B1640" stroke-width="2.5"/>');L(f'690,{y0} 708,{y0}','#FF5A1F');L(f'708,{y0-20} 708,{y0+20}','#0B1640',5)
  L(f'708,{y0-10} 740,{y0-30} 740,{y0-70}');L(f'708,{y0+10} 740,{y0+30} 740,{y0+90}');a(f'<path d="M740 {y0+30}l-14-2 7-10z" fill="#0B1640"/>')
  T(772,y0+6,'BC337 (NPN)',15,w=700);T(748,y0-46,'C',12);T(748,y0+56,'E',12)
  L(f'740,{y0-70} 1000,{y0-70}');dot(960,y0-70)
  a(f'<rect x="1000" y="{y0-100}" width="120" height="60" rx="8" fill="#fff" stroke="#0B1640" stroke-width="2.5"/>');T(1060,y0-64,name,15,'middle',w=700);T(1008,y0-84,'−',14);T(1112,y0-84,'+',14,'end')
  L(f'1120,{y0-70} 1170,{y0-70} 1170,{y0-130}','#d11a2a',2.5);dot(1170,y0-130,'#d11a2a');L(f'1170,{y0-130} 1170,{y0-150}','#d11a2a',2.5);V(1170,y0-150)
  L(f'960,{y0-70} 960,{y0-88}');a(f'<path d="M944 {y0-88}h32l-16-24z" fill="#fff" stroke="#0B1640" stroke-width="2"/>');L(f'944,{y0-114} 976,{y0-114}','#0B1640',4);L(f'960,{y0-114} 960,{y0-130} 1170,{y0-130}','#0B1640',2.2)
  T(936,y0-96,'1N4148',13,'end')
  for i,t in enumerate(notes):T(1210,y0-80+i*22,t,13,c='#475569')
stage('GPIO19','Zumbador',('Zumbador electromecánico de 3 V','Rojo a 3V3, negro al colector'))
stage('GPIO18','Motor',('Motor de vibración MM00VBR','Condensador de 100-470 µF','entre 3V3 y GND, junto al motor'))
T(330,P['GPIO19']-12,'zumbador',12,c='#c2410c');T(330,P['GPIO18']-12,'motor',12,c='#c2410c')
T(330,P['GPIO36']-12,'FSR (ADC)',12,c='#0e7490')
d=os.path.join(os.path.dirname(os.path.abspath(__file__)),'..','img');os.makedirs(d,exist_ok=True)
open(os.path.join(d,'esquema.svg'),'w',encoding='utf-8').write(f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {W} {H}" width="{W}" height="{H}" font-family="DejaVu Sans,Arial,sans-serif"><rect width="{W}" height="{H}" fill="#fff"/>'+''.join(o)+'</svg>')
