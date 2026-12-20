"""Run the synthetic demo with an isolated HOME and no game connection."""
import fcntl, os, pty, re, select, shutil, struct, sys, tempfile, termios, time
from pathlib import Path
root = Path(__file__).resolve().parents[1]
exe = Path(sys.argv[1]).absolute() if len(sys.argv)>1 else root/'bin/tt++'
def read(seconds):
    stop=time.monotonic()+seconds
    data=bytearray()
    while time.monotonic()<stop and select.select([fd],[],[],max(0,stop-time.monotonic()))[0]:
        try: buf=os.read(fd,65536)
        except OSError: break
        if not buf: break
        data.extend(buf)
    out=re.sub(r'\x1b\[[0-?]*[ -/]*[@-~]','',data.decode(errors='replace'))
    errors=re.findall(r'#(?:ERROR|SYNTAX|WARNING|UNKNOWN|SYSTEM ERROR|NO SESSION)[^\r\n]{0,130}',out)
    if errors:raise RuntimeError(errors[:5])
    return out
def check(command,expected,seconds=.35):
    if command: os.write(fd,command.encode()+b'\r')
    out=read(seconds)
    if expected not in out:raise RuntimeError((expected,out[-450:]))
with tempfile.TemporaryDirectory() as tmp:
    shutil.copytree(root/'examples',Path(tmp)/'example')
    pid,fd=pty.fork()
    if not pid:
        os.chdir(Path(tmp)/'example')
        fcntl.ioctl(0,termios.TIOCSWINSZ,struct.pack('HHHH',48,168,0,0))
        os.environ.update(HOME=tmp,TT_CATALOG_OFFLINE='1',TT_MATCH_THREADS='2')
        os.execv(str(exe),['tt++','-G','-e','#read demo.tin'])
    try:
        check('','OFFLINE DEMO READY',2)
        check('#panel info chat','count=21')
        check('#panel on;#panel info chat','editing=1')
        check('#panel off;#panel info chat','editing=0')
        check('mapzoom 150','Harbour District')
        check('mapzoom 100','E:✕')
        check('swstatus','mode off')
        check('copymode on;copymode off;#panel info chat','wheel=1')
        assert (Path(tmp)/'example/mapper.sqlite3').exists()
    finally:
        try:os.write(fd,b'#end\r')
        except OSError:pass
        for _ in range(100):
            done,status=os.waitpid(pid,os.WNOHANG)
            if done:break
            time.sleep(.02)
        else:
            os.kill(pid,9);os.waitpid(pid,0);raise TimeoutError('test child')
        os.close(fd)
    assert status==0,status
print('PASS offline UI, chat, editing, map, doors, zone, mouse controls and clean exit')
