def edges(c):
    c=c.astype(float); m=(c[...,3:]>127)*1.; r=c[...,:3]*m; o=[]
    for s in range(4):
        sl=[(slice(None),slice(None),slice(0,4)),(slice(None),slice(None),slice(12,16)),(slice(None),slice(0,4)),(slice(None),slice(12,16))][s]
        x,w=r[sl],m[sl]
        if s>1: x,w=x.swapaxes(1,2),w.swapaxes(1,2)
        n=len(c); x=x.reshape(n,4,4,4,3).sum((2,3)); w=w.reshape(n,4,4,4,1).sum((2,3)); o.append(np.concatenate([x/np.maximum(w,1),(w>=12)*1.],-1))
    return np.stack(o,1)  # n,4,4,4
