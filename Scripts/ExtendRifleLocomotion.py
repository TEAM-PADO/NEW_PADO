"""Extend the native rifle bank to every remaining database whose rows all have pack variants.

ApplyRifleLocomotion.run() converted the ground databases. In rifle mode the remaining
Jump/Land/FromTraversal databases still played unarmed clips, so a Hold overlay had to switch
on and off around them. This reuses the ground steps for those databases, tags them WeaponBody
and points the rifle LOD choosers at them. Progress files: Saved/RifleLocomotionMigration/Extension.
Call plan(), bake(), build_data(), timing(), finish() in order, one editor Python call each.
"""
import importlib.util
import json
import math
import shutil
from pathlib import Path
import unreal

ROOT = Path(unreal.Paths.project_dir()).resolve()
_spec = importlib.util.spec_from_file_location('rifle_ground', str(ROOT/'Scripts/ApplyRifleLocomotion.py'))
ground = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(ground)
MAIN = ground.REPORT
EXT = MAIN/'Extension'
# The ground steps read and write their progress files under REPORT.
ground.REPORT = EXT
LOWER = ['pelvis', 'thigh_l', 'calf_l', 'foot_l', 'thigh_r', 'calf_r', 'foot_r']
FRAME = 1/30.


def _angle(a, b):
    return math.degrees(2*math.acos(min(1., abs(a.x*b.x + a.y*b.y + a.z*b.z + a.w*b.w))))


def _phase_cost(rifle, neutral, frames):
    total, count = 0., 0
    for i in range(0, int(rifle.get_play_length()*30)+1, 3):
        t = i*FRAME
        if not 0. <= t+frames*FRAME <= neutral.get_play_length():
            continue
        a = unreal.AnimationLibrary.get_bone_poses_for_time(rifle, LOWER, t, False)
        b = unreal.AnimationLibrary.get_bone_poses_for_time(neutral, LOWER, t+frames*FRAME, False)
        total += sum(_angle(x.rotation, y.rotation) for x, y in zip(a, b))
        count += len(LOWER)
    return total/max(count, 1)


def _read(folder, name='Plan'):
    return json.loads((folder/(name+'.json')).read_text(encoding='utf-8'))


def plan():
    """Choose the not-yet-converted databases whose rows all have a pack variant."""
    EXT.mkdir(parents=True, exist_ok=True)
    assert not (EXT/'Applied.json').exists(), 'Already applied'
    main = _read(MAIN)
    reg = unreal.AssetRegistryHelpers.get_asset_registry()
    reg.scan_paths_synchronous([ground.SOURCE_ROOT], True)
    variants = {str(a.asset_name).removesuffix('_Rifle'): str(a.package_name)
                for a in reg.get_assets_by_path(ground.SOURCE_ROOT, recursive=True)
                if str(a.asset_class_path.asset_name) == 'AnimSequence'}
    legacy = json.loads((ROOT/'Saved/MetaHumanNativeMigration/Applied.json').read_text(encoding='utf-8'))['mapping']
    original = {native: uefn for uefn, native in legacy.items()}
    aliases = json.loads((MAIN/'BranchInMapping.json').read_text(encoding='utf-8'))
    databases, native_to_source, skipped = [], {}, []
    for p in main['unchanged_databases']:
        assets = list(unreal.PDAnimationAuthoringLibrary.get_database_animation_assets(ground.load(p)))
        if not assets or not all(isinstance(a, unreal.AnimSequence) and a.get_name() in variants for a in assets):
            skipped.append(p)
            continue
        databases.append(p)
        for a in assets:
            native_to_source[ground.path(a)] = variants[a.get_name()]
    assert databases, 'No remaining database is fully covered'
    rows = []
    for native, source in sorted(native_to_source.items()):
        rifle, neutral = ground.load(source), ground.load(original[native])
        assert not rifle.get_editor_property('ref_pose_seq'), 'Unexpected additive dependency: '+source
        costs = {k: _phase_cost(rifle, neutral, k) for k in range(-4, 5)}
        best = min(costs, key=costs.get)
        # timing_steps() applies the pack's one-frame trim; a different phase needs its own offset.
        assert best == 1 and costs[1] < .01, (source, best, costs[best])
        for event in unreal.AnimationLibrary.get_animation_notify_events(neutral):
            state = event.notify_state_class
            if isinstance(state, unreal.AnimNotifyState_PoseSearchBranchIn) and state.get_editor_property('database'):
                assert ground.path(state.get_editor_property('database')) in aliases, (original[native], 'Branch In outside the rifle bank')
        target = ground.DEST+'/Sequences/'+source.removeprefix(ground.SOURCE_ROOT)
        rows.append({'source': source, 'neutral': original[native], 'target': target,
                     'costs': {str(k): v for k, v in costs.items()}})
    data_map = {p: ground.DEST+'/Data/'+p.removeprefix(ground.DATA+'/') for p in databases}
    result = {'databases': databases, 'unchanged_databases': skipped, 'native_to_source': native_to_source,
              'source_to_target': {r['source']: r['target'] for r in rows}, 'data_map': data_map,
              'distance_scale': main['distance_scale']}
    ground.write('Plan', result)
    ground.write('SourcePhaseAll', {'rows': rows, 'done': True})
    # Branch In mapping is written by isolate_branch_in_databases(), after timing, as in the ground run.
    shutil.copyfile(MAIN/'ProtectedAssetsBefore.json', EXT/'ProtectedAssetsBefore.json')
    print('RIFLE_EXTENSION_PLAN', len(rows), 'sequences;', len(databases), 'databases;', len(skipped), 'left unchanged')
    return result


