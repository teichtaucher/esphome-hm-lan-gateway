import os, subprocess, sys, time, signal, re
sys.path.insert(0,os.path.dirname(os.path.abspath(__file__))); from simmod import *
B=os.path.join(os.path.dirname(os.path.abspath(__file__)),'.work','OpenCCU-Base'); W='/tmp/rfdt'; os.makedirs(W+'/dev',exist_ok=True); os.makedirs('/var/status',exist_ok=True)
open(W+'/ids','w').write('BidCoS-Address=0x4A1234\nSerialNumber=ABC0000001\n'); open(W+'/keys','w').write('Current User Key = \nCurrent Index = 0\nLast User Key =\nLast Index = 0\n')
open(W+'/rfd.conf','w').write(f'''Listen Port = 32001
Log Destination = Console
Log Level = 0
Persist Keys = 1
Device Description Dir = {B}/firmware/rftypes
Device Files Dir = {W}/dev
Key File = {W}/keys
Address File = {W}/ids
Firmware Dir = {B}/firmware
Improved Coprocessor Initialization = true

[Interface 0]
Type = HMLGW2
Serial Number = NEQ0123456
IP Address = 127.0.0.1
Name = Test
''')
def spawn(gw,m,ports=('2000','2001'),fw=None,log=None):
    def pre(): pass
    a,b=m.child.fileno(),m.rw
    def pre():
        x,y=os.dup(a),os.dup(b); x=os.dup2(x,50); y=os.dup2(y,51); os.dup2(50,3); os.dup2(51,4)
        os.set_inheritable(3,True); os.set_inheritable(4,True)
    return subprocess.Popen([gw,*ports]+([fw] if fw else []),preexec_fn=pre,close_fds=False,stdout=open(log,'w'),stderr=subprocess.STDOUT)
if __name__=='__main__':
    m=Module(); m.start(); g=spawn(os.path.dirname(os.path.abspath(__file__))+'/.work/gw_host',m,log='/tmp/gw.log'); time.sleep(3)
    r=subprocess.Popen([B+'/bin/x86_64-linux-gnu/rfd','-f',W+'/rfd.conf','-c','-l','0'],env={'LD_LIBRARY_PATH':B+'/lib/x86_64-linux-gnu'},stdout=open('/tmp/rfd.log','w'),stderr=subprocess.STDOUT)
    time.sleep(int(sys.argv[1]) if len(sys.argv)>1 else 25)
    print('rfd alive',r.poll(),'resets',m.resets,'addr',m.rfaddr,'unknown',[x.hex() for x in m.unknown])
    r.terminate(); time.sleep(1); r.kill(); g.terminate(); print('gw exit',g.wait(5))
    for t,mo,f in m.log[:60]: print(mo,f.hex())
