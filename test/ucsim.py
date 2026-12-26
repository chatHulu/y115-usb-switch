"""Run the release IHX instructions in s51. Inject time and DMA instead of emulating WCH USB."""
import re,subprocess
from pathlib import Path
lst=Path('build/y115.rst').read_text()
loop=int(re.search(r'now=ticks; EA=1;[\s\S]*?\n\s*([0-9a-fA-F]{6})\s+C2 AF',lst)[1],16)
def addr(name):
    return int(re.search(r'(?m)^\s*([0-9a-fA-F]{6})\s+\d+\s+_'+name+r':',lst)[1],16)

def after_rom(cmd):
    return int(re.search(r'(?m)^\s*([0-9a-fA-F]{6}) 75 86 '+cmd,lst)[1],16)+3
cmd=[f'break {loop:#x}',f'break {after_rom("8E"):#x}',f'break {after_rom("9A"):#x}']
def boot(values):
    # Pause at each Data Flash command and supply the peripheral's return registers.
    cmd.extend(['set memory sfr 0x90 0','set memory sfr 0xda 0'])
    for byte in values:
        cmd.extend(['step 60000','set memory sfr 0x86 0x40',f'set memory sfr 0x8e {byte}'])
    cmd.extend(['step 60000','set memory sfr 0x88 0','set memory sfr 0xd8 0'])
boot([255]*32)
results=[]
def mem(a,values):
    cmd.append('set memory xram '+hex(a)+' '+' '.join(str(i) for i in values))
def dump(a,n,expected):
    row=f'dump xram {a:#x} {a+n-1:#x} {n}'
    results.append((len(cmd),row,expected))
    cmd.append(row)
def step(ms,writes=0):
    mem(addr('ticks'),ms.to_bytes(2,'little'))
    # For each write and subsequent readback report a valid address, no error.
    for _ in range(2*writes):
        cmd.extend(['step 50000','set memory sfr 0x86 0x40'])
    cmd.append('step 50000')
def send(ms,word,expected,admit=0,writes=0):
    raw=(word+'\n').encode('ascii')
    # The generic 8051 has no CH552 USB DMA. Set the same state as a valid OUT interrupt.
    cmd.append('set memory sfr 0xd4 0x1a')
    mem(addr('tx_wait'),[0])
    mem(0x80,raw)
    mem(addr('rx_idle'),[admit])
    mem(addr('rx_len'),[len(raw)])
    step(ms,writes)
    reply=(expected+'\r\n').encode('ascii')
    for i in range(0,len(reply),64):
        if i:
            cmd.append('set memory sfr 0xd4 0x12')
            mem(addr('tx_wait'),[0])
            step(ms)
        chunk=reply[i:i+64]
        dump(0xc0,len(chunk),chunk)

def snapshot(mode,target,phase,en,sel,seq,reason,aux=128):
    data=bytes([1,89,49,2,mode,target,phase,en,sel,0,1,seq,aux,reason,250])
    check=0
    for x in data[1:]:
        check^=x
    dump(addr('snapshot'),16,data+bytes([check]))
