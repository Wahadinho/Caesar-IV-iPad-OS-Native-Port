"""Stage the effects and write one compile job per effect per quality setting the engine can select."""
import itertools, os, re, shutil, sys
src, out = sys.argv[1], sys.argv[2]
os.makedirs(out + '/fx', exist_ok=True); os.makedirs(out + '/bin', exist_ok=True)
for f in os.listdir(src):
    if f.lower().endswith(('.fx', '.fxh')): shutil.copy(os.path.join(src, f), out + '/fx/' + f)
inc = {f.lower(): open(out + '/fx/' + f, encoding='latin-1').read() for f in os.listdir(out + '/fx')}
def uses(name, seen=None):
    seen = set() if seen is None else seen
    if name in seen or name not in inc: return set()
    seen.add(name); t = inc[name]
    r = set(re.findall(r'\bQ_[A-Z0-9_]+', t))
    for i in re.findall(r'#include\s+"([^"]+)"', t): r |= uses(i.lower(), seen)
    return r
# (shader version, shadow technique) and independent switches
# tex2DShadow only exists once a vendor path is chosen, so the engine always pairs ENABLE with NV or ATI
SHADOW = [{}] + [{'Q_SHADOW_ENABLE': 1, v: 1, **soft} for v in ('Q_SHADOW_NV', 'Q_SHADOW_ATI') for soft in ({}, {'Q_SHADOW_SOFT': 1})]
jobs = []
for f in sorted(os.listdir(out + '/fx')):
    if not f.lower().endswith('.fx'): continue
    u = uses(f.lower()); seen = set()
    for ver, sh, spec, refl in itertools.product((1, 2, 3), SHADOW, (0, 1), (0, 1)):
        d = {'Q_SHADER_VERSION': ver, 'Q_SPECULAR': spec, 'Q_WATER_REFLECT_SCENE': refl, 'Q_SHADOW_ENABLE': 0, **sh}
        d = {k: v for k, v in d.items() if k in u}; key = tuple(sorted(d.items()))
        if key in seen: continue
        seen.add(key); tag = '_'.join(f'{k[2:]}{v}' for k, v in key) or 'base'
        jobs.append(f'fx\\{f}|bin\\{f[:-3]}__{tag}.fxo|' + ';'.join(f'{k}={v}' for k, v in key))
open(out + '/jobs.txt', 'w', newline='\n').write('\n'.join(jobs) + '\n')
print(len(jobs), 'jobs', len({j.split('|')[0] for j in jobs}), 'effects')
