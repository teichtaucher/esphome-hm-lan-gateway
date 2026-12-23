import sys
t=''.join(open(sys.argv[1]).read().split()); b=bytes.fromhex(t); p=n=0
while p<len(b): l=int.from_bytes(b[p:p+2],'big'); assert l>=3 and p+2+l<=len(b); p+=2+l; n+=1
open(sys.argv[2],'wb').write(b); print(n,'blocks',len(b),'bytes')
