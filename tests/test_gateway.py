import os, signal, socket, sys, time
sys.path.insert(0,os.path.dirname(os.path.abspath(__file__)))
from simmod import *; from rfd_run import spawn
HERE=os.path.dirname(os.path.abspath(__file__)); GW=HERE+'/.work/gw_host'; FW=HERE+'/.work/fw.bin'; PORT=[22000]; res=[]
class Ctx:
    def __init__(s,wait=True,fw=None,**k):
        PORT[0]+=2; s.p=PORT[0]; s.m=Module(**k); s.m.start(); s.logf=f'/tmp/gwt{s.p}.log'
        s.g=spawn(GW,s.m,(str(s.p),str(s.p+1)),fw,s.logf)
        if wait: s.until(lambda:'Listening' in s.log(),6)
    def log(s): return open(s.logf).read()
    def until(s,f,t):
        e=time.time()+t
        while time.time()<e:
            if f(): return True
            time.sleep(0.02)
        return False
    def end(s): s.g.terminate(); rc=s.g.wait(10); assert rc==0,(rc,s.log()[-1500:])
class CCU:
    def __init__(s,c,sync=True,port=0):
        s.k=socket.create_connection(('127.0.0.1',c.p+port)); s.k.settimeout(3); s.buf=b''; s.t0=time.time()
        if sync: s.hello()
    def rd(s,f):
        while not f(s.buf):
            d=s.k.recv(4096)
            if not d: raise EOFError
            s.buf+=d
    def hello(s):
        s.rd(lambda b:b.count(b'\n')>=2); s.greet=s.buf; s.dt=time.time()-s.t0; s.buf=b''; s.k.sendall(b'>02,0000\r\n')
    def cmd(s,dst,cnt,p):
        s.k.sendall(frame(dst,cnt,p)); return s.frame()
    def frame(s):
        ps=Parser(); 
        while True:
            for f in ps.feed(s.buf): s.buf=b''; return f
            s.buf=b''; d=s.k.recv(4096)
            if not d: raise EOFError
            s.buf=d
    def startapp(s):
        assert b'Co_CPU_BL' in s.cmd(0,1,b'\0'); s.cmd(0,2,b'\x03'); assert b'Co_CPU_App' in s.frame()
def T(f):
    t=time.time()
    try: f(); r='OK'
    except Exception as e: r='FAIL %r'%(e,)
    res.append(r=='OK'); print(f'{r:6} {time.time()-t:5.1f}s {f.__doc__}',flush=True)
def t1():
    "Handshake, Version, Antwort unter 2 s"
    c=Ctx(); a=CCU(c); assert a.greet==b'H01,01,Revilo-HM-LGW,1.1.1,NEQ0123456\r\nS02,BidCoS-over-LAN-1.0\r\n',a.greet; assert a.dt<1; a.startapp()
    assert a.cmd(0,3,b'\x02')[6:-2]==b'\x02\1\0\1\1\4\1'; c.end()
def t2():
    "Sonderzeichen FC/FD, zerstueckelt, 500 Telegramme"
    c=Ctx(); a=CCU(c); a.startapp(); sent=[]
    for i in range(500):
        d=os.urandom(12)+b'\xfd\xfc\x7c\x7d'; sent.append(d); f=frame(1,i&255,b'\x02'+d)
        a.k.sendall(f[:5]); a.k.sendall(f[5:]); r=a.frame(); assert r[4]==i&255 and r[5]==4
    assert [x[1] for x in c.m.tx]==sent
    got=[]
    for i in range(300): c.m.sock.sendall(b'\x00\x13'*(i%3)+frame(1,i&255,b'\x05'+bytes([i&255,0xfd,0xfc])*5))
    ps=Parser()
    while len(got)<300: got+=list(ps.feed(a.k.recv(4096)))
    assert all(g[6:-2]==(bytes([i&255,0xfd,0xfc])*5) for i,g in enumerate(got)); c.end()
def t3():
    "Neue Verbindung ersetzt haengende alte (WLAN-Abbruch)"
    c=Ctx(); a=CCU(c); ka=CCU(c,port=1); a.startapp(); n=c.m.resets; time.sleep(1)
    b=CCU(c); assert b.dt<1.5,b.dt; assert c.m.resets==n+1; b.startapp(); kb=CCU(c,port=1)
    for i in range(24):
        kb.k.sendall(b'K%02x\r\n'%i); time.sleep(1); assert kb.k.recv(99)==b'>K%02x\r\n'%i
    assert b.cmd(0,9,b'\x02'); c.end()
