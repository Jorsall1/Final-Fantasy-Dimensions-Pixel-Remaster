#!/usr/bin/env python3
"""Reference tool (not used by the game or run_tests.sh): lists the bytecode of an i-mode jar class. Read-only, no Java needed.
  python3 tools/imode_menu/read_jar.py j.class                 the class's methods and their sizes
  python3 tools/imode_menu/read_jar.py j.class "a(Lcom/nttdocomo/ui/Graphics;IIII)V"     one method's instructions
  --build Chapter_1 picks another build folder (default Gladiator, 1.7.0)."""
import glob, os, struct, sys, zipfile
ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
z = None


def open_jar(build="Gladiator"):
    global z
    z = zipfile.ZipFile(glob.glob(os.path.join(ROOT, "orig/imode", build + "*/bin/*.jar"))[0])
    return z


N="nop aconst_null iconst_m1 iconst_0 iconst_1 iconst_2 iconst_3 iconst_4 iconst_5 lconst_0 lconst_1 fconst_0 fconst_1 fconst_2 dconst_0 dconst_1 bipush sipush ldc ldc_w ldc2_w iload lload fload dload aload iload_0 iload_1 iload_2 iload_3 lload_0 lload_1 lload_2 lload_3 fload_0 fload_1 fload_2 fload_3 dload_0 dload_1 dload_2 dload_3 aload_0 aload_1 aload_2 aload_3 iaload laload faload daload aaload baload caload saload istore lstore fstore dstore astore istore_0 istore_1 istore_2 istore_3 lstore_0 lstore_1 lstore_2 lstore_3 fstore_0 fstore_1 fstore_2 fstore_3 dstore_0 dstore_1 dstore_2 dstore_3 astore_0 astore_1 astore_2 astore_3 iastore lastore fastore dastore aastore bastore castore sastore pop pop2 dup dup_x1 dup_x2 dup2 dup2_x1 dup2_x2 swap iadd ladd fadd dadd isub lsub fsub dsub imul lmul fmul dmul idiv ldiv fdiv ddiv irem lrem frem drem ineg lneg fneg dneg ishl lshl ishr lshr iushr lushr iand land ior lor ixor lxor iinc i2l i2f i2d l2i l2f l2d f2i f2l f2d d2i d2l d2f i2b i2c i2s lcmp fcmpl fcmpg dcmpl dcmpg ifeq ifne iflt ifge ifgt ifle if_icmpeq if_icmpne if_icmplt if_icmpge if_icmpgt if_icmple if_acmpeq if_acmpne goto jsr ret tableswitch lookupswitch ireturn lreturn freturn dreturn areturn return getstatic putstatic getfield putfield invokevirtual invokespecial invokestatic invokeinterface inv new newarray anewarray arraylength athrow checkcast instanceof monitorenter monitorexit wide multianewarray ifnull ifnonnull goto_w jsr_w".split()
def cp(b):
    n=struct.unpack('>H',b[8:10])[0]; i=10; c=[None]*n; k=1
    while k<n:
        t=b[i]
        if t==1: l=struct.unpack('>H',b[i+1:i+3])[0]; c[k]=(1,b[i+3:i+3+l].decode('utf8','replace')); i+=3+l
        elif t in(3,4): c[k]=(t,struct.unpack('>i',b[i+1:i+5])[0]); i+=5
        elif t in(5,6): c[k]=(t,'long'); i+=9; k+=1
        elif t in(7,8): c[k]=(t,struct.unpack('>H',b[i+1:i+3])[0]); i+=3
        else: c[k]=(t,struct.unpack('>HH',b[i+1:i+5])); i+=5
        k+=1
    return c,i
def ref(c,x):
    e=c[x]
    if e[0] in(9,10,11): nt=c[e[1][1]][1]; return c[c[e[1][0]][1]][1].split('/')[-1]+'.'+c[nt[0]][1]+c[nt[1]][1]
    if e[0] in(7,8): return repr(c[e[1]][1])
    return hex(e[1]&0xffffffff) if e[0]==3 else str(e[1])
def methods(f):
    b=z.read(f); c,i=cp(b); U=lambda p:struct.unpack('>H',b[p:p+2])[0]; i+=6; i+=2+2*U(i)
    for kind in 'fm':
        n=U(i); i+=2
        for _ in range(n):
            nm=c[U(i+2)][1]+c[U(i+4)][1]; a=U(i+6); i+=8
            for _ in range(a):
                L=struct.unpack('>I',b[i+2:i+6])[0]
                if c[U(i)][1]=='Code':
                    cl=struct.unpack('>I',b[i+10:i+14])[0]; yield nm,list(dis(b[i+14:i+14+cl],c))
                i+=6+L
def dis(b,c):
    i=0
    while i<len(b):
        o=b[i]; n=N[o] if o<len(N) else '?'; s=i; a=''
        H=lambda p:struct.unpack('>H',b[p:p+2])[0]; h=lambda p:struct.unpack('>h',b[p:p+2])[0]; I=lambda p:struct.unpack('>i',b[p:p+4])[0]
        if n=='bipush': a=struct.unpack('b',b[i+1:i+2])[0]; i+=2
        elif n=='sipush': a=h(i+1); i+=3
        elif n=='ldc': a=ref(c,b[i+1]); i+=2
        elif o in range(21,26) or o in range(54,59) or n in('ret','newarray'): a=b[i+1]; i+=2
        elif n=='iinc': a=(b[i+1],struct.unpack('b',b[i+2:i+3])[0]); i+=3
        elif 153<=o<=168 or n in('ifnull','ifnonnull'): a='->%x'%(i+h(i+1)); i+=3
        elif n=='tableswitch': p=(i+4)&~3; lo,hi=I(p+4),I(p+8); a=f'{lo}..{hi}'; i=p+12+4*(hi-lo+1)
        elif n=='lookupswitch': p=(i+4)&~3; i=p+8+8*I(p+4)
        elif n in('ldc_w','ldc2_w') or 178<=o<=184 or n in('new','anewarray','checkcast','instanceof'): a=ref(c,H(i+1)); i+=3
        elif n=='invokeinterface': a=ref(c,H(i+1)); i+=5
        elif n=='multianewarray': a=ref(c,H(i+1)); i+=4
        elif n=='wide': i+=6 if b[i+1]==132 else 4
        elif n in('goto_w','jsr_w'): i+=5
        else: i+=1
        yield s,n,a

if __name__ == "__main__":
    a = sys.argv[1:]
    build = "Gladiator"
    if "--build" in a:
        i = a.index("--build"); build = a[i + 1]; del a[i:i + 2]
    if not a:
        sys.exit(__doc__)
    open_jar(build)
    for nm, code in methods(a[0]):
        if len(a) == 1:
            print(len(code), nm)
        elif nm == a[1]:
            for s, n, x in code:
                print(f"{s:5x} {n} {x}")
