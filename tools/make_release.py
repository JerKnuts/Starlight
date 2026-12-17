# Builds build/release/Starlight Ray Tracing.zip (version inside README.txt and the DLL): the file for the Nexus page (0.46.6, owner: "the Nexus zip we would release right now").
# Like the tester zip (tools/make_tester.py) but for everyone: the dist ini with its normal hotkeys (F8 master switch, Alt+F11 benchmark,
# Numpad 0-9 = the menu's settings, Numpad . probe), Ultra, soak monitor on without pictures, profiler on (the benchmark's GPU times need it), overlay off.
# No Streamline/DLSS files (the page tells players where to get them), no Starlight.dev.
# Run after a build: py -3 tools/make_release.py
import os, re, shutil, zipfile
R = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))  # the project folder (tools/..)
ver = open(os.path.join(R, 'VERSION')).read().strip()
name = "Starlight Ray Tracing"  # same file name for every release; MO2 cuts a file name at " - " or "(", so none
base = os.path.join(R, 'build', 'release')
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
setv('iReflectionQuality', 4)
setv('iShadowQuality', 4)
setv('bStartAllOff', 0)
setv('bSoakMonitor', 1)
setv('iSoakPictureGapSeconds', -1)  # no event pictures
setv('bProfiler', 1)
setv('bVerboseLog', 0)
KEYMAP = '''; ---- Keys (release build). NumLock must be ON for the numpad keys. Each key shows what it did as a top-left message.
;   F8          all RT effects off / back on (iMasterToggleKey, 119 = F8)
;   Alt+F11     run the settings benchmark, again to cancel (iBenchmarkKey, 122 = F11; Alt must be held)
;   Numpad 0    Reflections on / off
;   Numpad 1    Bounce Lighting on / off
;   Numpad 2    RT Lamps on / off
;   Numpad 3    Sun Shadows on / off
;   Numpad 4    Glass Reflections on / off
;   Numpad 5    Ray Reconstruction on / off
;   Numpad 6    Water Reflections on / off
;   Numpad 7    Glass Refraction on / off
;   Numpad 8    Reflection Amount: next level (1 to 5, then back to 1)
;   Numpad 9    Ray Tracing Quality: next level (Low, Medium, High, Ultra, Insane, then back to Low)
;   Numpad .    probe: logs what is under the crosshair (for bug reports)
; These are the settings of the OSF Settings menu. There are no other keys in this build (set a key to 0 to turn it off).
'''
head, sep, rest = ini.partition('; Each key shows what it switched as a top-left message (bOnScreenMessages).\n')
assert sep, 'key map header not found'
ini = KEYMAP + rest.lstrip('\n') if False else KEYMAP + '\n' + rest.lstrip('\n')
ini = ini.rstrip('\n') + '\n\n[Overlay]\n; The overlay window is a development tool: off.\nbOverlay=0\n'
open(os.path.join(plug, 'Starlight.ini'), 'wb').write(ini.replace('\n', nl).encode())

shutil.copy2(os.path.join(R, r'dist\Starlight.esm'), out)
os.makedirs(os.path.join(out, 'Scripts'))
shutil.copy2(os.path.join(R, r'dist\Scripts\SFRT_OptionsQuest.pex'), os.path.join(out, 'Scripts'))
shutil.copytree(os.path.join(R, r'dist\SFSE\Plugins\OSF'), os.path.join(plug, 'OSF'))
shutil.copytree(os.path.join(R, r'dist\textures'), os.path.join(out, 'textures'))
shutil.copy2(os.path.join(R, 'LICENSE'), os.path.join(out, 'LICENSE.txt'))
lic = os.path.join(out, 'Third-party licenses')
os.makedirs(lic)
shutil.copy2(os.path.join(R, r'external\commonlibsf\COPYING'), os.path.join(lic, 'CommonLibSF - COPYING.txt'))
shutil.copy2(os.path.join(R, r'external\commonlibsf\EXCEPTIONS'), os.path.join(lic, 'CommonLibSF - EXCEPTIONS.txt'))
shutil.copy2(os.path.join(R, r'external\commonlibsf\lib\commonlib-shared\EXCEPTIONS'), os.path.join(lic, 'commonlib-shared - EXCEPTIONS.txt'))
shutil.copy2(os.path.join(R, r'external\streamline\license.txt'), os.path.join(lic, 'NVIDIA Streamline headers - license.txt'))
shutil.copy2(os.path.join(R, r'external\spdlog\LICENSE'), os.path.join(lic, 'spdlog - LICENSE.txt'))

