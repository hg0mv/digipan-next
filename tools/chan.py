import numpy as np, subprocess, sys
from scipy.signal import hilbert
def run(mode, snr, fd=0.0, off=0.0, ppm=0.0, text="CQ CQ DE HA5XYZ HA5XYZ PSE K CQ DX", seed=1, fc=1000.0):
    rng=np.random.default_rng(seed)
    subprocess.run(["./pskdx_test","enc",str(mode),str(fc),text,"/tmp/e.f32"],check=True)
    x=np.fromfile("/tmp/e.f32",dtype=np.float32).astype(np.float64)
    pad=np.zeros(8000*3); x=np.concatenate([pad,x,pad])
    n=len(x); t=np.arange(n)/8000.0
    a=hilbert(x)
    if fd>0:
        # Rayleigh flat fading, gaussian doppler spectrum (sigma=fd)
        m=n+2000; w=rng.standard_normal(m)+1j*rng.standard_normal(m)
        F=np.fft.fft(w); fr=np.fft.fftfreq(m,1/8000.0); F*=np.exp(-fr**2/(4*fd**2)); g=np.fft.ifft(F)[:n]
        g/=np.sqrt(np.mean(abs(g)**2)); a=a*g
    a=a*np.exp(2j*np.pi*off*t)
    if ppm: 
        tt=t*(1+ppm*1e-6); a=np.interp(tt,t,a.real)+1j*np.interp(tt,t,a.imag)
    y=a.real
    ps=np.mean(y**2)*0+0.5*np.mean(abs(a)**2)   # avg signal power
    # active-signal power (exclude padding)
    ps=np.mean(y[24000:-24000]**2)
    pn=ps/10**(snr/10)*(4000.0/2500.0)          # noise power in 4kHz -> SNR in 2500Hz
    y=y+rng.standard_normal(n)*np.sqrt(pn)
    y.astype(np.float32).tofile("/tmp/c.f32")
    r=subprocess.run(["./pskdx_test","dec",str(mode),str(fc),"/tmp/c.f32"],capture_output=True,text=True)
    return r.stdout, r.stderr.strip()
if __name__=="__main__":
    mode=int(sys.argv[1]); 
    for snr in map(float,sys.argv[2].split(",")):
        ok=0;N=6
        for s in range(N):
            o,e=run(mode,snr,seed=s,off=float(sys.argv[3]) if len(sys.argv)>3 else 0, fd=float(sys.argv[4]) if len(sys.argv)>4 else 0)
            ok+= o.strip()=="CQ CQ DE HA5XYZ HA5XYZ PSE K CQ DX"
        print(snr,"full-msg ok",ok,"/",N,"|",o.strip()[:50],e.split("\n")[-1])
