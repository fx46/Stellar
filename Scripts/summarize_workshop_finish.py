"""Retain close-fleet timings, visual comparisons and network-edit verification."""
from pathlib import Path
from collections import Counter
import argparse, csv, gzip, hashlib, io, shutil, statistics

parser=argparse.ArgumentParser(description=__doc__)
parser.add_argument('--root',type=Path,default=Path(__file__).resolve().parents[1])
parser.add_argument('--verify',type=Path,default=Path('Saved/WorkshopFinish/final'))
parser.add_argument('--out',type=Path,default=Path('Docs/workshop_finish'))
args=parser.parse_args();root=args.root.resolve()
verify=args.verify if args.verify.is_absolute() else root/args.verify
out=args.out if args.out.is_absolute() else root/args.out
out.mkdir(parents=True,exist_ok=True)
hashes=[];raw=[];summaries=[];proof=[]
def read(path):
    data=path.read_bytes();hashes.append(f'{hashlib.sha256(data).hexdigest()}  {path.relative_to(root).as_posix()}')
    return data.decode('utf-8-sig')
def rows(path):return list(csv.DictReader(io.StringIO(read(path))))
def percentile(values,q):
    v=sorted(values);return v[min(len(v)-1,int(len(v)*q))] if v else 0.
labels=['wheels-old-1','wheels-new-1','wheels-new-2','wheels-old-2','surfaces-final']
for label in labels:
    for count in (20,50):
        folder=root/'Saved/CloseFleet'/label/str(count)
        log=read(folder/'game.log')
        assert 'TRIAL FAIL:' not in log and 'Failed to compile Material' not in log and 'Automation finished (' in log,(label,count)
        idle=[int(n) for n in read(folder/'gpu-before.txt').split()]
        assert len(idle)>=3 and max(idle[-3:])<=5,(label,count,idle)
        assert 'r.ScreenPercentage = "100"' in log
        frames,scopes,resources=rows(folder/'frames.csv'),rows(folder/'presentation.csv'),rows(folder/'resources.csv')
        assert all(int(r['robot_components'])==count*6 for r in resources)
        for phase in ('idle','moving','network_moving'):
            fs=[r for r in frames if r['view']==phase];ss=[r for r in scopes if r['phase']==phase]
            assert len(fs)>60 and len(ss)>60
            animated=[r for r in ss if int(r['wheel_instances'])==count*8]
            assert phase=='idle' or len(animated)>60
            record={'run':label,'robots':count,'phase':phase,'frames':len(fs)}
            for key,data in [('wall_ms',fs),('gpu_ms',fs),('presentation_ms',ss),('wheel_ms',animated if phase!='idle' else ss)]:
                for q in (.5,.95):
                    record[f'{key}_{int(q*100)}']=percentile([float(r[key]) for r in data],q)
            record['wall_max_ms']=max(float(r['wall_ms']) for r in fs)
            record['draw_calls_50']=percentile([float(r['draw_calls']) for r in ss],.5)
            record['animated_fraction']=len(animated)/len(ss)
            record.update(next(r for r in resources if r['phase']==phase))
            summaries.append(record)
            raw.extend(dict(run=label,robots=count,source='frame',**r) for r in fs)
            raw.extend(dict(run=label,robots=count,source='scope',**r) for r in ss)
        passes=[line.split('TRIAL PASS: ',1)[1].rstrip() for line in log.splitlines() if 'TRIAL PASS: ' in line]
        proof.extend([f'## {label}, {count}: {len(passes)} live checks','',f'Prelaunch GPU samples: {idle}.','']+['- '+s for s in passes]+[''])
with (out/'summary.csv').open('w',newline='',encoding='utf-8') as f:
    writer=csv.DictWriter(f,fieldnames=list(summaries[0]));writer.writeheader();writer.writerows(summaries)
columns=sorted({k for r in raw for k in r})
with gzip.open(out/'samples.csv.gz','wt',newline='',encoding='utf-8') as f:
    writer=csv.DictWriter(f,fieldnames=columns);writer.writeheader();writer.writerows(raw)
performance=['# Walking-distance fleet measurements','','Old → new wheel updates, with identical original materials and the same binary. Medians of two per-run percentiles; wheel scope includes only samples with every nearby wheel animated. Frame/GPU times overlap CPU scopes and must not be added.','',
             '| Robots | Phase | Wheel CPU p50 ms | Presentation CPU p50 ms | Frame p50 / p95 ms | GPU p50 ms |',
             '|---|---|---:|---:|---:|---:|']
