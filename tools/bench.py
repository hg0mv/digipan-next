import sys, re
from chan import run
mode=int(sys.argv[1]); off=float(sys.argv[3]); fd=float(sys.argv[4]); ppm=float(sys.argv[5]) if len(sys.argv)>5 else 0
text="ABCDEFGHIJKL"*6   # 6 frames
for snr in map(float,sys.argv[2].split(",")):
    tot=0; ok=0; N=8
    for s in range(N):
        o,e=run(mode,snr,fd=fd,off=off,ppm=ppm,text=text,seed=s+10)
        m=re.search(r"ok=(\d+) bad=(\d+)",e); ok+=int(m.group(1)); tot+=6
    print(f"snr {snr}: frames ok {ok}/{tot}  FER~{1-ok/tot:.2f}",flush=True)
