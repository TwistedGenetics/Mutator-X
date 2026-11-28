import numpy as np, struct, sys
def rd(f):
    b=open(f,'rb').read(); i=12
    while i<len(b):
        cid=b[i:i+4]; n=struct.unpack('<I',b[i+4:i+8])[0]
        if cid==b'fmt ': ch=struct.unpack('<H',b[i+10:i+12])[0]
        if cid==b'data': d=b[i+8:i+8+n]; break
        i+=8+n+(n&1)
    return np.frombuffer(d,dtype=np.float32).reshape(-1,ch).mean(1)
sr=44100; f0=55.0; beat=60/170
for k in sys.argv[1:]:
    x=rd('/tmp/demo/'+k+'.wav'); N=16384; win=np.hanning(N); S=[]; t=1.0
    while t+N/sr<12.0:
        s=int(t*sr); X=np.abs(np.fft.rfft(x[s:s+N]*win))
        S.append(20*np.log10(np.array([X[int(round(f0*m*N/sr))-2:int(round(f0*m*N/sr))+3].max() for m in range(1,41)])+1e-9)); t+=beat
    S=np.array(S); S-=S.max()
    d1=np.mean(np.abs(S[1:]-S[:-1])); d4=np.mean(np.abs(S[4:]-S[:-4])); d8=np.mean(np.abs(S[8:]-S[:-8]))
    print('%-17s beat-to-beat %5.2f dB | 1 bar apart %5.2f dB | 2 bars apart %5.2f dB | fundamental sd %.3f dB | H2 sd %.3f dB | H3-40 sd %.2f dB'%(k,d1,d4,d8,np.std(S[:,0]),np.std(S[:,1]),np.mean(np.std(S[:,2:],axis=0))))