for count in (20,50):
    for phase in ('moving','network_moving'):
        def aggregate(style,key):
            return statistics.median(float(r[key]) for r in summaries if r['robots']==count and r['phase']==phase and r['run'].startswith('wheels-'+style))
        def pair(key):return f'{aggregate("old",key):.3f} → {aggregate("new",key):.3f}'
        performance.append(f'| {count} | {phase} | {pair("wheel_ms_50")} | {pair("presentation_ms_50")} | {aggregate("old","wall_ms_50"):.2f} / {aggregate("old","wall_ms_95"):.2f} → {aggregate("new","wall_ms_50"):.2f} / {aggregate("new","wall_ms_95"):.2f} | {pair("gpu_ms_50")} |')
performance+=['','Final materials, one additional run at each population; current budget observation, not an isolated before/after art comparison.','',
              '| Robots | Phase | Frame p50 / p95 ms | GPU p50 ms |','|---|---|---:|---:|']
for r in summaries:
    if r['run']=='surfaces-final':performance.append(f'| {r["robots"]} | {r["phase"]} | {r["wall_ms_50"]:.2f} / {r["wall_ms_95"]:.2f} | {r["gpu_ms_50"]:.2f} |')
(out/'performance.md').write_text('\n'.join(performance)+'\n',encoding='utf-8')
tests=read(verify/'tests.log')
assert 'Result={Fail' not in tests and 'Automation Test Queue Empty 60 tests performed' in tests
test_lines=[line.split('Test Completed. ',1)[1] for line in tests.splitlines() if 'Test Completed. ' in line]
assert len(test_lines)==60
(out/'tests.txt').write_text('\n'.join(test_lines)+'\n',encoding='utf-8')
checks=['# Workshop finish checks — 2026-11-16','','Both Win64 Development targets build; 60 automated tests pass.','']
expected={'editing-1600':16,'editing-960':16,'floor-1600':114,'floor-960':114,'workshop-1600':40,'workshop-960':40,'yard-full':27,'yard-compact':27,'frontier':25,'industrial':22}
logs={p.parent.name:p for p in verify.rglob('game.log')}
assert set(logs)==set(expected),logs.keys()
events=[]
for name,count in expected.items():
    log=read(logs[name]);assert 'TRIAL FAIL:' not in log and 'Failed to compile Material' not in log and 'Automation finished (' in log,name
    passes=[line.split('TRIAL PASS: ',1)[1].rstrip() for line in log.splitlines() if 'TRIAL PASS: ' in line]
    assert len(passes)==count,(name,len(passes))
    checks.extend([f'## {name}: {count} passed','']+[f'- {text}'+(f' (×{n})' if n>1 else '') for text,n in Counter(passes).items()]+[''])
    events.extend([f'=== {name} ===']+[line for line in log.splitlines() if 'TRIAL PASS:' in line or 'Automation finished (' in line])
    print(f'{name}: {count} passed')
checks.extend(proof)
(out/'checks.md').write_text('\n'.join(checks),encoding='utf-8')
with gzip.open(out/'verification_events.txt.gz','wt',encoding='utf-8') as f:f.write('\n'.join(events))
for src,dst in [
    (verify/'floors/floor-1600/floor_02_workshop.png','workshop.png'),
    (verify/'floors/floor-1600/floor_05_scale.png','robot.png'),
    (verify/'floors/floor-1600/floor_04_worksite.png','worksite.png'),
    (verify/'editing-1600/edit_01_branch.png','branch.png'),
    (verify/'editing-960/edit_03_blocked.png','ramp_compact.png'),
    (root/'Saved/CloseFleet/surfaces-final/50/network_moving.png','nearby_50.png'),
]:
    hashes.append(f'{hashlib.sha256(src.read_bytes()).hexdigest()}  {src.relative_to(root).as_posix()}')
    shutil.copyfile(src,out/dst)
inputs=read(root/'Saved/CloseFleet/benchmark-inputs.txt')
(out/'wheel_comparison_inputs.txt').write_text(inputs.replace('\r','').strip()+'\n',encoding='utf-8')
for folder,suffixes in [('Source/Stellar',('.h','.cpp')),('Scripts',('.ps1','.py')),('Content/Visual',('.uasset',))]:
    for path in sorted((root/folder).rglob('*')):
        if path.suffix in suffixes:hashes.append(f'{hashlib.sha256(path.read_bytes()).hexdigest()}  {path.relative_to(root).as_posix()}')
(out/'source_hashes.txt').write_text('\n'.join(hashes)+'\n',encoding='utf-8')
