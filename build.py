"""Build with Zig 0.13.0 (cc), Python 3.10+. Works offline."""
from pathlib import Path
import argparse,hashlib,os,shutil,stat,subprocess,zipfile,sys

ROOT=Path(__file__).resolve().parent
os.chdir(ROOT)
BUILD=ROOT/'build'
BUILD.mkdir(exist_ok=True)
STEM="QuietFCM-v1.0.1"
MODULE=("module.prop","customize.sh","boot-completed.sh","action.sh","resume.sh","uninstall.sh")
FILES=("release.py","CHANGELOG.md","LICENSE","README.md","CREDITS.md","build.py","src/android.h","src/android.c",
       "src/policy.h","src/policy.c","src/engine.h","src/engine.c","src/watch.c",
       "test/mock_io.h","test/test_policy.c","test/test_engine.c","test/test_loop.c","test/verify.py",
       *("module/"+p for p in MODULE))
def compile_programs():
    zig=os.environ.get("ZIG") or shutil.which("zig")
    if not zig: sys.exit("Set ZIG to the full path to zig or install Zig 0.13.0 on PATH")
    env=os.environ.copy()
    env.setdefault("ZIG_GLOBAL_CACHE_DIR",str(BUILD/"zig-cache"))
    env.setdefault("ZIG_LOCAL_CACHE_DIR",str(BUILD/"zig-local"))
    env["TMP"]=env["TEMP"]=str(BUILD)
    print("Zig",subprocess.check_output([zig,"version"],env=env,text=True).strip(),flush=True)
    common=[zig,"cc","-target","aarch64-linux-musl","-static","-Oz","-s","-Wall","-Wextra","-Werror","-Isrc"]
    for target,src in (
            ("quietfcm",["src/policy.c","src/android.c","src/engine.c","src/watch.c"]),
            ("checks",["src/policy.c","test/test_policy.c"]),
            ("engine-test",["-Itest","src/policy.c","src/engine.c","test/test_engine.c"]),
            ("loop-test",["-Itest","src/policy.c","src/engine.c","test/test_loop.c"])):
        print("Building",target,flush=True)
        subprocess.run(common+src+["-o","build/"+target],check=True,env=env)
def pack_file(dest,entries):
    with zipfile.ZipFile(dest,'w',compression=zipfile.ZIP_DEFLATED,compresslevel=9) as z:
        for name,content,mode in entries:
            zi=zipfile.ZipInfo(name,(2026,12,26,0,0,0))
            zi.create_system=3
            zi.external_attr=(stat.S_IFREG|mode)<<16
            z.writestr(zi,content,compress_type=zipfile.ZIP_DEFLATED,compresslevel=9)
    with zipfile.ZipFile(dest) as check:
        assert not check.testzip()
    print(dest.name, dest.stat().st_size,hashlib.sha256(dest.read_bytes()).hexdigest())
def plain(file):
    return (Path(file).read_text(encoding="utf-8").rstrip()+"\n").encode("utf-8")
def package(out):
    out.mkdir(exist_ok=True,parents=True)
    binary=(BUILD/"quietfcm").read_bytes()
    assert binary[:6]==b'\x7fELF\x02\x01' and binary[18:20]==b'\xb7\0'
    entries=[(p,plain("module/"+p),0o755 if p.endswith('.sh') else 0o644) for p in MODULE]
    entries.extend([("skip_mount",b"",0o644),("quietfcm",binary,0o755)])
    entries.extend([(p,plain(p),0o644) for p in ("LICENSE","README.md","CREDITS.md")])
    pack_file(out/(STEM+"-KSU.zip"),entries)
    pack_file(out/(STEM+"-source.zip"),[(STEM+"/"+p,plain(p),0o644) for p in FILES])
if __name__=='__main__':
    parser=argparse.ArgumentParser()
    parser.add_argument("action",choices=["all","compile","package"],default="all",nargs="?")
    parser.add_argument("--output",type=Path,default=ROOT/"dist")
    args=parser.parse_args()
    if args.action!="package": compile_programs()
    if args.action!="compile": package(args.output)
