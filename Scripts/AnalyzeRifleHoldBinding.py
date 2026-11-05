"""Compare the rendered local arm rotations to the actual playing clip and old Hold pose."""
import json
import math
from pathlib import Path
import unreal

ROOT = Path(unreal.Paths.project_dir()).resolve()
OUT = ROOT/'Saved/RifleLocomotionMigration/BindingRepair/Runtime'
BONES = ['upperarm_l', 'lowerarm_l', 'upperarm_r', 'lowerarm_r']


def angle(a, b):
    dot = abs(sum(x*y for x,y in zip(a,b)))
    return math.degrees(2*math.acos(min(1., dot)))


def analyze():
    rows = [json.loads(line) for line in (OUT/'Samples.jsonl').read_text(encoding='utf-8').splitlines()]
    runtime = json.loads((OUT/'Result.json').read_text(encoding='utf-8'))
    inputs = [json.loads(line) for line in (Path(runtime['recording'])/'Samples.jsonl').read_text(encoding='utf-8').splitlines()]
    # Frame overruns extend actual stages. Use the recorder's observed case, not nominal duration sums.
    for row in rows:
        if row['phase'] == 'ground': row['case'] = min(inputs, key=lambda r:abs(r['t']-row['t']))['case']
    old = unreal.load_asset('/Game/PADO/Player/Anims/MHC/Weapons/Rifle/Jog/MHC_MF_Rifle_Jog_Fwd')
    old_poses = unreal.AnimationLibrary.get_bone_poses_for_time(old, BONES, 0., False)
    old_q = {b:[p.rotation.x,p.rotation.y,p.rotation.z,p.rotation.w] for b,p in zip(BONES,old_poses)}
    clips = {}
    stable = {}
    comparisons = []
    for row in rows:
        for peer in row['peers']:
            mm = next((v for v in peer['inputs'].values() if 'asset_time' in v), {})
            asset = mm.get('asset', '')
            key = peer['pawn']
            if stable.get(key, [None])[0] != asset:
                stable[key] = [asset, row['t']]
            if (row['t']-stable[key][1] < .75 or mm.get('mirrored') or peer['hold_weight'] > .001
                or peer['aim_weight'] > .001 or peer['falling'] or '/RifleLocomotion/' not in asset):
                continue
            if asset not in clips: clips[asset] = unreal.load_asset(asset)
            clip = clips[asset]
            poses = unreal.AnimationLibrary.get_bone_poses_for_time(clip, BONES, mm['asset_time'], False)
            reference = {b:[p.rotation.x,p.rotation.y,p.rotation.z,p.rotation.w] for b,p in zip(BONES,poses)}
            new_error = {b:angle(peer['local_rotations'][b],reference[b]) for b in BONES}
            old_error = {b:angle(peer['local_rotations'][b],old_q[b]) for b in BONES}
            comparisons.append({'t':row['t'], 'case':row['case'], 'pawn':key, 'clip':asset,
                'asset_time':mm['asset_time'], 'new_error_deg':new_error,'old_hold_error_deg':old_error})
    summary = {}
    for case in sorted({r['case'] for r in comparisons}):
        group = [r for r in comparisons if r['case'] == case]
        summary[case] = {'samples':len(group),
            'new_max_deg':max(max(r['new_error_deg'].values()) for r in group),
            'new_mean_deg':sum(sum(r['new_error_deg'].values())/len(BONES) for r in group)/len(group),
            'old_mean_deg':sum(sum(r['old_hold_error_deg'].values())/len(BONES) for r in group)/len(group)}
    report = {'settle_seconds':.75, 'bones':BONES, 'samples':len(comparisons), 'cases':summary, 'rows':comparisons,
        'comparison': 'Actual playing clip at its runtime asset time versus rendered local bones after post-process; mirrored/transition samples excluded.'}
    (OUT/'RenderedPoseComparison.json').write_text(json.dumps(report,indent=2),encoding='utf-8')
    print(json.dumps({'samples':len(comparisons),'cases':summary}))
