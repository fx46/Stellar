"""Summarize the same-binary legacy/baked robot-body render matrix; Python standard library only."""
from pathlib import Path
import argparse,csv,gzip,hashlib,io,statistics,re

parser=argparse.ArgumentParser(description=__doc__)
parser.add_argument('--root',type=Path,default=Path(__file__).resolve().parents[1])
parser.add_argument('--out',type=Path,default=Path('Saved/WorkshopSlice/summary'))
parser.add_argument('--labels',nargs='+',default=['body-old-1','body-new-1','body-new-2','body-old-2'])
args=parser.parse_args()
root=args.root.resolve();out=args.out if args.out.is_absolute() else root/args.out
out.mkdir(parents=True,exist_ok=True)

def read(path):
    with path.open(encoding='utf-8-sig',newline='') as f:return list(csv.DictReader(f))
def percentile(values,q):
    values=sorted(values)
    return values[min(len(values)-1,int(len(values)*q))]

columns=['run','body','robots','phase','frames','wall_p50_ms','wall_p95_ms','wall_max_ms','gpu_p50_ms','gpu_p95_ms','game_p50_ms','render_p50_ms','rhi_p50_ms','pose_p50_ms','pose_p95_ms','draw_calls_p50','process_physical_mib','process_virtual_mib','robot_components']
summary=io.StringIO(newline='');writer=csv.writer(summary,lineterminator='\n');writer.writerow(columns)
raw=io.StringIO(newline='');rw=csv.writer(raw,lineterminator='\n')
rw.writerow(['run','body','robots','source','phase','wall_ms','game_ms','render_ms','rhi_ms','gpu_ms','presentation_ms','ground_queries','draw_calls'])
records=[];hashes=[];checks=['# Body benchmark checks','','Same binary; old/new/new/old, cache enabled, native 100% screen percentage, 1600 × 900 output.','']
for label in args.labels:
    assert '-old-' in label or '-new-' in label
    body='old' if '-old-' in label else 'new'
    cpu=(root/'Saved/FleetScaling'/label/'cpu.log').read_text(encoding='utf-8-sig')
    assert 'Result={Fail' not in cpu and 'Automation Test Queue Empty 1 tests performed' in cpu
    for count in [100,500]:
        folder=root/'Saved/FleetScaling'/label/f'presentation-{count}-render'
        log=(folder/'game.log').read_text(encoding='utf-8-sig')
        assert 'TRIAL FAIL:' not in log and 'Automation finished (' in log,(label,count)
        assert re.search(r'r\.ScreenPercentage\s*=\s*"100"',log),(label,'native screen percentage confirmation missing')
        assert 'Failed to compile Material' not in log
        passes=[line.split('TRIAL PASS: ',1)[1].rstrip() for line in log.splitlines() if 'TRIAL PASS: ' in line]
        assert len(passes)==10,(label,count,len(passes))
        idle=[int(v) for v in (folder/'gpu-before-samples.txt').read_text(encoding='utf-8-sig').split()]
        assert len(idle)>=3 and max(idle[-3:])<=5
        checks += [f'## {label}, {count}: 10/10','',f'Prelaunch readings: {idle}. Scratch: `{folder.relative_to(root).as_posix()}`.','']+['- '+p for p in passes]+['']
        frames=read(folder/'frames.csv');scopes=read(folder/'presentation.csv');resources=read(folder/'resources.csv')
        for row in frames:
            rw.writerow([label,body,count,'frames',row['view'],row['wall_ms'],'','','',row['gpu_ms'],'','',''])
        for row in scopes:
            rw.writerow([label,body,count,'scope',row['phase'],'',row['game_ms'],row['render_ms'],row['rhi_ms'],row['gpu_ms'],row['presentation_ms'],row['ground_queries'],row['draw_calls']])
        for name in ['frames.csv','presentation.csv','resources.csv','gpu-before-samples.txt','idle.png','moving.png','network_moving.png']:
            source=folder/name;hashes.append(f'{hashlib.sha256(source.read_bytes()).hexdigest()}  {source.relative_to(root).as_posix()}')
        for phase in ['idle','moving','network_moving']:
            fs=[r for r in frames if r['view']==phase];ss=[r for r in scopes if r['phase']==phase]
            mem=next(r for r in resources if r['phase']==phase)
            expected=count*(11 if body=='old' else 6)
            assert int(mem['robot_components'])==expected,(label,count,phase,mem['robot_components'],expected)
            assert len(fs)>10 and len(ss)>10
            values=[label,body,count,phase,len(fs)]
            for key,source,quantiles in [('wall_ms',fs,[.5,.95,1.]),('gpu_ms',fs,[.5,.95]),('game_ms',ss,[.5]),('render_ms',ss,[.5]),('rhi_ms',ss,[.5]),('presentation_ms',ss,[.5,.95]),('draw_calls',ss,[.5])]:
                series=[float(r[key]) for r in source if key!='gpu_ms' or float(r[key])>0]
                assert series
                values += [f'{percentile(series,q):.6f}' for q in quantiles]
            values += [mem['process_physical_mib'],mem['process_virtual_mib'],expected]
            writer.writerow(values);records.append(dict(zip(columns,values)))
(out/'summary.csv').write_text(summary.getvalue(),encoding='utf-8')
(out/'samples.csv.gz').write_bytes(gzip.compress(raw.getvalue().encode(),mtime=0))
(out/'source_hashes.txt').write_text('\n'.join(hashes)+'\n',encoding='utf-8')
(out/'benchmark_checks.md').write_text('\n'.join(checks),encoding='utf-8')
table=[]
for count in [100,500]:
    for phase in ['idle','moving','network_moving']:
        medians=[]
        for body in ['old','new']:
            selected=[r for r in records if r['robots']==count and r['phase']==phase and r['body']==body]
            medians.append({k:statistics.median(float(r[k]) for r in selected) for k in columns[5:]})
        a,b=medians
        table.append(f"| {count} | {phase} | {a['wall_p50_ms']:.2f} / {a['wall_p95_ms']:.2f} → {b['wall_p50_ms']:.2f} / {b['wall_p95_ms']:.2f} | {a['gpu_p50_ms']:.2f} → {b['gpu_p50_ms']:.2f} | {a['pose_p50_ms']:.2f} → {b['pose_p50_ms']:.2f} | {a['draw_calls_p50']:.0f} → {b['draw_calls_p50']:.0f} |")
(out/'table.md').write_text('\n'.join(table)+'\n',encoding='utf-8')
print(f'Validated {len(records)} phase records; evidence written to {out}')
