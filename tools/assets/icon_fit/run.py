#!/usr/bin/env python3
"""Free replacements for the icons of the original screen, found and fitted by program.

    python3 -I tools/assets/icon_fit/run.py files OUT           the SVG files of choice.json below OUT, and the rows for make_public_assets.py
    python3 -I tools/assets/icon_fit/run.py sheet PNG COMMIT    picture: the original, what the firmware had at COMMIT, all candidates with their score
    python3 -I tools/assets/icon_fit/run.py proof               the score of the known sources, to see that it agrees with the eye
    python3 -I tools/assets/icon_fit/run.py sets [JOBS]         downloads the sets that Iconify lacks (54 MB) and makes the thumbnails (0.6 GB)
    python3 -I tools/assets/icon_fit/run.py search [NAME...]    looks through all sets: about 20 s, then 15 to 60 s per icon; without NAME all icons
    python3 -I tools/assets/icon_fit/run.py shapes [NAME...]    icons of simple shapes: 5 to 90 s each
    python3 -I tools/assets/icon_fit/run.py combine             flame, cloud with word, calendar with clock; after search heat_outer heat_inner
    python3 -I tools/assets/icon_fit/run.py all [JOBS]          sets, search, shapes, combine, proof

The search only proposes: its results stand in reference/downloads/icon_fit/results, and a person takes one over into choice.json. "files" gives the same
bytes every time. The original pictures serve only as the yardstick of the score; they and the downloads are not in git (OT3_REFERENCE names the folder). Nothing is traced: every result is a free icon that was scaled, turned or got another line width, a combination of
such icons, or a hand-written template of simple shapes with fitted numbers.
Needs pycairo 1.27.0, numpy 2.3.5, scipy 1.18.1, Pillow 12.1.1, fontTools 4.61.1 with brotli and skia-pathops 0.9.2 (the versions used).
Licences: third_party/README.md.
"""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

ICONS = ('arrow_left arrow_right bar_bluetooth bar_opentherm bar_wifi icon_add icon_cool icon_delete icon_heat icon_manual icon_menu icon_off icon_refresh '
         'icon_water menu_display menu_reset menu_schedule menu_sysinfo menu_wifi sensor_bluetooth sensor_builtin sensor_external heat_outer heat_inner '
         'mqtt_cloud').split()


def main():
    step, rest = (sys.argv + [''])[1], sys.argv[2:]
    if step not in ('files', 'sheet', 'proof', 'sets', 'search', 'shapes', 'combine', 'all') or len(rest) != {'files': 1, 'sheet': 2}.get(step, len(rest)): raise SystemExit(__doc__)
    from drawing import WORK
    os.makedirs(WORK + '/results', exist_ok=True)
    if step in ('files', 'sheet'):
        import deliver
        (deliver.files if step == 'files' else deliver.sheet)(*rest)
    if step in ('sets', 'all'):
        import sets
        sets.download(); sets.convert(); sets.thumbs(int(rest[0]) if rest else 4)
    if step in ('search', 'all'):
        import search
        names = rest if step == 'search' and rest else ICONS
        for i in range(0, len(names), 5): search.search(names[i:i+5])
    if step in ('shapes', 'all'):
        import shapes
        for name in rest if step == 'shapes' and rest else shapes.START: shapes.search(name)
    if step in ('combine', 'all'):
        import combine
        combine.flame([('basil:fire-solid', 'basil:fire-solid', 0)]); combine.word(); combine.calendar()
    if step in ('proof', 'all'):
        import proof
        proof.proof()


if __name__ == '__main__':
    main()
