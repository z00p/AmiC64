"""pgojoin.py <core profile dir> <app run 1 (.gcda tree)> <app run 2> ... <out>: one profile for AmiC64 out of several recordings.
Run in WSL with python3 -I. Each tree has CMakeFiles/AmiC64.dir/... in it.
 1. the app runs (sound: High quality with a 6581 and with an 8580, Fast, FastSID: a setting no run used counts as cold code
    and gets built small) are merged with gcov-tool, byte order swapped for it and back;
 2. per function: the core recording (x64-resid, ten games) where the function has the same shape, else the app's.
    SID and sound files always come from the app runs.
Train on more than music: with only busy tunes in it the profile made Bounder's in-game sound 0.13 ms a frame slower.
amiga/profile.txz (26 Dec 2026): the sound files (sidbox/resid, resid2x, sid) from seven runs (Wizball and IK+ High 6581 and 8580, Bounder in
the game High 6581, Commando Fast and FastSID), all the others as in 1.2.2's profile, which timed a little better than the new ones.
The summary goes before the functions (gcc reads in order: after them it counts as empty, and everything looks cold).
gcov on the Amiga: never add to an existing profile with AmiC64 itself: the second run crashed the machine at exit
(WinUAE, 25 Dec 2026, probably the A1200 too). x64-resid does it without trouble."""
import array,subprocess,sys
CORE,*RUNS,OUT=sys.argv[1:]; T=OUT.rstrip('/')+'-tmp/'
import struct,os,re,shutil
def files(r): return {(d+'/'+f).split('AmiC64.dir/',1)[1]:d+'/'+f for d,_,fs in os.walk(r) for f in fs if f.endswith('.gcda')}
def recs(p):   # header, summary records, {(ident,line,cfg): words}
    b=open(p,'rb').read(); w=list(struct.unpack('>%dI'%(len(b)//4),b)); i=3; f={}; other=[]; cur=None
    while i<len(w) and w[i]:
        n=w[i+1]; r=w[i:i+2+n]
        if w[i]==0x01000000:
            cur=tuple(r[2:5]) if n else None
            if cur: f[cur]=[]
        if cur and w[i]>>24==1: f[cur]+=r
        elif w[i]>>24!=1: other+=r; cur=None
        i+=2+n
    return w[:3],other,f
def swap(root):
    for d,_,fs in os.walk(root):
        for f in fs:
            if f.endswith('.gcda'):
                a=array.array('I',open(d+'/'+f,'rb').read()); a.byteswap(); open(d+'/'+f,'wb').write(a.tobytes())
shutil.rmtree(T,1)
shutil.copytree(RUNS[0],T+'m0'); swap(T+'m0')
for i,r in enumerate(RUNS[1:],1):
    a,b,m='%sm%d'%(T,i-1),'%sr%d'%(T,i),'%sm%d'%(T,i)
    shutil.copytree(r,b); swap(b)
    for d,_,_ in os.walk(a): os.makedirs(m+d[len(a):],exist_ok=True)      # gcov-tool skips files it has no drawer for
    subprocess.run(['/opt/amiga/bin/m68k-amigaos-gcov-tool','merge','-o',m,a,b],check=True)
M_=T+'m%d'%(len(RUNS)-1); swap(M_)
g,m=files(CORE),files(M_); out=OUT+'/CMakeFiles/AmiC64.dir/'; shutil.rmtree(OUT,1)
n=dict(core=0,app=0,swapped=0,files=0)
for f,p in m.items():
    h,o,M=recs(p); sound=re.search(r'/resid/|/sid/|resid2x|resid-tables|src/sound\.c',f)
    if f in g and not sound:
        _,o,G=recs(g[f]); gi={k[0]:k for k in G}; R={}
        for k,v in M.items():
            if k[0] in gi and gi[k[0]][2]==k[2]: R[k]=k_=[v[0],v[1],*k]+G[gi[k[0]]][5:]; n['core']+=1
            else: R[k]=v; n['app']+=1; n['swapped']+=k[0] in gi
        for k,v in G.items():
            if k[0] not in {q[0] for q in M}: R[k]=v
    else: R=M; n['app']+=len(M)
    w=h+o+[x for v in R.values() for x in v]+[0]
    os.makedirs(os.path.dirname(out+f),exist_ok=True); open(out+f,'wb').write(struct.pack('>%dI'%len(w),*w)); n['files']+=1
print(n)
shutil.rmtree(T)
