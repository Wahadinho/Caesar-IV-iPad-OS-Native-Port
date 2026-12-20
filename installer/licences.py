"""The licences of everything the installer carries that isn't ours, as one text: licences.py <mtld3d's Cargo.toml> <the Python packages' folder>
<innoextract's licence> <Boost's licence>."""
import glob, json, os, subprocess, sys
cargo = ['cargo', '+1.100']; toml, site, inno, boost = sys.argv[1:]
meta = json.loads(subprocess.check_output(cargo + ['metadata', '--format-version', '1', '--offline', '--filter-platform', 'aarch64-apple-darwin', '--manifest-path', toml]))
packages = {p['id']: p for p in meta['packages']}; nodes = {n['id']: n for n in meta['resolve']['nodes']}
todo = [p['id'] for p in meta['packages'] if p['name'] == 'd3d9' and not p['source']]; linked = set()      # what the library is linked from, not what built it
while todo:
    i = todo.pop()
    if i not in linked: linked.add(i); todo += [d['pkg'] for d in nodes[i]['deps'] if any(k['kind'] is None for k in d['dep_kinds'])]
def text(folder):      # MIT first, where there is a choice
    names = sorted((n for n in os.listdir(folder) if n.upper().startswith(('LICENSE', 'LICENCE', 'COPYING', 'NOTICE'))), key=lambda n: ('MIT' not in n.upper(), n))
    return open(os.path.join(folder, names[0]), errors='replace').read().strip() if names else None
MIT = next(text(os.path.dirname(p['manifest_path'])) for p in meta['packages'] if p['name'] == 'log')      # the bare text, for crates that name a licence but carry none
MIT = MIT[MIT.index('Permission is hereby granted'):]
parts = {}
def add(title, body): parts.setdefault(body, []).append(title)
add('mtld3d, https://github.com/athei/mtld3d', open('third_party/mtld3d/LICENSE').read().strip())
for f in ['LICENSE', 'NOTICE'] + sorted('LICENSES/' + n for n in os.listdir('third_party/pcrecomp/LICENSES')): add('pcrecomp, https://github.com/sp00nznet/pcrecomp: ' + f, open('third_party/pcrecomp/' + f, errors='replace').read().strip())
for n in ('capstone', 'pefile'): add(n, text(glob.glob(f'{site}/{n}-*.dist-info')[0]))
add('innoextract 1.9, https://constexpr.org/innoextract/', open(inno).read().strip()); add('Boost, https://www.boost.org (in innoextract)', open(boost).read().strip())
add('liblzma, https://tukaani.org/xz/ (in innoextract)', '0BSD: permission to use, copy, modify, and/or distribute this software for any purpose with or without fee is hereby granted.')
for p in sorted((packages[i] for i in linked), key=lambda p: p['name']):
    if not p['source']: continue
    own = text(os.path.dirname(p['manifest_path'])); assert own or 'MIT' in p['license'], (p['name'], p['license'])
    add(f"{p['name']} {p['version']}, {p['repository'] or 'crates.io'}", own or f"Licensed under {p['license']}, by the authors of {p['repository']}. The MIT licence:\n\n{MIT}")
add("Rust's standard library, https://www.rust-lang.org (MIT or Apache-2.0)", 'Copyright (c) The Rust Project Contributors\n\n' + MIT)
print("The installer carries these projects, each under its own licence. Caesar IV itself is not in it.\n")
print(('\n\n' + '=' * 80 + '\n').join('\n'.join(t) + '\n' + '-' * 80 + '\n' + b for b, t in parts.items()))