readme = f"""Starlight - Starfield Ray Tracing {ver}
=====================================

Real-time ray tracing for Starfield: shadows, reflections, bounce lighting and lamp lighting.

EXPERIMENTAL BETA, TESTED ON NVIDIA CARDS ONLY. I made it on an NVIDIA RTX 5080 and have never run it on an AMD card, so I do not know how it behaves there.

I NEED YOUR HELP TESTING IT. Whatever card you have:
- Send me your log (see HELPING TEST below). Even a session where nothing went wrong helps.

Everyone who sends me a log or a benchmark gets a shout out on the Nexus page. Tell me the name you want listed.
- Run the benchmark if you have 5 minutes: press Alt+F11 and leave the game alone.
- Tell me about anything that looks wrong: aim at it, press Numpad . (period), then send me your log with a note of where you were.

REQUIREMENTS
- Starfield 1.16.244 (Steam). On any other game version Starlight stays off.
- SFSE (Starfield Script Extender) for 1.16.244, and Address Library for SFSE Plugins. Start the game through SFSE.
- A graphics card with hardware ray tracing (NVIDIA RTX 20 series or newer recommended; AMD RX 6000 or newer is untested).
- Recommended: OSF Settings 1.3.0 or newer (a Starlight menu with preview pictures; press F10).
- Optional, NVIDIA only: DLSS Ray Reconstruction. It needs NVIDIA's Streamline 2.14.16 files, which are NOT in this download:
  https://github.com/NVIDIA-RTX/Streamline/releases/tag/v2.14.16 . The install steps are on the Nexus page.

INSTALL
- Mod Organizer 2 or Vortex: install this zip as a mod, enable it, and make sure Starlight.esm is ticked in the plugin list.
- By hand: copy the SFSE, Scripts and textures folders and Starlight.esm into Starfield's Data folder, then enable Starlight.esm.

USE
- Load a save and ray tracing is on.
- Keys (NumLock on for the numpad; each key shows a message on screen):
    F8         all ray tracing off / back on, to compare with the game's own look
    Alt+F11    hands-off benchmark (about 4.5 minutes), again to cancel
    Numpad 0   Reflections on / off
    Numpad 1   Bounce Lighting on / off
    Numpad 2   RT Lamps on / off
    Numpad 3   Sun Shadows on / off
    Numpad 4   Glass Reflections on / off
    Numpad 5   Ray Reconstruction on / off
    Numpad 6   Water Reflections on / off
    Numpad 7   Glass Refraction on / off
    Numpad 8   Reflection Amount: next level (1 to 5, then back to 1)
    Numpad 9   Ray Tracing Quality: next level (Low to Insane, then back to Low)
    Numpad .   probe: writes what is under the crosshair to the log (aim at a problem and press it before you report it)
- Settings: OSF Settings (F10) if you have it, otherwise Settings > Gameplay Options > Starlight - Ray Tracing.
- Advanced settings are in Starlight.ini (Data\\SFSE\\Plugins), each explained in the file.

HELPING TEST
1. Send me your log. It is Documents\\My Games\\Starfield\\SFSE\\Logs\\Starlight.log and is rewritten each time you start the game, so copy it right after you quit (older logs are in the "Starlight Logs" folder beside it). Upload it to a file-sharing site such as Google Drive or pastebin.com and post the link on the Nexus page. Say what graphics card and driver you have.
2. Run the benchmark (about 4.5 minutes). Load a save, stand still, press Alt+F11 and do not touch the mouse or keyboard. Then send me the newest "Bench <date and time>" folder from the "Starlight Logs" folder (results.csv is the important file) with Starlight.log. For numbers I can compare use 2560x1440, DLSS Quality, Frame Generation off, but any setup helps.
3. Report what looks wrong. Press F8: if it goes away it is Starlight. Aim at it and press Numpad . (the probe), take a screenshot with ray tracing on and one with it off, then send the log as above. If the game crashed, add the newest file from Documents\\My Games\\Starfield\\SFSE\\Crashlogs.

UNINSTALL
- Disable or remove the mod. A save made with it mentions the missing Starlight.esm once, which is harmless.

LICENSE AND SOURCE CODE
- Free software under the GNU General Public License v3.0 (LICENSE.txt). Source: https://github.com/JerKnuts/Starlight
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
