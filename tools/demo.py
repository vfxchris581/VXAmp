"""Renders factory presets with the built-in riff: demo.py <vx_render> <out.wav> "Preset" ..."""
import re,subprocess,sys,os,tempfile,wave,array
here=os.path.dirname(os.path.abspath(__file__)); inc=open(here+'/../plugin/FactoryPresets.inc').read(); cabs=re.findall(r'^\s+\{ "([^"]+)",',open(here+'/../dsp/FactoryCabs.h').read(),re.M)
P={m[0]:m[1:] for m in re.findall(r'\{ "([^"]+)",\s*"[^"]+",\s*"[^"]*",\s*"([^"]+)",\s*"([^"]+)",\s*"([^"]*)" \}',inc)}
out=array.array('h')
for n in sys.argv[3:]:
    c,p,v=P[n]; f=tempfile.mktemp(); print(n,subprocess.check_output([sys.argv[1],f,f'cab={cabs.index(c)}',f'parcab={cabs.index(p)}']+v.split()).decode().strip())
    a=array.array('f'); a.frombytes(open(f,'rb').read()); os.remove(f); out.extend(int(max(-1,min(1,x*1.2))*32767) for x in a); out.extend([0]*48000)
w=wave.open(sys.argv[2],'wb'); w.setparams((2,2,48000,0,'NONE','')); w.writeframes(out.tobytes())
