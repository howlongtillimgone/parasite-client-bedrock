"""Generates the feature catalogue for the docs site from the client's source code.

    python tools/docs/gen_features.py            # writes docs/using/features.md
    python tools/docs/gen_features.py --check    # fails if the page is out of date (used by CI)

Every feature is a Module subclass in client/src/modules/{qol,op}/*.cpp whose constructor passes
(id, name, description, Category::X, gate::Scope::Y). This reads those, plus each feature's settings
(addBool/addFloat/... calls), its default key and whether it's a hold-key, one-press or always-on feature.
"""
import os
import re
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
SRC = os.path.join(ROOT, 'client', 'src', 'modules')
OUT = os.path.join(ROOT, 'docs', 'using', 'features.md')

STR = r'"(?:[^"\\]|\\.)*"'
CTOR = re.compile(r'\b\w*Module\(\s*(' + STR + r')\s*,\s*(' + STR + r')\s*,\s*((?:' + STR + r'\s*)+),\s*Category::(\w+)\s*,\s*gate::Scope::(\w+)')
TEMPLATE_CTOR = re.compile(r'\b\w*Module\(\s*\w+\s*,\s*\w+\s*,\s*\w+\s*,\s*Category::(\w+)\s*,\s*gate::Scope::(\w+)')
MAKE = re.compile(r'make_unique<(\w+)>\(\s*(' + STR + r')\s*,\s*(' + STR + r')\s*,\s*((?:' + STR + r'\s*)+)[,)]')
SETTING = re.compile(r'add(Bool|Float|Int|Color|Text|Choice)\(\s*(' + STR + r')\s*,\s*(' + STR + r')')
CLASS = re.compile(r'^(?:class|struct)\s+(\w+)', re.M)
KEY = re.compile(r'setDefaultKey\(([^)]*)\)')

CATEGORIES = [  # (enum, title, blurb)
    ('Hud', 'HUD', 'Information drawn over the game. Every item can be moved, resized and restyled in the live HUD editor.'),
    ('View', 'Visuals', 'How the game looks: camera, zoom, lighting, outlines and screen effects.'),
    ('Input', 'Input', 'Mouse and keyboard helpers, the Quick Wheel and key-bind tools.'),
    ('Chat', 'Chat', 'Chat tools: hotkeys, filters, timestamps and a message log.'),
    ('Extras', 'Extras', 'Everything else: Discord status, screenshots, waypoints and small conveniences.'),
    ('Movement', 'Movement', 'Overpowered movement. Your own worlds only.'),
    ('Vision', 'Vision', 'Seeing through walls and in the dark. Your own worlds only.'),
    ('World', 'World', 'Changing the world around you. Your own worlds only.'),
    ('Combat', 'Combat', 'Overpowered combat. Your own worlds only.'),
]
SCOPES = {
    'QoL': (':material-earth: Anywhere', 'anywhere'),
    'OpSelf': (':material-home: Your worlds', 'your worlds'),
    'OpSolo': (':material-account: Alone only', 'alone'),
    'Restricted': (':material-gavel: Server rules', 'server rules'),
}
KEYNAMES = {'VK_LMENU': 'Left Alt', 'VK_TAB': 'Tab', 'VK_F1': 'F1', 'VK_F2': 'F2', 'VK_LSHIFT': 'Left Shift', 'VK_SPACE': 'Space'}


def unq(s):
    parts = re.findall(STR, s)
    return ''.join(bytes(p[1:-1], 'utf-8').decode('unicode_escape').encode('latin-1').decode('utf-8') for p in parts)


def key_name(expr):
    expr = expr.strip()
    if expr in ('0', ''):
        return ''
    if re.fullmatch(r"'.'", expr):
        return expr[1]
    return KEYNAMES.get(expr, expr.replace('VK_', ''))


def chunk_info(text):
    settings = [(k, unq(i), unq(l)) for k, i, l in SETTING.findall(text)]
    if 'addHudStyle()' in text:
        settings.append(('Style', 'style.*', 'HUD style: size, background, label, accent and layout'))
    m = KEY.search(text)
    flags = []
    if re.search(r'bool alwaysOn\(\) const override\s*\{\s*return true', text):
        flags.append('always on')
    if re.search(r'bool isAction\(\) const override\s*\{\s*return true', text):
        flags.append('one press')
    if re.search(r'bool holdKey\(\) const override\s*\{\s*return true', text):
        flags.append('hold key')
    if 'setDefaultEnabled(true)' in text:
        flags.append('on by default')
    return settings, key_name(m.group(1)) if m else '', flags


