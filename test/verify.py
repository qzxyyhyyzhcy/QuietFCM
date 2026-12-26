"""Offline artifact audit. No phone access or downloads."""
from pathlib import Path
from zipfile import ZipFile
import sys,stat,struct,hashlib
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT))
from build import STEM,FILES,MODULE,plain
out=Path(sys.argv[1]).resolve() if len(sys.argv)>1 else ROOT/'dist'
def require(cond,msg):
    if not cond: raise RuntimeError(msg)
def audit(zip_path,expected):
    with ZipFile(zip_path) as z:
        require(z.testzip() is None,"CRC failed")
        require(sorted(z.namelist())==sorted(expected),"unexpected file or duplicate")
        for f in z.infolist():
            mode=f.external_attr>>16
            require(stat.S_ISREG(mode),f.filename+" not regular")
            require(not (mode&0o022),f.filename+" writable by others")
            require(not f.filename.startswith('/') and '..' not in Path(f.filename).parts,"unsafe path")
            require(f.file_size<2_000_000,"oversize file")
            b=z.read(f)
            if f.filename=='quietfcm':
                require(mode&0o111==0o111,"missing executable bit")
                require(b==(ROOT/'build/quietfcm').read_bytes(),"binary mismatch")
                require(b[:6]==b'\x7fELF\x02\x01' and b[18:20]==b'\xb7\0',"not AArch64")
                offset=struct.unpack_from('<Q',b,32)[0]
                size,num=struct.unpack_from('<HH',b,54)
                entries=[struct.unpack_from('<II',b,offset+i*size) for i in range(num)]
                require(not any(t in (2,3) for t,_ in entries),"interpreter/dynamic metadata")
                require(not any(t==1 and flags&3==3 for t,flags in entries),"writable executable segment")
                require(not any(t==0x6474e551 and flags&1 for t,flags in entries),"executable stack")
                # ELF .comment can contain the compiler's own GitHub URL. Inspect
                # all loadable data/code, excluding non-runtime metadata.
                image=b''
                for i,(kind,_) in enumerate(entries):
                    if kind!=1: continue
                    pos=struct.unpack_from('<Q',b,offset+i*size+8)[0]
                    count=struct.unpack_from('<Q',b,offset+i*size+32)[0]
                    require(pos+count<=len(b),'load segment bounds')
                    image+=b[pos:pos+count]
                require(b'com.google.android.intent.action.GCM_RECONNECT' in image,'missing broadcast string')
                require(all(s not in image for s in (b'/system/bin/su',b'/system/bin/sh',b'/dev/rtc',b'WAKE_LOCK',
                    b'GCM_HEARTBEAT', b'--es', b'iptables',b'setprop',b'/sys/power/wake_lock',b'http://',b'https://')), "unexpected side effect")
            elif f.filename=='skip_mount': require(not b,"skip_mount must be empty")
            else:
                require(b'\r' not in b and b.endswith(b'\n'),"line endings")
                b.decode('utf-8')
                p=f.filename.removeprefix(STEM+'/')
                if f.filename in MODULE: p='module/'+p
                require(b==plain(p),"source mismatch "+p)
                if p.endswith('.sh'):
                    require(b.startswith(b'#!/system/bin/sh\n'),"shebang")
                    if f.filename in MODULE: require(mode&0o111==0o111,"non-executable script")
        print(zip_path.name,hashlib.sha256(zip_path.read_bytes()).hexdigest())
audit(out/(STEM+'-KSU.zip'),[*MODULE,'skip_mount','quietfcm','LICENSE','CREDITS.md','README.md'])
audit(out/(STEM+'-source.zip'),[STEM+'/'+p for p in FILES])
source='\n'.join((ROOT/'src'/p).read_text(encoding='utf8') for p in ['watch.c','android.c','engine.c','policy.c'])
for bad in ('CLOCK_BOOTTIME_ALARM','CLOCK_REALTIME_ALARM','timer_create(','/dev/alarm','SOCK_STREAM','SOCK_DGRAM','IPPROTO_TCP','popen(','system(','killall','force-stop'):
    require(bad not in source,"unexpected primitive "+bad)
require('timerfd_create(CLOCK_BOOTTIME,' in source,"unexpected clock")
require('AF_NETLINK' in source and 'NETLINK_ROUTE' in source,"missing network events")
require('com.google.android.intent.action.GCM_RECONNECT' in source,"missing reconnect")
require('id=quiet_fcm\n' in plain("module/module.prop").decode(),"id mismatch")
print("OK: exact file sets, CRC, local sources, LF, permissions, static arm64, clock and I/O audit")
