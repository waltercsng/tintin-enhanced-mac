"""Install a reversible per-user tt++ override for macOS zsh."""
import argparse, os, shutil, subprocess, sys, tempfile
from pathlib import Path

root = Path(__file__).resolve().parent
home = Path.home()
rc = Path(os.environ.get('ZDOTDIR') or home) / '.zshrc'
dest = home / '.local/share/tintin-enhanced'
marker = dest / '.walter-build'
block = b'\n# TinTin Enhanced Mac v1\nexport PATH="$HOME/.local/share/tintin-enhanced/bin:$PATH"\n'
parser = argparse.ArgumentParser(description=__doc__)
options = parser.add_mutually_exclusive_group()
options.add_argument('--uninstall', action='store_true')
options.add_argument('--prebuilt', action='store_true')
args = parser.parse_args()
if sys.platform != 'darwin' or dest.is_symlink() or rc.is_symlink():
    sys.exit('Requires macOS and ordinary install and zsh paths. Review symlinks manually.')
if dest.exists() and not marker.is_file():
    sys.exit('Refusing to overwrite an unmanaged directory.')
old = rc.read_bytes() if rc.exists() else b''
if b'# TinTin Enhanced Mac v1' in old and block not in old:
    sys.exit('Modified PATH block. Review your .zshrc manually.')
if args.uninstall:
    if block in old:
        rc.write_bytes(old.replace(block,b''))
    if marker.exists():
        for name in ['bin/tt++','app/tt++','app/catalog.py','.walter-build']:
            (dest/name).unlink(missing_ok=True)
        for path in [dest/'bin',dest/'app',dest]:
            try: path.rmdir()
            except OSError: pass
    print('Override removed. Open a new terminal.')
    sys.exit()
if not args.prebuilt:
    subprocess.run(['/bin/bash',root/'build.sh'],check=True)
subprocess.run([sys.executable,root/'tests/smoke.py'],check=True)
dest.mkdir(parents=True,exist_ok=True)
marker.touch()
for folder in ['app','bin']:
    (dest/folder).mkdir(exist_ok=True)
with tempfile.TemporaryDirectory(dir=dest) as tmp:
    for name in ['catalog.py','tt++']:
        os.replace(shutil.copy2(root/'bin'/name,tmp),dest/'app'/name)
    wrapper = Path(tmp)/'launcher'
    wrapper.write_text("""#!/bin/sh
export TT_CATALOG_OFFLINE="${TT_CATALOG_OFFLINE:-1}" TT_MATCH_THREADS="${TT_MATCH_THREADS:-2}" TT_RESIZE_GUARD="${TT_RESIZE_GUARD:-1}"
exec "$(dirname "$0")/../app/tt++" "$@"
""")
    wrapper.chmod(0o755)
    wrapper.replace(dest/'bin/tt++')
if block not in old:
    if rc.exists():
        with tempfile.NamedTemporaryFile(dir=rc.parent,prefix='.zshrc.before-tintin-',delete=False) as backup:
            backup.write(old)
            print('Backup',backup.name)
    with rc.open('ab') as f: f.write(block)
print('Open a new zsh window and run type -a tt++')