def t4():
    "Keepalive bleibt aus: Sitzung endet, Modul-Reset, neue Sitzung geht"
    c=Ctx(); a=CCU(c); k=CCU(c,port=1); n=c.m.resets; assert c.until(lambda:'keepalive timeout' in c.log(),23); assert c.until(lambda:c.m.resets==n+1,1); CCU(c).startapp(); c.end()
def t5():
    "Port-Scanner blockiert nicht, OpenCCU kommt danach rein"
    c=Ctx(); a=CCU(c,sync=False); assert c.until(lambda:'handshake timeout' in c.log(),13); CCU(c).startapp()
    a=CCU(c,sync=False); a.k.sendall(b'GET / HTTP/1.1\r\n'*40); time.sleep(.5); CCU(c).startapp(); c.end()
def t6():
    "Funkmodul fehlt beim Start und kommt spaeter"
    c=Ctx(wait=False,dead=True); assert c.until(lambda:'antwortet nicht' in c.log(),9); c.m.dead=False; assert c.until(lambda:'Listening' in c.log(),20); CCU(c).startapp(); c.end()
def t7():
    "Falsche Firmware erkannt, Flashen auf 1.4.1, danach Betrieb"
    c=Ctx(wait=False,fw='dual') if False else Ctx.__new__(Ctx)
    PORT[0]+=2; c.p=PORT[0]; c.m=Module(fw='dual'); c.m.start(); c.logf=f'/tmp/gwt{c.p}.log'; c.g=spawn(GW,c.m,(str(c.p),str(c.p+1)),FW,c.logf)
    assert c.until(lambda:'Falsche Modul-Firmware' in c.log(),6)
    try: socket.create_connection(('127.0.0.1',c.p)); assert 0,'offen'
    except ConnectionRefusedError: pass
    fw=open(FW,'rb').read(); bl=[]; p=0
    while p<len(fw): l=int.from_bytes(fw[p:p+2],'big'); bl.append(fw[p+2:p+l]); p+=2+l
    c.g.send_signal(signal.SIGUSR1); assert c.until(lambda:len(c.m.flashed)==len(bl),10); c.m.fw='hm'
    assert c.m.flashed==bl; assert c.until(lambda:'Listening' in c.log(),6); CCU(c).startapp(); c.end()
def t8():
    "Flashen bricht ab, zweiter Versuch klappt"
    c=Ctx.__new__(Ctx); PORT[0]+=2; c.p=PORT[0]; c.m=Module(fw='dual'); c.m.fail_block=20; c.m.start(); c.logf=f'/tmp/gwt{c.p}.log'; c.g=spawn(GW,c.m,(str(c.p),str(c.p+1)),FW,c.logf)
    assert c.until(lambda:'Falsche' in c.log(),6); c.g.send_signal(signal.SIGUSR1); assert c.until(lambda:'fehlgeschlagen' in c.log(),6)
    c.m.fail_block=None; c.m.flashed=[]; c.g.send_signal(signal.SIGUSR1); assert c.until(lambda:'geprueft' in c.log() or 'fertig' in c.log(),10); c.m.fw='hm'; assert c.until(lambda:'Listening' in c.log(),9); c.end()
def t9():
    "Beschaedigte Firmware-Datei wird abgelehnt"
    open('/tmp/bad.bin','wb').write(open(FW,'rb').read()[:-10]); c=Ctx.__new__(Ctx); PORT[0]+=2; c.p=PORT[0]; c.m=Module(); c.m.start(); c.logf=f'/tmp/gwt{c.p}.log'; c.g=spawn(GW,c.m,(str(c.p),str(c.p+1)),'/tmp/bad.bin',c.logf)
    assert c.until(lambda:'Listening' in c.log(),6); c.g.send_signal(signal.SIGUSR1); assert c.until(lambda:'damaged' in c.log(),2); assert not c.m.flashed; CCU(c).startapp(); c.end()
def t10():
    "20 schnelle Verbindungswechsel"
    c=Ctx()
    for i in range(20): CCU(c).startapp()
    c.end()
if __name__=='__main__':
    for t in (t1,t2,t3,t4,t5,t6,t7,t8,t9,t10): T(t)
    print(sum(res),'von',len(res)); os._exit(0 if all(res) else 1)
