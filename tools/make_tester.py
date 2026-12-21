# Builds build/tester/Starlight <version> Tester.zip: the current DLL, the dist ini with every key off but F8 and Alt+F11 (benchmark), Ultra,
# soak monitor on (no event pictures, nothing on screen), overlay off, the menu esm and script, and a README for the tester.
# Run after a build: py -3 tools/make_tester.py
import os, re, shutil, zipfile
R = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))  # the project folder (tools/..)
ver = open(os.path.join(R, 'VERSION')).read().strip()
name = f"Starlight {ver} Tester"
out = os.path.join(R, 'build', 'tester', name)
if os.path.isdir(out):
    shutil.rmtree(out)
plug = os.path.join(out, 'SFSE', 'Plugins')
os.makedirs(plug)
shutil.copy2(os.path.join(R, r'build\windows\x64\release\Starlight.dll'), plug)
shutil.copy2(os.path.join(R, r'tools\collect_logs.ps1'), out)

ini = open(os.path.join(R, r'dist\Starlight.ini'), 'rb').read().decode('utf-8-sig')
nl = '\r\n' if '\r\n' in ini else '\n'
ini = ini.replace('\r\n', '\n')
# every hotkey off except F8
n = 0
def off(m):
    global n
    if m.group(1) == 'iMasterToggleKey':
        return m.group(0)
    n += 1
    return f"{m.group(1)}=0"
ini = re.sub(r'^(i\w*Key)=\d+', off, ini, flags=re.M)
def setv(key, val):
    global ini
    pat = re.compile(rf'^{key}=.*$', re.M)
    assert len(pat.findall(ini)) == 1, key
    ini = pat.sub(f'{key}={val}', ini)
setv('iReflectionQuality', 2)
setv('iShadowQuality', 2)
setv('bStartAllOff', 0)
setv('bSoakMonitor', 1)
setv('iBenchmarkKey', 122)  # F11 : the benchmark. Owner (2026-12-10): no other keys but F8 and this
# keys the dist ini doesn't list default to on in the plugin: switch them off too
ini = ini.replace('iBenchmarkKey=122\n', 'iBenchmarkKey=122\niGlassSeparateKey=0\n')
setv('iSoakPictureGapSeconds', -1)  # no event pictures: one log file per run to send
setv('bProfiler', 1)
setv('bVerboseLog', 0)
ini = ini.rstrip('\n') + '\n\n[Overlay]\n; Tester build: the overlay window is off.\nbOverlay=0\n'
head = f"""; ==== TESTER BUILD ({ver}) ====
; Starts at Medium quality. Keys: F8 switches every RT effect off and back on, to compare with the game's own look;
; Alt+F11 runs the benchmark. Other keys listed below are switched off (set to 0).
; Logs: Documents\\My Games\\Starfield\\SFSE\\Logs\\Starlight.log, and the "Starlight Logs" folder next to it
; (earlier runs, and the soak monitor's "Soak <time>.log": performance every second, shadow and light pops, hitches).
; The soak monitor shows nothing on screen (the overlay is off).
; ============================

"""
ini = head + ini
# the in-game menu (Gameplay Options)
shutil.copy2(os.path.join(R, r'dist\Starlight.esm'), out)
os.makedirs(os.path.join(out, 'Scripts'))
shutil.copy2(os.path.join(R, r'dist\Scripts\SFRT_OptionsQuest.pex'), os.path.join(out, 'Scripts'))
# 0.6.125: the OSF Settings page and its preview pictures (used only when OSF Settings is installed)
shutil.copytree(os.path.join(R, r'dist\SFSE\Plugins\OSF'), os.path.join(plug, 'OSF'))
shutil.copytree(os.path.join(R, r'dist\textures'), os.path.join(out, 'textures'))
# GPL-3.0: the licence goes with the binary, and where to get the source
shutil.copy2(os.path.join(R, 'LICENSE'), os.path.join(out, 'LICENSE.txt'))
lic = os.path.join(out, 'Third-party licenses')
os.makedirs(lic)
shutil.copy2(os.path.join(R, r'external\commonlibsf\COPYING'), os.path.join(lic, 'CommonLibSF - COPYING.txt'))
shutil.copy2(os.path.join(R, r'external\commonlibsf\EXCEPTIONS'), os.path.join(lic, 'CommonLibSF - EXCEPTIONS.txt'))
shutil.copy2(os.path.join(R, r'external\commonlibsf\lib\commonlib-shared\EXCEPTIONS'), os.path.join(lic, 'commonlib-shared - EXCEPTIONS.txt'))
shutil.copy2(os.path.join(R, r'external\streamline\license.txt'), os.path.join(lic, 'NVIDIA Streamline headers - license.txt'))
shutil.copy2(os.path.join(R, r'external\spdlog\LICENSE'), os.path.join(lic, 'spdlog - LICENSE.txt'))  # MIT, linked into the DLL
open(os.path.join(plug, 'Starlight.ini'), 'wb').write(ini.replace('\n', nl).encode())

