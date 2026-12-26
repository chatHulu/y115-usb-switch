"""Independent decoder for the two Intel HEX files. Reject overlaps, boot-area data or descriptor drift."""
from pathlib import Path
from hashlib import sha256
import json, re, sys

def check(x, err):
    if not x:
        raise ValueError(err)
def decode(path):
    data={}
    end=False
    for row in Path(path).read_text().splitlines():
        check(row.startswith(':') and not end, 'invalid HEX record')
        r=bytes.fromhex(row[1:])
        check(len(r)==5+r[0] and sum(r)%256==0, 'HEX checksum/length')
        a=int.from_bytes(r[1:3],'big')
        if r[3]==1:
            check(a==r[0]==0,'end record')
            end=True
        else:
            check(r[3]==0 and a+r[0]<=0x3800,'outside CH552 code area')
            for i,v in enumerate(r[4:-1],a):
                check(i not in data,'HEX address overlap')
                data[i]=v
    check(end and 0 in data,'missing reset or end record')
    return bytes(data.get(i,255) for i in range(max(data)+1))

unit=int(sys.argv[1]) if len(sys.argv)>1 else 2
check(1 <= unit <= 99,'unit range')
serial=f'Y115-R1-{unit:02d}'
base=f'release/y115-r1-ctl500-0.4.0-{unit:02d}'
b=Path(base+'.bin').read_bytes()
for file in ['build/y115.ihx','build/repeat/y115.ihx',base+'.hex']:
    check(decode(file)==b,file+' differs')
check(len(b)<=0x3800 and b.count(b'usbsw-fw 0.4.0-y115\x00')==1,'image size or label')
check(b.count(bytes([22,3])+serial.encode('utf-16le'))==1 and 'USB-SW-RELAY'.encode('utf-16le') in b,'USB identity')
m=Path('build/y115.map').read_text()
for offset,name in [(0,'s_GSINIT0'),(11,'_timer0_isr'),(67,'_usb_isr')]:
    dest=int.from_bytes(b[offset+1:offset+3],'big')
    check(b[offset]==2 and 0<dest<len(b),'vector out of range')
    check(re.search(r'C:\s+0*%X\s+%s\b'%(dest,name),m,re.I),'vector '+name)
dev=bytes.fromhex('12 01 00 02 ef 02 01 40 86 1a 22 57 00 02 01 02 03 01')
check(b.count(dev)==1,'device descriptor')
start=b.index(bytes.fromhex('09 02 64 00 03 01 00 80 fa'))
cfg=b[start:start+100]; pos=0
interfaces=[]; endpoints=[]; hids=[]; associations=[]
while pos<len(cfg):
    n,t=cfg[pos:pos+2]; row=cfg[pos:pos+n]
    check(n>=2 and len(row)==n,'bad descriptor')
    if t==4: interfaces.append((row[2],row[5],row[4]))
    if t==5: endpoints.append((row[2],row[3],int.from_bytes(row[4:6],'little')))
    if t==11: associations.append((row[2],row[3]))
    if t==33: hids.append(row)
    pos+=n
check(pos==100 and associations==[(0,2)] and interfaces==[(0,2,1),(1,10,2),(2,3,1)],'CDC + HID interfaces')
check(endpoints==[(129,3,16),(2,2,64),(130,2,64),(131,3,16)],'endpoint layout')
hid=bytes.fromhex('06 31 ff 09 74 a1 01 15 00 26 ff 00 75 08 95 0f 85 01 09 01 81 02 85 02 09 02 b1 02 c0')
check(b.count(hid)==1 and len(hids)==1 and hids[0][6]==34 and int.from_bytes(hids[0][7:9],'little')==len(hid),'HID descriptor')
mem=Path('build/y115.mem').read_text()
x0,x1=re.search(r'EXTERNAL RAM\s+(0x\w+)\s+(0x\w+)',mem).groups()
check(int(x0,16)==320 and int(x1,16)<1024,'USB buffers vs XRAM')
print('PASS independent HEX checksums, two SDCC outputs, BIN, vectors, 14 KiB limit, DMA/XRAM, CDC/HID')
print(json.dumps(dict(serial=serial,bytes=len(b),sha256=sha256(b).hexdigest(),last_code_address=hex(len(b)-1),
      max_mA=cfg[8]*2,usb_interfaces=interfaces,xram=[x0,x1],hardware_tested=False)))
