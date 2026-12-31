# Keeps docs/BENCHMARKS.md: every finished benchmark from every card we have, with the version it ran on.
#   py -3 tools/bench_table.py [folder or zip ...]
# Reads the owner's Bench folders plus any folders or tester zips given, adds the new runs to docs/benchmarks.csv
# (the data, so a run stays after its folder is gone) and rewrites the document from it.
import csv, glob, io, os, re, sys, zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DATA = os.path.join(ROOT, 'docs', 'benchmarks.csv')
DOC = os.path.join(ROOT, 'docs', 'BENCHMARKS.md')
OWN = os.path.expanduser(r'~\Documents\My Games\Starfield\SFSE\Logs\Starlight Logs')

FIELDS = ['run', 'version', 'card', 'screen', 'upscaler', 'frame gen', 'place', 'off', 'low', 'medium', 'high', 'ultra',
          'insane', 'ultra refl ms', 'ultra sun ms', 'ultra scene ms', 'low refl ms', 'low scene ms',
          'ultra half-rate fps', 'low half-rate fps']

# where the benchmark has been run, from the runs that were named when they were made
PLACES = {'Astral Lounge': [(-36, 150, 121), (-33, 147, 119)], 'Neon Core': [(71, 39, 352)], 'Ryujin Lobby': [(151, 30, 352)],
          'Ebbside': [(499, 509, 97)], 'Akila': [(-1824, -718, 31), (-1940, -661, 36)], 'Akila, The Rock': [(-88, 40, -143)],
          'The Lodge': [(-17, -89, 2), (0, -82, 2)], 'Seaweed Farm': [(823, -797, -11)], 'Jemison Mercantile': [(-779, 1731, -158)],
          'The Eye': [(24, -21, 4), (32, 5, 4)], 'New Atlantis': [(-762, 1664, -160), (-841, 1618, -164), (-757, 1719, -158)]}


def place_of(info, folder):
    named = re.search(r' - Run \d+ (.+)$', folder)
    if named:
        return named.group(1)
    line = re.search(r'place: (.*)', info)
    if not line:
        return '?'
    name = line.group(1).split(' (')[0].strip()
    if name and name != '(no location)' and not line.group(1).startswith('(no location)'):
        return name  # the game named it
    at = re.search(r'\((-?\d+) (-?\d+) (-?\d+)\)', line.group(1))
    if at:
        p = tuple(map(int, at.groups()))
        for name, spots in PLACES.items():
            if any(sum((a - b) ** 2 for a, b in zip(p, s)) < 60 ** 2 for s in spots):
                return name
    return 'at ' + ' '.join(at.groups()) if at else '?'


# what a run's own files don't say (run, card): an upscaler-less run has no output size in info.txt
FILL = {('2026-12-25 13.52.16', 'RX 6700 XT'): {'screen': '2560x1440'}}


def run_of(folder, info, text):
    if 'finished' not in info or 'short list' in info:  # one round's test, not a benchmark
        return None
    rows = {r.get('setting', ''): r for r in csv.DictReader(io.StringIO(text))}

    def find(*starts):
        for name, r in rows.items():
            if name.startswith(starts):
                return r
        return {}

    def exact(level):
        return rows.get('quality ' + level, {})

    ultra = find('everything on (', 'all on but')
    if not ultra:
        return None
    get = lambda pattern: (re.search(pattern, info) or [None, '?'])[1].strip()
    upscaler = get(r'DLSS: ([^,\n\r]+)')
    low = exact('Low')
    return {
        'run': re.search(r'Bench (\S+ \S+)', folder).group(1), 'version': get(r'Starlight ([\d.]+?)(?:\.0)?[\r\n]'),
        'card': get(r'graphics card: ([^(\n\r]+)').replace('NVIDIA GeForce ', '').replace('AMD Radeon ', ''),
        'screen': get(r'output (\d+x\d+)'), 'upscaler': 'no DLSS' if upscaler.startswith('not running') else 'DLSS ' + upscaler,
        'frame gen': get(r'Frame Generation: (on|off)\b'), 'place': place_of(info, folder),
        'off': find('ray tracing off').get('fps', ''), 'low': low.get('fps', ''), 'medium': exact('Medium').get('fps', ''),
        'high': exact('High').get('fps', ''), 'ultra': ultra.get('fps', ''), 'insane': exact('Insane').get('fps', ''),
        'ultra refl ms': ultra.get('reflections ms', ''), 'ultra sun ms': ultra.get('sun ms', ''),
        'ultra scene ms': ultra.get('scene ms', ''), 'low refl ms': low.get('reflections ms', ''),
        'low scene ms': low.get('scene ms', ''),
        'ultra half-rate fps': find('Reflections 1 ray per 2x2').get('fps', ''),
        'low half-rate fps': find('quality Low, reflections 1 ray').get('fps', ''),
    }


def read(path):
    """(folder name, info.txt, results.csv) for every benchmark in a folder or a zip"""
    if os.path.isfile(path) and path.lower().endswith('.zip'):
        with zipfile.ZipFile(path) as z:
            for n in z.namelist():
                if n.endswith('results.csv'):
                    base = n[:-len('results.csv')]
                    if base + 'info.txt' in z.namelist():
                        yield (os.path.basename(base.rstrip('/')), z.read(base + 'info.txt').decode('utf-8', 'replace'),
                               z.read(n).decode('utf-8', 'replace'))
        return
    for f in glob.glob(os.path.join(glob.escape(path), '**', 'results.csv'), recursive=True):
        folder = os.path.dirname(f)
        try:
            with open(os.path.join(folder, 'info.txt'), encoding='utf-8', errors='replace') as i, \
                    open(f, encoding='utf-8', errors='replace') as r:
                yield os.path.basename(folder), i.read(), r.read()
        except OSError:
            pass