readme = f"""Starlight - Starfield Ray Tracing {ver} - tester build
=====================================================

Ray-traced shadows, reflections, global illumination and lamp lighting for Starfield.
This build starts at Medium quality (the default; High and Ultra are in the menu).

IT HAS ONLY BEEN TESTED ON NVIDIA CARDS. I made it on an NVIDIA RTX 5080 and have never run it on an AMD card, so I do not
know how it behaves there. I NEED YOUR HELP TESTING IT, whatever card you have: send me your log, run the benchmark if you
have 5 minutes, and tell me about anything that looks wrong (details under WHAT TO SEND BACK).
Everyone who sends me a log or a benchmark gets a shout out on the Nexus page: tell me the name you want listed.

REQUIREMENTS
- Starfield 1.16.244 (Steam). The plugin won't load on any other game version.
- SFSE (Starfield Script Extender), launch the game through it.
- Borderless or full-screen, DLSS upscaling recommended (Quality). DLAA works but costs a lot more.
- Optional, NVIDIA only: DLSS Ray Reconstruction (cleaner picture). Without it RT still runs and a message says it
  is off once a save is loaded. To add it:
  1. Download the Streamline SDK 2.14.16 zip from NVIDIA:
     https://github.com/NVIDIA-RTX/Streamline/releases/tag/v2.14.16
  2. From its bin\\x64 folder (not the "development" folder) copy these into the folder that holds Starfield.exe,
     replacing the game's own (back those up first):
       sl.common.dll, sl.interposer.dll, sl.dlss.dll, sl.dlss_d.dll, sl.dlss_g.dll, sl.nis.dll, sl.pcl.dll,
       sl.reflex.dll, nvngx_dlss.dll, nvngx_dlssd.dll, nvngx_dlssg.dll
  All the sl.*.dll files must be from the same version, or the game crashes at start-up. With MO2 Root Builder they can
  go in a mod's Root folder instead. To undo, put your backups back (or use Steam's "Verify integrity of game files").

INSTALL (Mod Organizer 2)
- Install this zip as a mod, enable it, and enable the Starlight.esm plugin.
- Without MO2: copy the SFSE, Scripts and textures folders and Starlight.esm into Starfield's Data folder, then enable
  Starlight.esm.
- In game: Settings > Gameplay Options > Starlight - Ray Tracing. Reflection Amount has 5 levels and starts at level 3.
- With OSF Settings installed (optional; for the preview pictures 1.3.0 as re-released 10 December, an earlier 1.3.0 download rejects the page), use its Starlight page instead (F10). The
  Gameplay Options are then ignored.

HOW TO TEST
- Load a save. RT is on from the start.
- BENCHMARK: load a save, stand somewhere busy, press Alt+F11 and leave the mouse and keyboard alone for about 4 minutes
  (the HUD disappears and your weapon is holstered; Alt+F11 again cancels). It tries each setting on its own and puts everything
  back afterwards. Run it in a city (New Atlantis or Neon) and, if you can, once outdoors on a planet.
- F8 switches every RT effect off (the game's own look) and back on. Use it to compare the same spot both ways.
- Good places: Neon (lots of lamps and reflections), Jemison / New Atlantis (daylight, crowds), any interior.
- Things worth reporting, with a screenshot (RT on and off at the same spot) if you can:
  - frame rate with RT on vs off;
  - anything that looks wrong: flickering or popping shadows, missing or wrong shadows on people or objects,
    reflections that are too bright, too dark or show the wrong thing, light leaking through walls;
  - stutters, crashes, freezes.

WHAT TO SEND BACK
- Easiest: right-click collect_logs.ps1 (in this zip) and choose "Run with PowerShell". It puts one zip with the logs on your
  Desktop, with your Windows user name removed. It sends nothing anywhere.
- After a benchmark: open Documents\\My Games\\Starfield\\SFSE\\Logs\\Starlight Logs\\, right-click the newest
  "Bench <date time>" folder, choose "Compress to ZIP file" and send that zip. It holds the results, your graphics
  card, CPU, resolution, DLSS and Frame Generation settings, the log, the other mods and tools loaded into the game, and a half-size picture of each step.
- For a problem you saw while playing: send Documents\\My Games\\Starfield\\SFSE\\Logs\\Starlight.log, from before you
  start the game again if you can, and say roughly when and where it
  happened.
- After a crash: also the newest file in Documents\\My Games\\Starfield\\SFSE\\Crashlogs\\ (if you use a crash logger; that file may contain your user name).
- Starlight leaves your Windows user name out of its own log and benchmark files.
- A log is about 300 KB, so you can paste it on https://pastebin.com/ and send me the link, or use any file-sharing site such as Google Drive.
- Tell me your graphics card and driver version, even if nothing went wrong. A log from a card I have not tested (AMD especially) is worth a lot to me.

UNINSTALL
- Disable the mod (or delete SFSE\\Plugins\\Starlight.dll and Starlight.ini, Starlight.esm and
  Scripts\\SFRT_OptionsQuest.pex, SFSE\\Plugins\\OSF\\Settings\\schemas\\starlight.json and textures\\starlight).

LICENSE AND SOURCE CODE
- Starlight is free software under the GNU General Public License v3.0 (LICENSE.txt).
- Source code: https://github.com/JerKnuts/Starlight . If the source of version {ver} is not there yet, ask whoever
  sent you this zip and they will give it to you.
"""
open(os.path.join(out, 'README - Tester.txt'), 'wb').write(readme.replace('\n', '\r\n').encode())

z = os.path.join(R, 'build', 'tester', name + '.zip')
if os.path.exists(z):
    os.remove(z)
with zipfile.ZipFile(z, 'w', zipfile.ZIP_DEFLATED) as zf:
    for root, _, files in os.walk(out):
        for f in files:
            p = os.path.join(root, f)
            zf.write(p, os.path.relpath(p, out))
print('keys off:', n)
print(z, os.path.getsize(z))
