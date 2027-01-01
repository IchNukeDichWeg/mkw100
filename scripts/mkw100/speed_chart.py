#!/usr/bin/env python3
"""The README's chart of the speed of each version: docs/mkw100/pictures/speed-by-version-light.svg and -dark.svg.

    python -I scripts/mkw100/speed_chart.py <folder for the two files>

A new version gets a name in VERSIONS and a number in each line (None: not measured). All numbers of a line must come from
the same test, or the line says nothing. The laptop's: 1,024 racers on Luigi Circuit, MKW100_TEST_ROAD_GRID=1, --headless --lockstep (no limit
of 60), --race-roster=varied, every picture drawn, steps 600 to 1,200 of the race, the
middle one of three races a version, measured in turn. The Mac's are IchNukeDichWeg's, from pull request 70: 1,000 racers
with the standard roster, which is lighter, steps 308 to 1,528, the mean of two races, 10.0 and 6.6 ms a step. Its 1.2.1 is
pull requests 67 and 70 on top of 1.2.0. Change FOOT when the Mac has run the laptop's test.
"""
import os
import sys

VERSIONS = ['1.1.0', '1.2.0-beta1', '1.2.0-beta2', '1.2.0', '1.2.1']
LINES = [('Apple M5 Pro', 'mac', [None, None, None, 100.0, 151.5]),
         ('Ryzen 7 PRO 6850U laptop', 'laptop', [12.8, 37.6, 42.1, 41.1, 55.9])]
TITLE = 'FPS with about 1,000 racers'
NOTE = "Luigi Circuit, every picture drawn, measured without the game's limit of 60"
FOOT = ['The Mac ran a lighter test, with fewer different karts and characters, and almost the same code as 1.2.1.',
        'The older versions have not been measured on it.']
FULL = 60  # steps of the race a second at full speed

COLOURS = {
    'light': dict(card='#ffffff', edge='#d1d9e0', grid='#e6e8eb', ink='#191919', soft='#666666', laptop='#008a17', mac='#257de0'),
    'dark': dict(card='#161b22', edge='#3d444d', grid='#2a3038', ink='#efefef', soft='#9c9c9c', laptop='#0aac23', mac='#338ced'),
}
WIDTH, HEIGHT, LEFT, RIGHT, TOP, BOTTOM = 880, 540, 66, 684, 116, 428


def chart(c):
    top = max([FULL] + [v for _, _, values in LINES for v in values if v])
    step = 20 if top <= 80 else 40
    top = step * -(-int(top) // step)
    gap = (RIGHT - LEFT - 52) / (len(VERSIONS) - 1)
    x = [LEFT + 32 + gap * i for i in range(len(VERSIONS))]

    def y(value):
        return BOTTOM - (BOTTOM - TOP) * value / top

    said = '. '.join(name + ': ' + ', '.join(f'{v} {n:.0f}' for v, n in zip(VERSIONS, values) if n) for name, _, values in LINES)
    out = [f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {WIDTH} {HEIGHT}" role="img" aria-label="{TITLE}. {said}. {FULL} is full speed." '
           'font-family="-apple-system, BlinkMacSystemFont, \'Segoe UI\', \'Noto Sans\', Helvetica, Arial, sans-serif">',
           f'<rect x="0.5" y="0.5" width="{WIDTH - 1}" height="{HEIGHT - 1}" rx="8" fill="{c["card"]}" stroke="{c["edge"]}"/>',
           f'<text x="28" y="42" font-size="20" font-weight="600" fill="{c["ink"]}">{TITLE}</text>',
           f'<text x="28" y="66" font-size="14" fill="{c["soft"]}">{NOTE}</text>']
    for tick in range(0, top + 1, step):
        out.append(f'<line x1="{LEFT}" x2="{RIGHT}" y1="{y(tick):.1f}" y2="{y(tick):.1f}" stroke="{c["grid"]}"/>')
        out.append(f'<text x="{LEFT - 12}" y="{y(tick) + 5:.1f}" font-size="14" text-anchor="end" fill="{c["soft"]}">{tick}</text>')
    for at, name in zip(x, VERSIONS):
        out.append(f'<text x="{at:.1f}" y="{BOTTOM + 28}" font-size="14" text-anchor="middle" fill="{c["soft"]}">{name}</text>')
    out += [f'<line x1="{LEFT}" x2="{RIGHT}" y1="{y(FULL):.1f}" y2="{y(FULL):.1f}" stroke="{c["soft"]}" stroke-width="1.5" stroke-dasharray="6 4"/>',
            f'<text x="{LEFT}" y="{y(FULL) - 9:.1f}" font-size="14" fill="{c["soft"]}">Full speed: {FULL}</text>']
    for name, key, values in LINES:
        points = [(a, y(v), v) for a, v in zip(x, values) if v]
        line = ' '.join(f'{a:.1f},{b:.1f}' for a, b, _ in points)
        if len(LINES) == 1:
            out.append(f'<polygon points="{points[0][0]:.1f},{BOTTOM} {line} {points[-1][0]:.1f},{BOTTOM}" fill="{c[key]}" fill-opacity="0.1"/>')
        out.append(f'<polyline points="{line}" fill="none" stroke="{c[key]}" stroke-width="2.5" stroke-linejoin="round" stroke-linecap="round"/>')
        out += [f'<circle cx="{a:.1f}" cy="{b:.1f}" r="5" fill="{c[key]}" stroke="{c["card"]}" stroke-width="2"/>' for a, b, _ in points]
        out += [f'<text x="{a:.1f}" y="{b - 14:.1f}" font-size="16" font-weight="600" text-anchor="middle" fill="{c["ink"]}">{v:.0f}</text>' for a, b, v in points[:-1]]
        a, b, v = points[-1]
        out.append(f'<text x="{RIGHT + 10}" y="{b + 9:.1f}" font-size="26" font-weight="600" fill="{c["ink"]}">{v:.0f}</text>')
        out.append(f'<text x="{RIGHT + 10}" y="{b + 30:.1f}" font-size="14" fill="{c["soft"]}">{name}</text>')
    out += [f'<text x="28" y="{BOTTOM + 66 + 20 * i}" font-size="14" fill="{c["soft"]}">{line}</text>' for i, line in enumerate(FOOT)]
    return '\n'.join(out + ['</svg>']) + '\n'


if __name__ == '__main__':
    for mode, colours in COLOURS.items():
        with open(os.path.join(sys.argv[1], f'speed-by-version-{mode}.svg'), 'w', encoding='utf-8', newline='\n') as f:
            f.write(chart(colours))
