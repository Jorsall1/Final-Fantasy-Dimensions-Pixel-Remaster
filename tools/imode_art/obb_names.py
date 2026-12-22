import struct,re,collections
def entries(p='orig/android/assets/main.obb'):
    raw=open(p,'rb').read(); d=raw[:4]+raw[4:].translate(bytes(i^0x14 for i in range(256)))
    end,n=struct.unpack_from('<2I',d,4); off=struct.unpack_from('<%dI'%(n+1),d,12); b0=off[0]
    _,_,no,bs,cnt=struct.unpack_from('<5I',d,b0); r={}
    for i in range(cnt):
        a,s,_,bl,o=struct.unpack_from('<4IQ',d,b0+20+24*i); p=b0+no+a; l=d[p]; r[d[p+1:p+1+l].decode()]=(off[bl]+o,s)
    return d,r
if __name__=='__main__':
    d,r=entries(); print(len(r)); c=collections.Counter(re.sub(r'\d+','N',k) for k in r); print(c.most_common(80)); print([k for k in r if re.match('(sys|fe|btl|ic|ti)',k)][:150])
