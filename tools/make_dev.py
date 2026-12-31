# Builds build/dev/Starlight Dev.zip (the development copy: dist ini, Starlight.dev). Derived from make_release.py: the file for the Nexus page (0.46.6, owner: "the Nexus zip we would release right now").
# Like the tester zip (tools/make_tester.py) but for everyone: the dist ini with its normal hotkeys (F8 master switch, Alt+F11 benchmark,
# Numpad 0-9 = the menu's settings, Numpad . probe), Ultra, soak monitor on without pictures, profiler on (the benchmark's GPU times need it), overlay off.
# No Streamline/DLSS files (the page tells players where to get them), no Starlight.dev.
# Run after a build: py -3 tools/make_release.py
# py -3 tools/make_dev.py showcase: build/showcase/Starlight Showcase.zip instead (0.109.0): the same plugin with the comparison keys for
# recording (the empty file Starlight.showcase) and without the developer keys.
import os, re, shutil, sys, zipfile
SHOW = "showcase" in sys.argv[1:]
R = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))  # the project folder (tools/..)
ver = open(os.path.join(R, 'VERSION')).read().strip()
name = "Starlight Showcase" if SHOW else "Starlight Dev"  # 0.46.7: MO2 cuts a file name at "(", so no parentheses
base = os.path.join(R, 'build', 'showcase' if SHOW else 'dev')
out = os.path.join(base, name)
if os.path.isdir(out):
    shutil.rmtree(out)
plug = os.path.join(out, 'SFSE', 'Plugins')
os.makedirs(plug)
shutil.copy2(os.path.join(R, r'build\windows\x64\release\Starlight.dll'), plug)

ini = open(os.path.join(R, r'dist\Starlight.ini'), 'rb').read().decode('utf-8-sig')
nl = '\r\n' if '\r\n' in ini else '\n'
ini = ini.replace('\r\n', '\n')
def setv(key, val):
    global ini
    pat = re.compile(rf'^{key}=.*$', re.M)
    assert len(pat.findall(ini)) == 1, key
    ini = pat.sub(f'{key}={val}', ini)
# 0.46.7 (owner): F8, Alt+F11, Numpad 0-9 (the menu's settings) and Numpad . (the probe); Ctrl / Alt combinations need Starlight.dev
setv('bProfiler', 1)
setv('bSoakMonitor', 1)
open(os.path.join(plug, 'Starlight.ini'), 'wb').write(ini.replace('\n', nl).encode())

shutil.copy2(os.path.join(R, r'dist\Starlight.esm'), out)
os.makedirs(os.path.join(out, 'Scripts'))
shutil.copy2(os.path.join(R, r'dist\Scripts\SFRT_OptionsQuest.pex'), os.path.join(out, 'Scripts'))
shutil.copytree(os.path.join(R, r'dist\SFSE\Plugins\OSF'), os.path.join(plug, 'OSF'))
shutil.copytree(os.path.join(R, r'dist\textures'), os.path.join(out, 'textures'))
open(os.path.join(plug, 'Starlight.showcase' if SHOW else 'Starlight.dev'), 'wb').close()
shutil.copy2(os.path.join(R, 'LICENSE'), os.path.join(out, 'LICENSE.txt'))
lic = os.path.join(out, 'Third-party licenses')
os.makedirs(lic)
shutil.copy2(os.path.join(R, r'external\commonlibsf\COPYING'), os.path.join(lic, 'CommonLibSF - COPYING.txt'))
shutil.copy2(os.path.join(R, r'external\commonlibsf\EXCEPTIONS'), os.path.join(lic, 'CommonLibSF - EXCEPTIONS.txt'))
shutil.copy2(os.path.join(R, r'external\commonlibsf\lib\commonlib-shared\EXCEPTIONS'), os.path.join(lic, 'commonlib-shared - EXCEPTIONS.txt'))
shutil.copy2(os.path.join(R, r'external\streamline\license.txt'), os.path.join(lic, 'NVIDIA Streamline headers - license.txt'))
shutil.copy2(os.path.join(R, r'external\spdlog\LICENSE'), os.path.join(lic, 'spdlog - LICENSE.txt'))

readme = f"""Starlight {ver} DEV build (owner's development copy)
==========================================================
Same plugin as the release, with every developer key: the empty file SFSE\\Plugins\\Starlight.dev switches on the Ctrl / Alt key combinations, the overlay (F7) and benchmark pictures. The ini is the full development ini (key map at its top), profiler and soak monitor on.
Install it as its own mod and enable only one of Dev / Release at a time (both hold Starlight.dll and Starlight.esm).
"""
if SHOW:
    readme = f"""Starlight {ver} SHOWCASE build (for recording videos)
=====================================================
The same plugin as Starlight, plus ray tracing off and on side by side in one live picture while you play. NumLock must be on. The only keys:

  F8        all ray tracing off / on

  Numpad 1  left / right: ray tracing off left, on right
  Numpad 2  sweep across
  Numpad 0  back to normal play

  Numpad /  swap the sides           Numpad +  faster
  Numpad *  hold the movement still  Numpad -  slower

No labels and no line are drawn: add them to the video. It costs frame rate, because the game's own lamps and sun shadows run too.
Install it as its own mod and enable only one Starlight mod at a time (Dev, Tester, Showcase or the release: all hold Starlight.dll).
"""
open(os.path.join(out, 'README.txt'), 'wb').write(readme.replace('\n', '\r\n').encode())

z = os.path.join(base, name + '.zip')
if os.path.exists(z):
    os.remove(z)
with zipfile.ZipFile(z, 'w', zipfile.ZIP_DEFLATED) as zf:
    for root, _, files in os.walk(out):
        for f in files:
            p = os.path.join(root, f)
            zf.write(p, os.path.relpath(p, out))
print(z, os.path.getsize(z))
