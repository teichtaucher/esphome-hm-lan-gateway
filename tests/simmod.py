"""Simulated HM-MOD-RPI-PCB on a socket, enough for rfd."""
import os, select, socket, threading, time
def crc16(b):
    c=0xd77f
    for x in b:
        c^=x<<8
        for _ in range(8): c=((c<<1)^0x8005)&0xffff if c&0x8000 else (c<<1)&0xffff
    return c
def frame(dst,cnt,payload):
    b=bytes([0xfd])+(len(payload)+2).to_bytes(2,'big')+bytes([dst,cnt])+payload
    b+=crc16(b).to_bytes(2,'big'); o=bytearray([0xfd])
    for x in b[1:]: o+=bytes([0xfc,x&0x7f]) if x in(0xfc,0xfd) else bytes([x])
    return bytes(o)
class Parser:
    def __init__(s): s.b=None; s.e=False
    def feed(s,data):
        for x in data:
            if x==0xfd: s.b=bytearray([x]); s.e=False; continue
            if s.b is None: continue
            if x==0xfc and not s.e: s.e=True; continue
            s.b.append(x|0x80 if s.e else x); s.e=False
            if len(s.b)>=3 and len(s.b)>=int.from_bytes(s.b[1:3],'big')+5:
                f=bytes(s.b); s.b=None
                assert crc16(f[:-2])==int.from_bytes(f[-2:],'big'),'crc '+f.hex()
                yield f
class Module(threading.Thread):
    def __init__(s,fw='hm',dead=False,boot=0.15):
        super().__init__(daemon=True); s.sock,s.child=socket.socketpair(); s.rr,s.rw=os.pipe()
        s.fw=fw; s.dead=dead; s.boot=boot; s.mode='reset'; s.t=0; s.log=[]; s.peers=[]; s.resets=0; s.flashed=[]; s.fail_block=None; s.tx=[]; s.silent=False; s.rfaddr=None; s.unknown=[]
    def send(s,dst,cnt,p):
        if not s.dead and not s.silent: s.sock.sendall(frame(dst,cnt,p))
    def banner(s):
        t={'bl':b'Co_CPU_BL','app':b'Co_CPU_App' if s.fw=='hm' else b'DualCoPro_App'}[s.mode]
        s.send(0 if t!=b'DualCoPro_App' else 0xfe,0,b'\0'+t)
    def run(s):
        p=Parser(); s.pending=None
        while True:
            r,_,_=select.select([s.sock,s.rr],[],[],0.01)
            if s.rr in r:
                for c in os.read(s.rr,16):
                    if c==0x31: s.mode='reset'; s.pending=None
                    elif s.mode=='reset': s.resets+=1; s.pending=(time.time()+s.boot,'bl')
            if s.pending and time.time()>=s.pending[0]: s.mode=s.pending[1]; s.pending=None; s.peers=[]; s.rfaddr=None; s.banner()
            if s.sock in r:
                d=s.sock.recv(4096)
                if not d: return
                for f in p.feed(d):
                    s.log.append((time.time(),s.mode,f))
                    if s.mode!='reset' and not (s.pending and s.pending[1]=='bl'): s.handle(f)
    def handle(s,f):
        dst,cnt,cmd,data=f[3],f[4],f[5],f[6:-2]
        tag=b'Co_CPU_BL' if s.mode=='bl' else (b'Co_CPU_App' if s.fw=='hm' else b'DualCoPro_App')
        ok=lambda d=b'': s.send(dst,cnt,b'\x04'+(b'\x02'+d if d else b'\x01'))
        if dst==0:
            if cmd==0: 
                if s.mode=='app' and s.fw!='hm': return s.send(0xfe,cnt,b'\x05\x01'+tag)
                return ok(tag)
            if cmd==3: ok(); s.pending=(time.time()+0.2,'app' if s.mode=='bl' else 'bl'); return
            if cmd==5 and s.mode=='bl':
                if s.fail_block==len(s.flashed): return s.send(0,cnt,b'\x04\x00')
                s.flashed.append(data); time.sleep(0.005); return ok()
            if s.mode!='app' or s.fw!='hm': return
            if cmd==2: return ok(bytes([1,0,1,1,4,1]))
            if cmd==0x0b: return ok(b'NEQ0123456')
            if cmd==0x08: return ok(b'\x05')
            if cmd not in (3,5,6,7,8,9,0xa,0xb,0xe): s.unknown.append(f)
            return ok()
        if dst==1 and s.mode=='app' and s.fw=='hm':
            if cmd==0x00: s.rfaddr=data; return ok()
            if cmd==0x06: s.peers.append(data); return s.send(1,cnt,b'\x04\x07'+b'\0\1'+b'\xff'*8)
            if cmd==0x02: s.tx.append((time.time(),data)); return ok()
            return ok()
