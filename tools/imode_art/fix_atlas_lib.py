"""Shared by fix_atlas.py and fix_drawings.py."""
import numpy as np
def blocks(s,n): m=(s[...,3]>127)*1.; w=m.reshape(4,n,4,n).sum((1,3)); return (s[...,:3].astype(float)*m[...,None]).reshape(4,n,4,n,3).sum((1,3))/np.maximum(w,1)[...,None],w/(n*n)
def judge(p,q):
    a,wa=blocks(p,8); b,wb=blocks(q,4); k=(wa>.2)&(wb>.2)
    if not k.any(): return 99,99,0
    e=np.abs(a-b).mean(-1)[k]; m,o=p[...,3]>127,q[...,3]>127
    h=p.reshape(16,2,16,2,4).astype(float).mean((1,3)); u=(h[...,3]>127)&o; x,y=h[u][:,:3].mean(1),q[u][:,:3].astype(float).mean(1)
    c=1. if x.std()<6 or y.std()<6 else float(np.corrcoef(x,y)[0,1]); iou=u.sum()/max(((h[...,3]>127)|o).sum(),1); return e.mean(),e.max(),min(c,1 if iou>.7 else 0)
def hue(p,q):
    """mean distance of the blocks' colour differences (r-g, b-g): the tint, whatever the brightness"""
    a,wa=blocks(p,8); b,wb=blocks(q,4); k=(wa>.2)&(wb>.2)
    if not k.any(): return 0
    d=lambda s:np.stack([s[...,0]-s[...,1],s[...,2]-s[...,1]],-1); return float(np.abs(d(a)-d(b)).mean(-1)[k].mean())
def recolour(p,q):
    h=p.reshape(16,2,16,2,4).astype(float); m=(h[...,3]>127)*1.; h=(h[...,:3]*m[...,None]).sum((1,3))/np.maximum(m.sum((1,3)),1)[...,None]; has=m.sum((1,3))>=2; o=q.copy()
    for c in {tuple(v) for v in q[q[...,3]>127][:,:3].tolist()}:
        s=(q[...,:3]==c).all(-1)&(q[...,3]>127); t=s&has
        if t.any(): o[s,:3]=np.median(h[t],0).round()
    # the i-mode drawing keeps its own light and dark: only tint and overall brightness come from Android
    m=q[...,3]>127; u=m&has
    if u.sum()>8:
        lq=q[...,:3].astype(float).mean(-1); lo=o[...,:3].astype(float).mean(-1); la=h.mean(-1); k=min(1.,la[u].std()/max(lq[u].std(),1e-6)) if lq[u].std()>3 else 1.
        want=la[u].mean()+(lq-lq[u].mean())*k; o[m,:3]=np.clip(o[m][:,:3]*np.clip(np.clip(want[m],0,255)/np.maximum(lo[m],4),.65,1.45)[:,None],0,255).round()
    return o