mem(addr('configured'),[1])
step(1050); step(1150)
snapshot(0,0,0,0,0,3,0)
send(1151,'VER','OK usbsw-fw 0.4.0-y115')
send(1152,'PING','OK PONG')
send(1153,'CAPS','OK CAPS proto=2 cdc=rw hid=ro off_required=1 lease_ms=0 ma=500 sense=0 restore=1 aux=2 stages=16')
send(1154,'SELFTEST 5F9C401A','OK SELFTEST 5F9C401A')
send(1155,'STATUS','OK STATUS mode=OFF ctl=MCU target=OFF busy=0 en=0 sel=0 aux1=0 aux2=0 pulse_left=0 host_wd=0 conflict=0 usb_cfg=1 phase=0 seq=3 reason=0 saved=OFF')
send(1200,'DATA','OK DATA target=DATA',1)
snapshot(0,2,3,0,1,4,0)
step(1299);snapshot(0,2,3,0,1,4,0)
step(1300);snapshot(2,2,4,1,1,5,0)
step(1400,4);snapshot(2,2,5,1,1,6,0)
send(1401,'CHG','ERR OFF_REQUIRED')
send(1450,'OFF','OK OFF target=OFF',writes=5)
snapshot(0,0,1,0,1,7,1)
send(1500,'CHG','ERR BUSY')
send(2449,'OFF','OK OFF target=OFF')
snapshot(0,0,1,0,1,7,1)
step(2450);snapshot(0,0,2,0,0,8,1)
step(2550);snapshot(0,0,0,0,0,9,1)
send(2551,'CHG','ERR STALE')
send(2552,'CHG','OK CHG target=CHG',1)
step(2652);step(2752,5)
snapshot(1,1,5,1,0,12,1)
send(2753,'DATA','ERR OFF_REQUIRED')
step(7651);snapshot(1,1,5,1,0,12,1)
step(7652);snapshot(1,1,5,1,0,12,1)
step(65000);step(12000);snapshot(1,1,5,1,0,12,1)
send(12001,'OFF','OK OFF target=OFF',writes=5)
step(13001);step(13101)
snapshot(0,0,0,0,0,15,1)
help_line=re.search(r'#define AUX_HELP "(.*)"',Path('aux.h').read_text())[1]
send(13101,'Half',help_line)
send(13102,'AUX1 SEQ 100 200 300','OK AUX1 on=1 job=1 step=1 total=3 left_ms=100')
snapshot(0,0,0,0,0,15,1,133)
send(13103,'AUX2 PULSE 60000','OK AUX2 on=1 job=1 step=1 total=1 left_ms=60000')
snapshot(0,0,0,0,0,15,1,143)
step(13202);snapshot(0,0,0,0,0,15,1,142)
step(13402);snapshot(0,0,0,0,0,15,1,143)
step(13702);snapshot(0,0,0,0,0,15,1,138)
step(65000);step(7567);snapshot(0,0,0,0,0,15,1)
send(7568,'AUX ALL OFF','OK AUX ALL OFF')
# Long input crosses USB OUT packets. Verify actual SDCC parser and xdata.
long_command=('AUX2 SEQ '+' '.join(['60000']*16)+'\n').encode()
for offset in (0,64):
    chunk=long_command[offset:offset+64]
    cmd.append('set memory sfr 0xd4 0x1a')
    mem(addr('tx_wait'),[0]);mem(0x80,chunk);mem(addr('rx_len'),[len(chunk)])
    step(7600+offset)
reply=b'OK AUX2 on=1 job=2 step=1 total=16 left_ms=60000\r\n'
dump(0xc0,len(reply),reply)
snapshot(0,0,0,0,0,15,1,138)
send(7670,'AUX2 OFF','OK AUX2 on=0 job=3 step=0 total=0 left_ms=0')
snapshot(0,0,0,0,0,15,1)
for mode,code in [(1,0x69),(2,0x96)]:
    cmd.append('reset')
    boot([0xa5,code,code^255,code^0x53]+[255]*31)
    mem(addr('configured'),[1])
    step(1050);step(1150);snapshot(0,mode,3,0,mode==2,4,0)
    step(1250);step(1350);snapshot(mode,mode,5,1,mode==2,6,0)
    step(17000);snapshot(mode,mode,5,1,mode==2,6,0)
cmd.append('quit')
Path('build/sim.cmd').write_text('\n'.join(cmd)+'\n')
r=subprocess.run(['s51','-b','-q','-t','51','-c','-','build/y115.ihx'],
                 input='exec "build/sim.cmd"\nquit\n',capture_output=True,text=True,check=True,timeout=10)
output=r.stdout
stops=output.count('Breakpoint\n')
if stops!=sum(c.startswith('step ') for c in cmd):
    raise SystemExit('Unexpected instruction flow, inspect simulator')
for number,row,expected in results:
    output=output.split(row+'\n',1)[1]
    lines=output.splitlines()
    got=b''
    for ln in lines:
        if not ln.startswith('0x'):break
        parts=ln.split()[1:1+len(expected)-len(got)]
        for x in parts:
            if not re.fullmatch('[0-9a-fA-F]{2}',x):break
            got+=bytes.fromhex(x)
        if len(got)==len(expected):break
    if got!=expected:
        raise SystemExit(f's51 line {number+1}, expected {expected!r} got {got!r}, raw {lines[:2]}')
print('PASS s51 release IHX:',len(results),'DMA and HID buffer checks,',stops,
      'stops. Synthetic USB, Data Flash register responses, time and pins.')