def collect():
    features = []
    for sub in ('qol', 'op'):
        folder = os.path.join(SRC, sub)
        for fn in sorted(os.listdir(folder)):
            if not fn.endswith('.cpp'):
                continue
            text = open(os.path.join(folder, fn), encoding='utf-8').read()
            starts = [m.start() for m in CLASS.finditer(text)] + [len(text)]
            classes = {}
            for a, b in zip(starts, starts[1:]):
                chunk = text[a:b]
                name = CLASS.match(chunk).group(1)
                classes[name] = chunk
                m = CTOR.search(chunk)
                if m:
                    s, k, f = chunk_info(chunk)
                    features.append(dict(id=unq(m.group(1)), name=unq(m.group(2)), desc=unq(m.group(3)), cat=m.group(4),
                                         scope=m.group(5), settings=s, key=k, flags=f, file=f'{sub}/{fn}'))
            # Template features: one class, several features made in the file's factory function.
            for m in MAKE.finditer(text):
                cls = classes.get(m.group(1))
                t = TEMPLATE_CTOR.search(cls) if cls else None
                if not t:
                    continue
                s, k, f = chunk_info(cls)
                features.append(dict(id=unq(m.group(2)), name=unq(m.group(3)), desc=unq(m.group(4)), cat=t.group(1),
                                     scope=t.group(2), settings=s, key=k, flags=f, file=f'{sub}/{fn}'))
            # Numbered features (chat hotkeys): std::format ids, made in a loop.
            fm = re.search(r'Module\(std::format\("([\w.]+)\{\}", n\), std::format\("([^"]+)\{\}", n\),\s*(' + STR + r')\s*,\s*Category::(\w+)\s*,\s*gate::Scope::(\w+)', text)
            if fm:
                cls = next(c for c in classes.values() if fm.group(0) in c)
                loop = re.search(r'for \(int n = 1; n <= (\d+); \+\+n\)', text)
                s, k, f = chunk_info(cls)
                for n in range(1, int(loop.group(1)) + 1 if loop else 2):
                    features.append(dict(id=f'{fm.group(1)}{n}', name=f'{fm.group(2)}{n}', desc=unq(fm.group(3)), cat=fm.group(4),
                                         scope=fm.group(5), settings=s, key=k, flags=f, file=f'{sub}/{fn}'))
    seen, out = set(), []
    for f in features:
        if f['id'] not in seen:
            seen.add(f['id'])
            out.append(f)
    return out


def md_escape(s):
    return s.replace('|', '\\|').replace('<', '&lt;').replace('>', '&gt;')


def render(features):
    by_cat = {c[0]: [f for f in features if f['cat'] == c[0]] for c in CATEGORIES}
    total = len(features)
    op = sum(1 for f in features if f['scope'] in ('OpSelf', 'OpSolo'))
    lines = [
        '<!-- Generated by tools/docs/gen_features.py from client/src/modules. Do not edit by hand. -->',
        '# Feature catalogue',
        '',
        f'Parasite Client has **{total} features**: {total - op} quality-of-life features that work anywhere, '
        f'and {op} overpowered features that only ever run in your own worlds. '
        'This page is generated from the source code, so it always matches the client.',
        '',
        '| Badge | Where it runs |',
        '|---|---|',
        '| :material-earth: **Anywhere** | Single-player, your hosted worlds and servers. Fair, client-side only. |',
        '| :material-home: **Your worlds** | Single-player and worlds you host. Never on servers or Realms. |',
        '| :material-account: **Alone only** | Only in single-player with nobody else in the world. |',
        '| :material-gavel: **Server rules** | Anywhere, but on a server only if its rules allow it (see [Server rules](server-rules.md)). |',
        '',
        'See [Modes and fair play](modes.md) for how the client decides which mode you are in.',
        '',
        '## At a glance',
        '',
        '| Group | Features | Anywhere | Your worlds | Alone only | Server rules |',
        '|---|---:|---:|---:|---:|---:|',
    ]
    for cat, title, _ in CATEGORIES:
        fs = by_cat[cat]
        n = lambda sc: sum(1 for f in fs if f['scope'] == sc) or '–'
        lines.append(f'| [{title}](#{title.lower()}) | {len(fs)} | {n("QoL")} | {n("OpSelf")} | {n("OpSolo")} | {n("Restricted")} |')
    lines.append(f'| **Total** | **{total}** | | | | |')
    lines.append('')
    for cat, title, blurb in CATEGORIES:
        fs = sorted(by_cat[cat], key=lambda f: f['name'].lower())
        if not fs:
            continue
        lines += [f'## {title}', '', blurb, '', '| Feature | Runs | What it does | Key |', '|---|---|---|---|']
        for f in fs:
            extra = f" <small>({', '.join(f['flags'])})</small>" if f['flags'] else ''
            key = f"++{f['key'].lower().replace(' ', '-')}++" if f['key'] else ''
            lines.append(f"| **{md_escape(f['name'])}**{extra}<br><small>`{f['id']}`</small> | {SCOPES[f['scope']][0]} | {md_escape(f['desc'])} | {key} |")
        lines.append('')
        with_settings = [f for f in fs if f['settings']]
        if with_settings:
            lines.append(f'??? note "{title} settings"')
            lines.append('')
            for f in with_settings:
                names = '; '.join(md_escape(l) for _, _, l in f['settings'])
                lines.append(f"    - **{md_escape(f['name'])}**: {names}")
            lines.append('')
    return '\n'.join(lines).rstrip() + '\n'


def main():
    features = collect()
    page = render(features)
    if '--check' in sys.argv:
        current = open(OUT, encoding='utf-8').read() if os.path.exists(OUT) else ''
        if current != page:
            print('docs/using/features.md is out of date: run python tools/docs/gen_features.py')
            sys.exit(1)
        print(f'feature catalogue up to date ({len(features)} features)')
        return
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    open(OUT, 'w', encoding='utf-8', newline='\n').write(page)
    counts = {}
    for f in features:
        counts[f['cat']] = counts.get(f['cat'], 0) + 1
    print(f'{len(features)} features -> {os.path.relpath(OUT, ROOT)}', counts)


if __name__ == '__main__':
    main()
