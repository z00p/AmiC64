"""fir27.py: the 27-tap filter of resid2x_engine.c mode 4 (25 Dec 2026): from 2x rate down to Paula's, undoing Paula's
hold and the voice averaging up to 10 kHz, with one pole at 21 kHz (level with three real 6581s)."""
import numpy as np
R=22255; F2=2*R
f=np.linspace(0,R,2001)
def design(n,roll,pe=9500,sb=12400,ws=.6):
    """symmetric n taps at 2R. pass 0-pe: undo Paula's hold and the averaging, times a gentle C64 output roll-off; stop from sb"""
    M=(n-1)//2; C=np.hstack([np.ones((len(f),1))]+[2*np.cos(2*np.pi*f*k/F2)[:,None] for k in range(1,M+1)])
    tgt=1/(np.sinc(f/R)*np.sinc(f/F2))/np.sqrt(1+(f/roll)**2); D=np.where(f<=pe,tgt,0); w=np.where(f<=pe,1.,np.where(f>=sb,ws,0)); w=np.where(f<200,20,w)
    h,*_=np.linalg.lstsq(C*w[:,None],D*w,rcond=None); q=np.round(np.r_[h[:0:-1],h]*4096).astype(int); q[M]+=4096-q.sum(); return q
def resp(q): M=(len(q)-1)//2; return q[M]/4096+sum(2*q[M+k]/4096*np.cos(2*np.pi*f*k/F2) for k in range(1,M+1))
if __name__ == "__main__":
    print([int(x) for x in design(27, 21000, 10000, 12255)][:14])