def bake():
    ground.bake(_read(EXT))


def build_data():
    """Remap the baked clips, duplicate and tag the databases, then point the rifle choosers at them."""
    main, new = _read(MAIN), _read(EXT)
    source_mesh = ground.load('/Game/PADO/GASP/Characters/UEFN_Mannequin/Meshes/SKM_UEFN_Mannequin')
    clips = {ground.load(p): ground.load(q) for p, q in new['source_to_target'].items()}
    clips[source_mesh] = ground.load('/Game/PADO/MHC/Echo/Body/SKM_MHC_Echo_BodyMesh')
    for target in new['source_to_target'].values():
        clip = ground.load(target)
        assert unreal.PDAnimationAuthoringLibrary.remap_asset_references(clip, clips) >= 0, target
        ground.save(clip)
    replacements = {ground.load(p): ground.load(q) for p, q in main['data_map'].items()}
    databases = {}
    for old, new_path in new['data_map'].items():
        databases[ground.load(old)] = ground.duplicate(old, new_path)
    replacements.update(databases)
    replacements.update({ground.load(n): ground.load(new['source_to_target'][s]) for n, s in new['native_to_source'].items()})
    tag = unreal.TPSAnimInstance.get_weapon_body_database_tag()
    for database in databases.values():
        assert unreal.PDAnimationAuthoringLibrary.remap_asset_references(database, replacements) >= 0
        tags = list(database.get_editor_property('tags'))
        if tag not in tags:
            database.set_editor_property('tags', tags+[tag])
        actual = list(unreal.PDAnimationAuthoringLibrary.get_database_animation_assets(database))
        assert actual and all(ground.path(a).startswith(ground.DEST+'/Sequences/') for a in actual), ground.path(database)
        ground.save(database)
    references = point_bank_at_databases()
    assert references, 'No rifle chooser referenced the converted databases'
    ground.write('Data', {'databases': list(new['data_map'].values()), 'bank_references': references})


def point_bank_at_databases():
    """The rifle bank's choosers and normalization sets list databases; swap in the converted ones."""
    main, new = _read(MAIN), _read(EXT)
    databases = {ground.load(old): ground.load(p) for old, p in new['data_map'].items()}
    references = []
    for original in main['choosers']+main['normalization_sets']:
        bank_asset = ground.load(main['data_map'][original])
        count = unreal.PDAnimationAuthoringLibrary.remap_asset_references(bank_asset, databases)
        assert count >= 0, original
        if count:
            ground.save(bank_asset)
            references.append({'asset': ground.path(bank_asset), 'references': count})
    return references


PROTECTED_GRAPHS = ['UEFN_AO_Rifle', 'RifleCarryIdle', 'RiflePose', 'UpperBodyPose', 'PistolPose', 'SniperPose', 'Shotgun']


def connect():
    """Drive both Hold layers by the database tag; the weapon pose graphs stay as they are."""
    bp = ground.load(ground.PLAYER)
    before = {name: ground.graph(name) for name in PROTECTED_GRAPHS}
    ground.write('HoldGraphBefore', {'AnimGraph': ground.graph('AnimGraph'), **before})
    changes = unreal.TPSPortAnimationLibrary.configure_weapon_body_hold(bp)
    assert changes is not None, 'Hold weight could not be authored'
    bindings = unreal.TPSPortAnimationLibrary.repair_animation_node_bindings(bp)
    result = json.loads(unreal.CURemoteLibrary.compile_blueprint(ground.PLAYER))
    assert result.get('success') and result.get('error_count', 0) == 0, result
    after = {name: ground.graph(name) for name in PROTECTED_GRAPHS}
    changed = [n for n in PROTECTED_GRAPHS if ground.stable_graph(after[n]) != ground.stable_graph(before[n])]
    assert not changed, 'Weapon pose graph changed: '+str(changed)
    ground.save(bp)
    ground.write('HoldApplied', {'changes': list(changes), 'binding_changes': list(bindings[1]), 'compile': result,
                                 'unchanged_graphs': PROTECTED_GRAPHS, 'after': ground.graph('AnimGraph')})
    print('RIFLE_HOLD_CONNECTED', list(changes))


def timing():
    for _ in ground.timing_steps(_read(EXT)):
        pass


def finish():
    """Branch In registration, indexes, settings and per-clip validation of the added clips."""
    main, new = _read(MAIN), _read(EXT)
    complete = {'data_map': {**main['data_map'], **new['data_map']},
                'native_to_source': {**main['native_to_source'], **new['native_to_source']},
                'source_to_target': {**main['source_to_target'], **new['source_to_target']}}
    ground.isolate_branch_in_databases(new, complete)
    ground.validate(new)
    covered = set(main['databases']) | set(new['databases'])
    ground.write('Applied', {'success': True, 'sequences': len(new['source_to_target']), 'databases': len(new['databases']),
                             'rifle_databases_total': len(covered), 'unchanged_databases': new['unchanged_databases']})
    print('RIFLE_EXTENSION_APPLIED', len(new['source_to_target']), 'sequences;', len(covered), 'rifle databases')
