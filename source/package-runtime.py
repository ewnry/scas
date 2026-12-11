from pathlib import Path
import sys, shutil, zipfile, hashlib, json
source=Path(__file__).resolve().parent
root=source.parent
build=Path(sys.argv[1]);archive=build/'login-runtime.zip'
node=Path(shutil.which('node') or '')
browsers=build/'embedded-browser'
chrome=next(browsers.glob('chromium-*/chrome-win64/chrome.exe'),None)
if not node.is_file() or chrome is None:raise SystemExit('Install build prerequisites: Node.js and PLAYWRIGHT_BROWSERS_PATH=build/embedded-browser playwright install chromium')
files=[(node,'node.exe'),(root/'login-helper.cjs','login-helper.cjs'),(root/'freehand-login.cjs','freehand-login.cjs')]
for f in (root/'login-runtime').rglob('*'):
 if f.is_file():files.append((f,f.relative_to(root).as_posix()))
for f in chrome.parent.rglob('*'):
 if f.is_file():files.append((f,'browser/chrome-win64/'+f.relative_to(chrome.parent).as_posix()))
fingerprint=hashlib.sha256()
for f,name in files:
 fingerprint.update(name.encode());fingerprint.update(str(f.stat().st_size).encode());fingerprint.update(str(f.stat().st_mtime_ns).encode())
key=fingerprint.hexdigest();stamp=build/'runtime-fingerprint.txt'
if archive.exists() and stamp.exists() and stamp.read_text()==key:print('Embedded runtime unchanged');raise SystemExit(0)
with zipfile.ZipFile(archive,'w',zipfile.ZIP_DEFLATED,compresslevel=6) as z:
 for f,name in files:z.write(f,name)
 z.writestr('build-id.txt',key)
stamp.write_text(key)
print('Embedded runtime bytes:',archive.stat().st_size)
