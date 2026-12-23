"""Real rfd (OpenCCU-Base) against the gateway: start, network loss, gateway restart."""
import os, sys, time, signal, subprocess
sys.path.insert(0,os.path.dirname(os.path.abspath(__file__)))
import rfd_run; from rfd_run import *
G=os.path.dirname(os.path.abspath(__file__))+'/.work/gw_host'
def up(m,since,t):
    e=time.time()+t; s=time.time()
    while time.time()<e:
        if m.rfaddr==b'J\x124' and any(f[3]==1 and f[5]==3 and x>since for x,_,f in m.log): return time.time()-s
        time.sleep(.05)
    raise SystemExit('FAIL')
os.environ['ADDR_FILE']='/tmp/addr'; open('/tmp/addr','w').close()
m=Module(); m.start(); g=spawn(G,m,log='/tmp/gw.log'); time.sleep(2)
t=time.time(); r=subprocess.Popen([B+'/bin/x86_64-linux-gnu/rfd','-f',W+'/rfd.conf','-c','-l','1'],env={'LD_LIBRARY_PATH':B+'/lib/x86_64-linux-gnu'},stdout=open('/tmp/rfd.log','w'),stderr=subprocess.STDOUT)
print('Start: verbunden nach %.1f s'%up(m,t,10)); time.sleep(40); print('40 s Betrieb, Resets',m.resets)
g.send_signal(signal.SIGUSR2); time.sleep(30); t=time.time(); g.send_signal(signal.SIGUSR2)
print('30 s Netz weg: wieder da nach %.1f s'%up(m,t,60)); time.sleep(5)
g.terminate(); g.wait(); time.sleep(5); t=time.time(); g=spawn(G,m,log='/tmp/gw2.log')
print('Gateway-Neustart: wieder da nach %.1f s'%up(m,t,60)); time.sleep(5)
print('rfd laeuft',r.poll() is None,'| unbekannte Befehle',len(m.unknown)); r.kill(); g.terminate(); print('Gateway beendet mit',g.wait())
