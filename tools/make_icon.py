"""Draws plugin/icon.png: a glowing tube behind a V-shaped grille."""
import cairocffi as c, math, os
S=1024; s=c.ImageSurface(c.FORMAT_ARGB32,S,S); g=c.Context(s)
def rr(x,y,w,h,r):
    g.new_path()
    for a,(cx,cy) in enumerate([(x+w-r,y+r),(x+w-r,y+h-r),(x+r,y+h-r),(x+r,y+r)]): g.arc(cx,cy,r,(a-1)*math.pi/2,a*math.pi/2)
    g.close_path()
rr(72,72,880,880,190); p=c.LinearGradient(0,72,0,952); p.add_color_stop_rgb(0,.15,.155,.17); p.add_color_stop_rgb(1,.055,.058,.066); g.set_source(p); g.fill()
rr(72,72,880,880,190); g.clip()
p=c.RadialGradient(512,600,20,512,600,430); p.add_color_stop_rgba(0,1,.62,.34,1); p.add_color_stop_rgba(.35,1,.36,.16,.75); p.add_color_stop_rgba(1,.8,.16,.05,0); g.set_source(p); g.paint()
g.set_source_rgb(.06,.063,.072)
for i in range(-14,15):
    if i%2==0: continue
    x=512+i*34; g.rectangle(x-9,72,18,880); g.fill()
g.set_line_join(c.LINE_JOIN_MITER); g.set_line_width(104); g.set_source_rgb(.06,.063,.072); g.move_to(250,250); g.line_to(512,790); g.line_to(774,250); g.stroke_preserve(); 
g.set_line_width(66); g.set_source_rgb(.935,.915,.87); g.stroke()
s.write_to_png(os.path.join(os.path.dirname(__file__),'..','plugin','icon.png'))
