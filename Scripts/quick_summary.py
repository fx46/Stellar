"""Summarise quick_ab.ps1 runs: per phase, each run's p50 per thread and the median of runs per side.

Usage: python Scripts/quick_summary.py <folder holding A1, B1, A2, ... each with frames.csv>
"""
import csv, os, sys, statistics

root = sys.argv[1]
cols = ('frame_ms', 'game_ms', 'render_ms', 'rhi_ms', 'gpu_ms')


def p50(v):
    v = sorted(v)
    return v[len(v) // 2] if v else float('nan')


runs = {}
settle = {}
for name in sorted(os.listdir(root)):
    path = os.path.join(root, name, 'frames.csv')
    if not os.path.exists(path):
        continue
    by = {}
    for r in csv.DictReader(open(path)):
        if r['phase'] in ('site', 'travel', 'far'):
            by.setdefault(r['phase'], []).append(r)
    runs[name] = {ph: {c: p50([float(x[c]) for x in rows]) for c in cols} for ph, rows in by.items()}
    rep = os.path.join(root, name, 'report.md')
    if os.path.exists(rep):
        for line in open(rep):
            if line.startswith('Terrain settled '):
                settle[name] = float(line.split()[2])

for ph in ('site', 'travel', 'far'):
    print(ph)
    for name, res in runs.items():
        if ph in res:
            print(f"  {name:4s} " + '  '.join(f"{c[:-3]} {res[ph][c]:5.2f}" for c in cols))
    for side in ('A', 'B'):
        vals = [res[ph] for n, res in runs.items() if n.startswith(side) and ph in res]
        if vals:
            print(f"  {side} median of runs: " + '  '.join(f"{c[:-3]} {statistics.median(v[c] for v in vals):5.2f}" for c in cols))

if settle:
    print('terrain settle after the flight (s)')
    for name in sorted(settle):
        print(f"  {name:4s} {settle[name]:5.2f}")
    for side in ('A', 'B'):
        v = [t for n, t in settle.items() if n.startswith(side)]
        if v:
            print(f"  {side} median of runs: {statistics.median(v):5.2f}")
