"""Retain floor-area visual and regression evidence; Python standard library only."""
from pathlib import Path
from collections import Counter
import argparse, gzip, hashlib, shutil

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--root', type=Path, default=Path(__file__).resolve().parents[1])
parser.add_argument('--floor-run', type=Path, default=Path('Saved/FloorAreas/release'))
parser.add_argument('--regression', type=Path, default=Path('Saved/FloorAreas/final/regression'))
parser.add_argument('--out', type=Path, default=Path('Docs/floor_areas'))
args = parser.parse_args()
root = args.root.resolve()
def absolute(p): return p if p.is_absolute() else root / p
floor, regression, out = map(absolute, (args.floor_run, args.regression, args.out))
out.mkdir(parents=True, exist_ok=True)
hashes, raw = [], []
def retain(path):
    data = path.read_bytes()
    hashes.append(f'{hashlib.sha256(data).hexdigest()}  {path.relative_to(root).as_posix()}')
    return data.decode('utf-8-sig')

tests = retain(floor / 'tests.log')
assert 'Result={Fail' not in tests and 'Automation Test Queue Empty 59 tests performed' in tests
results = [line.split('Test Completed. ', 1)[1] for line in tests.splitlines() if 'Test Completed. ' in line]
assert len(results) == 59 and all('Result={Success}' in line for line in results)
(out / 'tests.txt').write_text('\n'.join(results) + '\n', encoding='utf-8')
raw += ['=== Full automation suite ===', '\n'.join(results)]
checks = ['# Floor-area checks — 2026-11-16', '', 'Both Win64 Development targets build; 59/59 automated tests pass. No new performance timings are claimed.', '']
summary = []
def scene(path, expected=None):
    log = retain(path)
    assert 'TRIAL FAIL:' not in log and 'Automation finished (' in log, str(path)
    assert 'Failed to compile Material' not in log, str(path)
    passes = [line.split('TRIAL PASS: ', 1)[1].rstrip() for line in log.splitlines() if 'TRIAL PASS: ' in line]
    assert passes and (expected is None or len(passes) == expected), (path, len(passes))
    summary.append((path.parent.name, len(passes)))
    checks.extend([f'## {path.parent.name}: {len(passes)} checks passed', '', f'Scratch log: `{path.relative_to(root).as_posix()}`.', ''])
    checks.extend(f'- {text}' + (f' (×{count})' if count > 1 else '') for text, count in Counter(passes).items())
    checks.append('')
    raw.extend([f'=== {path.relative_to(root).as_posix()} ===', '\n'.join(line for line in log.splitlines() if 'TRIAL PASS:' in line or 'TRIAL FAIL:' in line or 'Automation finished (' in line)])
for size in (1600, 960): scene(floor / f'floor-{size}' / 'game.log')
expected = {'workshop-1600': 40, 'workshop-960': 40, 'yard-full': 27, 'yard-compact': 27, 'frontier': 25, 'industrial': 22}
logs = {p.parent.name: p for p in regression.rglob('game.log')}
assert set(logs) == set(expected), logs.keys()
for name, count in expected.items(): scene(logs[name], count)
for source, target in [
    ('floor-1600/floor_01_preview.png', 'preview.png'),
    ('floor-1600/floor_02_workshop.png', 'workshop.png'),
    ('floor-1600/floor_04_worksite.png', 'worksite.png'),
    ('floor-1600/floor_05_scale.png', 'scale.png'),
    ('floor-960/floor_03_budget.png', 'budget_compact.png'),
    ('floor-960/floor_04_worksite.png', 'worksite_compact.png'),
]:
    path = floor / source
    hashes.append(f'{hashlib.sha256(path.read_bytes()).hexdigest()}  {path.relative_to(root).as_posix()}')
    shutil.copyfile(path, out / target)
(out / 'checks.md').write_text('\n'.join(checks), encoding='utf-8')
for path in sorted((root / 'Source/Stellar').rglob('*')):
    if path.suffix in ('.cpp', '.h'): hashes.append(f'{hashlib.sha256(path.read_bytes()).hexdigest()}  {path.relative_to(root).as_posix()}')
for name in ('verify_floors.ps1', 'summarize_floors.py'):
    path = root / 'Scripts' / name
    hashes.append(f'{hashlib.sha256(path.read_bytes()).hexdigest()}  {path.relative_to(root).as_posix()}')
(out / 'source_hashes.txt').write_text('\n'.join(hashes) + '\n', encoding='utf-8')
with gzip.open(out / 'verification_logs.txt.gz', 'wt', encoding='utf-8') as f: f.write('\n'.join(raw))
print('\n'.join(f'{name}: {count} passed' for name, count in summary))