def table(head, rows):
    out = ['| ' + ' | '.join(head) + ' |', '|' + '---|' * len(head)]
    return out + ['| ' + ' | '.join(str(c) if c else '-' for c in r) + ' |' for r in rows]


def write(runs):
    runs = sorted(runs.values(), key=lambda r: r['run'], reverse=True)
    cards = sorted({r['card'] for r in runs})
    doc = ['# Benchmark results by graphics card', '',
           'Every finished benchmark we have, newest first. Made by `tools/bench_table.py` from `docs/benchmarks.csv`;',
           'edit the notes in the script, not here. The 0.87.2 New Atlantis run of 2026-12-26 21.01.50 hit a ray pass slowdown: its Low and Medium figures are wrong. Numbers are fps unless marked ms. **Compare like with like:** the version,',
           'place, screen size, upscaler and Frame Generation all change them.', '', '## Latest run of each card', '']
    latest = [next(r for r in runs if r['card'] == c) for c in cards]
    doc += table(['Card', 'Version', 'Screen', 'Upscaler', 'FG', 'Place', 'RT off', 'Low', 'Medium', 'High', 'Ultra'],
                 [[r[k] for k in ('card', 'version', 'screen', 'upscaler', 'frame gen', 'place', 'off', 'low', 'medium', 'high', 'ultra')] for r in latest])
    doc += ['', '## Where the time goes (latest run of each card)', '']
    doc += table(['Card', 'Version', 'Ultra reflections ms', 'Ultra sun ms', 'Ultra scene ms', 'Low reflections ms', 'Low scene ms',
                  'Ultra half-rate fps', 'Low half-rate fps'],
                 [[r[k] for k in ('card', 'version', 'ultra refl ms', 'ultra sun ms', 'ultra scene ms', 'low refl ms', 'low scene ms',
                                  'ultra half-rate fps', 'low half-rate fps')] for r in latest])
    doc += ['', 'On cards other than NVIDIA the benchmark leaves Bounce Lighting and RT Lamps off, so their "Ultra" and "High"',
            'are doing less work than the same level on NVIDIA.', '', '## Reports without a finished benchmark', '',
            '- RTX 5070 Ti 16 GB, 0.64.2, 3840x2160 **DLAA** (renders all 8.3 million pixels), The Lodge, 2026-12-24: RT off 40 fps',
            '  (looks capped: card at 79% load), Low 13.5, Medium 9.7, High 8.8, Ultra 8.8; the GPU was reset in the Insane step. Ultra ray',
            '  tracing 91.8 ms: bounce 25.1, reflections 20.6, lamps 32.2, glass 8.5, scene 1.5. That is 11.1 ms per million pixels; the',
            '  RTX 5080 at the same place (0.87.2, rendering 1704x940) takes 10.6. The slowness is the pixel count, not the card.',
            '- RX 7700 XT 12 GB, 0.64.2, no upscaler, Medium, up to 3840x1620, The Lodge (interior, logs of 2026-12-24, medians):',
            '  Bounce Lighting and RT Lamps off: 21 fps, ray tracing 33 ms (reflections 25, glass 5, scene 1.6; no sun indoors).',
            '  RT Lamps on: 2 fps, the lamp pass alone 402 ms (7 samples). With Bounce Lighting on as well it was switched off',
            '  by the slow-frame guard before a time was recorded.',
            '- RX 7700 XT 12 GB, 3840x1620, no upscaler, 0.53.4, Medium (logs only): GPU passes 340-900 ms a frame, mostly Bounce',
            '  Lighting (~310 ms) and RT Lamps (~110 ms). Both off: 10-13 fps; 24-53 fps at 1920x808. RT off 108 fps.',
            '- RX 7700 XT, 0.53.7: the benchmark hung the PC twice at Ultra with Bounce Lighting and RT Lamps on. They have been',
            '  left out of the run on non-NVIDIA cards since 0.62.11.', '', '## All runs']
    for c in cards:
        doc += ['', '### ' + c, '']
        doc += table(['Run', 'Version', 'Place', 'Screen', 'Upscaler', 'FG', 'RT off', 'Low', 'Medium', 'High', 'Ultra', 'Insane', 'Ultra refl ms'],
                     [[r[k] for k in ('run', 'version', 'place', 'screen', 'upscaler', 'frame gen', 'off', 'low', 'medium', 'high', 'ultra', 'insane', 'ultra refl ms')]
                      for r in runs if r['card'] == c])
    with open(DOC, 'w', encoding='utf-8', newline='\r\n') as f:
        f.write('\n'.join(doc) + '\n')


def main():
    runs = {}
    if os.path.exists(DATA):
        with open(DATA, encoding='utf-8', newline='') as f:
            runs = {(r['run'], r['card']): r for r in csv.DictReader(f)}
    before = len(runs)
    for source in [OWN] + sys.argv[1:]:
        for folder, info, text in read(source):
            r = run_of(folder, info, text)
            if r:
                r.update(FILL.get((r['run'], r['card']), {}))
                runs[(r['run'], r['card'])] = r
    with open(DATA, 'w', encoding='utf-8', newline='') as f:
        w = csv.DictWriter(f, FIELDS)
        w.writeheader()
        w.writerows(sorted(runs.values(), key=lambda r: r['run']))
    write(runs)
    cards = {}
    for r in runs.values():
        cards[r['card']] = cards.get(r['card'], 0) + 1
    print(f'{len(runs)} runs ({len(runs) - before} new): {cards}')


if __name__ == '__main__':
    main()
