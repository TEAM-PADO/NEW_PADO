"""Add the reviewed GaspFix ground locomotion set to the native MetaHuman player.

Authors ground-motion assets, search data and the chooser. The databases are tagged WeaponBody,
so the Hold layers leave the clips' own arms; ADS clips and its state graph are protected.
ExtendRifleLocomotion.py adds the remaining jump/land databases with the same steps.
Run run() in an editor Python commandlet after building PADOEditor.
"""
import hashlib
import importlib.util
import json
import math
import re
import traceback
from pathlib import Path
import unreal

ROOT = Path(unreal.Paths.project_dir()).resolve()
REPORT = ROOT/'Saved/RifleLocomotionMigration'
DEST = '/Game/PADO/Player/Anims/MHC/RifleLocomotion'
BASE = '/Game/PADO/Player/Anims/MHC/GASP/Characters/MHC_Mannequin/Animations'
DATA = BASE+'/MotionMatchingData'
TOP = DATA+'/CHT_PoseSearchDatabases'
PLAYER = '/Game/PADO/Player/ABP_PADOPlayer'
SOURCE_ROOT = '/Game/PADO/Player/Anims/GaspFix/_FixedRifle/'
SKELETON = '/Game/PADO/Player/Anims/MHC/SKEL_PADOPlayer'
# Held poses whose non-aim motion is this set; their aim poses stay per weapon.
RIFLE_SET_POSES = ['AssaultRifle', 'Shotgun', 'SniperRifle']


def write(name, value):
    (REPORT/(name+'.json')).write_text(json.dumps(value, ensure_ascii=False, indent=2), encoding='utf-8')


def load(path):
    value = unreal.load_asset(path)
    assert value, 'Missing asset: '+path
    return value


def path(value):
    return value.get_path_name().split('.')[0] if value else None


def export(value, names=None):
    return json.loads(unreal.PADOAnimationMigrationLibrary.export_authored_properties(value, names or [], False))


def raw(value, names):
    return {p['name']: p['value'] for p in export(value, names)['object']['properties']}


def save(value):
    assert unreal.EditorAssetLibrary.save_loaded_asset(value, False), path(value)


def duplicate(source, target):
    if unreal.EditorAssetLibrary.does_asset_exist(target):
        return load(target)
    result = unreal.EditorAssetLibrary.duplicate_asset(source, target)
    assert result, (source, target)
    return result


def dependencies(reg, package):
    return [str(p) for p in reg.get_dependencies(package, unreal.AssetRegistryDependencyOptions(
        include_hard_package_references=True, include_soft_package_references=True)) or []]


def graph(name):
    value = json.loads(unreal.CURemoteLibrary.export_blueprint_nodes_to_text(PLAYER, name))
    assert value.get('success'), (name, value)
    return value['t3d_text']


def stable_graph(text):
    # The compiler regenerates the GUID of this hidden, unconnected placeholder.
    # Its type/value/links and every editable pose pin remain part of the comparison.
    lines = []
    for line in text.splitlines():
        # Compiling X/Y blend-space pins can allocate a localization identity for
        # the same displayed "None" label. No pin value, type or link is removed.
        line = re.sub(r'PinFriendlyName=NSLOCTEXT\("",\s*"[0-9A-F]{32}",\s*"None"\)',
                      'PinFriendlyName="None"', line)
        if ('PinName="ErrorTolerance"' in line and 'PinType.PinCategory=""' in line
                and 'bHidden=True' in line and 'LinkedTo=' not in line):
            line = re.sub(r'PinId=[0-9A-F]{32}', 'PinId=COMPILER_GENERATED', line)
        lines.append(line)
    return '\n'.join(lines)


def preflight():
    assert ROOT == Path(__file__).resolve().parents[1]
    assert not (REPORT/'Applied.json').exists(), 'Already applied'
    reg = unreal.AssetRegistryHelpers.get_asset_registry()
    reg.scan_paths_synchronous(['/Game/PADO/Player/Anims/GaspFix'], True)
    sources = json.loads((REPORT/'Sources.json').read_text(encoding='utf-8'))['assets']
    variants = {r['path'].rsplit('/', 1)[1].removesuffix('_Rifle'): r['path'] for r in sources}
    assert len(variants) == len(sources)
    records = reg.get_assets_by_path(DATA, recursive=True)
    classes = {str(a.package_name): str(a.asset_class_path.asset_name) for a in records}
    tables, pending = set(), [TOP]
    while pending:
        p = pending.pop()
        if p in tables:
            continue
        tables.add(p)
        pending.extend(p for p in dependencies(reg, p) if classes.get(p) == 'ChooserTable')
    databases = set(p for t in tables for p in dependencies(reg, t) if classes.get(p) == 'PoseSearchDatabase')
    chosen, sequences, normals = [], {}, set()
    skipped = []
    for p in sorted(databases):
        db = load(p)
        assets = list(unreal.PDAnimationAuthoringLibrary.get_database_animation_assets(db))
        if not assets or not all(isinstance(a, unreal.AnimSequence) and a.get_name() in variants for a in assets):
            skipped.append(p)
            continue
        chosen.append(p)
        for a in assets:
            sequences[path(a)] = variants[a.get_name()]
        normal = db.get_editor_property('normalization_set')
        if normal:
            normals.add(path(normal))
    assert chosen and sequences, 'No complete ground locomotion databases'
    assert any('Run_Loops' in p for p in chosen) and any('Walk_Loops' in p for p in chosen)
    source_inputs = sorted(set(sequences.values()))
    # Retain any variant-specific additive base without importing AO or traversal sets.
    for p in source_inputs:
        base = load(p).get_editor_property('ref_pose_seq')
        if base and path(base).startswith(SOURCE_ROOT):
            assert path(base) in {r['path'] for r in sources}, 'Unexpected additive dependency: '+path(base)
            if path(base) not in source_inputs:
                source_inputs.append(path(base))
    outputs = {p: DEST+'/Sequences/'+p.removeprefix(SOURCE_ROOT) for p in source_inputs}
    data_map = {p: DEST+'/Data/'+p.removeprefix(DATA+'/') for p in sorted(tables | set(chosen) | normals)}
    before = {'graphs': {}, 'chooser': path(unreal.get_default_object(load(PLAYER).generated_class()).get_editor_property('DatabaseChooser'))}
    assert before['chooser'] == TOP, before['chooser']
    for name in ['UEFN_AO_Rifle']:
        before['graphs'][name] = graph(name)
    write('PoseGraphsBefore', before)
    plan = {'databases': chosen, 'unchanged_databases': skipped, 'choosers': sorted(tables),
        'normalization_sets': sorted(normals), 'native_to_source': sequences, 'source_to_target': outputs,
        'data_map': data_map, 'router': DEST+'/Data/CHT_WeaponLocomotion'}
    write('Plan', plan)
    print('RIFLE_PREFLIGHT', len(outputs), 'sequences;', len(chosen), 'databases;', len(tables), 'LOD choosers')
    return plan


def bake(plan):
    reg = unreal.AssetRegistryHelpers.get_asset_registry()
    source_mesh = load('/Game/PADO/GASP/Characters/UEFN_Mannequin/Meshes/SKM_UEFN_Mannequin')
    target_mesh = load('/Game/PADO/MHC/Echo/Body/SKM_MHC_Echo_BodyMesh')
    skeleton = load(SKELETON)
    retargeter = load('/Game/PADO/Player/Anims/MHC/Rig/RTG_UEFN_to_MHC')
    rtc = unreal.IKRetargeterController.get_controller(retargeter)
    spec = importlib.util.spec_from_file_location('rifle_native_scale', str(ROOT/'Scripts/RepairNativeSpeedCurves.py'))
    helper = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(helper)
    scale = helper.distance_scale(rtc, source_mesh, target_mesh)
    assert .9 < scale < 1.1
    groups = {}
    for a, b in plan['source_to_target'].items():
        groups.setdefault(b.rsplit('/', 1)[0], []).append(a)
    completed = []
    for folder, group in sorted(groups.items()):
        for offset in range(0, len(group), 24):
            batch = [p for p in group[offset:offset+24] if not unreal.EditorAssetLibrary.does_asset_exist(plan['source_to_target'][p])]
            if batch:
                args = unreal.IKRetargetBatchOperationInputs()
                for k, v in {'assets_to_retarget': [reg.get_asset_by_object_path(p+'.'+p.rsplit('/', 1)[1]) for p in batch],
                    'source_mesh': source_mesh, 'target_mesh': target_mesh, 'ik_retarget_asset': retargeter,
                    'target_path': folder, 'include_referenced_assets': False, 'overwrite_existing_files': False,
                    'retain_additive_flags': True}.items():
                    args.set_editor_property(k, v)
                result = unreal.IKRetargetBatchOperation.run_batch_retarget(args)
                assert len(result) == len(batch), (len(result), len(batch))
            for p in group[offset:offset+24]:
                target, source = load(plan['source_to_target'][p]), load(p)
                assert target.get_editor_property('skeleton') == skeleton
                assert abs(target.get_play_length()-source.get_play_length()) < .0001
                assert unreal.PDAnimationAuthoringLibrary.rescale_native_speed_curve(source, target, scale) >= 0
                # Batch retarget can resize notify trigger offsets. Preserve source authored times exactly.
                for field, text in raw(source, ['Notifies', 'AuthoredSyncMarkers']).items():
                    for old, new in plan['source_to_target'].items():
                        text = text.replace(old+'.'+old.rsplit('/', 1)[1], new+'.'+new.rsplit('/', 1)[1])
                    reply = json.loads(unreal.CURemoteLibrary.set_object_property_by_path(target.get_path_name(), field, text, True))
                    assert reply.get('success'), reply
                save(target)
                completed.append(p)
            write('BakeProgress', {'completed': len(completed), 'total': len(plan['source_to_target']), 'scale': scale})
            print('RIFLE_BAKE', len(completed), '/', len(plan['source_to_target']), flush=True)
            unreal.SystemLibrary.collect_garbage()
    plan['distance_scale'] = scale
    write('Plan', plan)


def build_data(plan):
    for p, target in plan['data_map'].items():
        duplicate(p, target)
    legacy_map = json.loads((ROOT/'Saved/MetaHumanNativeMigration/Applied.json').read_text(encoding='utf-8'))['mapping']
    seqs = {load(p): load(q) for p, q in plan['source_to_target'].items()}
    bases = {path(a.get_editor_property('ref_pose_seq')) for a in seqs}
    for old, new in legacy_map.items():
        if old in bases:
            seqs[load(old)] = load(new)
    seqs[load('/Game/PADO/GASP/Characters/UEFN_Mannequin/Meshes/SKM_UEFN_Mannequin')] = load('/Game/PADO/MHC/Echo/Body/SKM_MHC_Echo_BodyMesh')
    for p in plan['source_to_target'].values():
        a = load(p)
        unreal.PDAnimationAuthoringLibrary.remap_asset_references(a, seqs)
        save(a)
    replacements = {load(p): load(q) for p, q in plan['data_map'].items()}
    replacements.update({load(native): load(plan['source_to_target'][source]) for native, source in plan['native_to_source'].items()})
    indexes = []
    for old, new in plan['data_map'].items():
        a = load(new)
        unreal.PDAnimationAuthoringLibrary.remap_asset_references(a, replacements)
        if isinstance(a, unreal.PoseSearchDatabase):
            tags = list(a.get_editor_property('tags'))
            a.set_editor_property('tags', tags+[unreal.TPSAnimInstance.get_weapon_body_database_tag()])
            actual = list(unreal.PDAnimationAuthoringLibrary.get_database_animation_assets(a))
            assert actual and all(path(x).startswith(DEST+'/Sequences/') for x in actual), old
            count = unreal.PDAnimationAuthoringLibrary.build_pose_search_index(a)
            assert count > 0, old
            indexes.append({'database': new, 'poses': count, 'rows': len(actual)})
        save(a)
    duplicate(TOP, plan['router'])
    route(plan)
    write('Indexes', indexes)


def route(plan):
    """Every RIFLE_SET_POSES value selects the rifle set; other held poses keep the original chooser."""
    router = load(plan['router'])
    error = unreal.PDAnimationAuthoringLibrary.set_enum_branch_chooser(router, 'HeldPose',
        {unreal.Name(pose): load(plan['data_map'][TOP]) for pose in RIFLE_SET_POSES}, load(TOP))
    assert not error, error
    save(router)
    return path(router)


def replace_carry_idle(bp):
    """Replace the obsolete frozen Jog carry state; ADS remains an independent state."""
    idle = load(DEST+'/Sequences/Idle/M_Neutral_Stand_Idle_Loop_Rifle')
    assert idle.get_editor_property('skeleton') == bp.get_editor_property('target_skeleton')
    carry = (unreal.BlueprintEditorLibrary.find_graph(bp, 'RifleCarryIdle')
             or unreal.BlueprintEditorLibrary.find_graph(bp, 'UEFN_MF_Rifle_Jog_Fwd'))
    assert carry, 'Rifle carry state not found'
    nodes = [n for n in unreal.ObjectIterator(unreal.AnimGraphNode_SequencePlayer)
             if n.get_path_name().startswith(carry.get_path_name()+'.')]
    assert len(nodes) == 1, 'Expected one carry sequence player'
    node = nodes[0]
    bp.modify(); carry.modify(); node.modify()
    value = '(Sequence="/Script/Engine.AnimSequence\''+idle.get_path_name()+'\'",PlayRate=1.000000,bLoopAnimation=True)'
    result = json.loads(unreal.CURemoteLibrary.set_object_property_by_path(node.get_path_name(), 'Node', value, False))
    assert result.get('success'), result
    if carry.get_name() != 'RifleCarryIdle':
        unreal.BlueprintEditorLibrary.rename_graph(carry, 'RifleCarryIdle')
    return {'sequence': idle.get_path_name(), 'state': carry.get_path_name(), 'player': node.get_path_name(),
            'play_rate': 1., 'loop': True}


def connect(plan):
    bp = load(PLAYER)
    before = json.loads((REPORT/'PoseGraphsBefore.json').read_text(encoding='utf-8'))
    assert all(stable_graph(graph(name)) == stable_graph(value) for name, value in before['graphs'].items()), 'Protected pose graph changed before wiring'
    cdo = unreal.get_default_object(bp.generated_class())
    cdo.set_editor_property('DatabaseChooser', load(plan['router']))
    carry_idle = replace_carry_idle(bp)
    changes = unreal.TPSPortAnimationLibrary.configure_weapon_body_hold(bp)
    assert changes is not None, 'Hold weight could not be authored'
    binding_changes = unreal.TPSPortAnimationLibrary.repair_animation_node_bindings(bp)
    binding_changes = [binding_changes[0], list(binding_changes[1])]
    result = json.loads(unreal.CURemoteLibrary.compile_blueprint(PLAYER))
    assert result.get('success') and result.get('error_count', 0) == 0, result
    after_graphs = {name: graph(name) for name in before['graphs']}
    write('PoseGraphsAfter', {'graphs': after_graphs})
    assert all(stable_graph(after_graphs[name]) == stable_graph(value) for name, value in before['graphs'].items()), 'Protected pose graph was modified'
    save(bp)
    write('GraphApplied', {'compile': result, 'binding_changes': binding_changes, 'carry_idle': carry_idle,
        'protected_graphs_unchanged': list(before['graphs']), 'carry_composition': list(changes), 'chooser': plan['router']})


def validation_steps(plan):
    rows = []
    spec = importlib.util.spec_from_file_location('rifle_bone_audit', str(ROOT/'Scripts/AuditNativeMetaHumanMigration.py'))
    motion = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(motion)
    motion_rows = []
    timing = {r['source']:r for r in json.loads((REPORT/'TimingApplied.json').read_text(encoding='utf-8'))['rows']}
    for source_path, target_path in plan['source_to_target'].items():
        source, target = load(source_path), load(target_path)
        authored = load(timing[source_path]['neutral'])
        offset = timing[source_path]['source_start_time']
        source_names = list(unreal.AnimationLibrary.get_animation_curve_names(authored, unreal.RawCurveTrackTypes.RCT_FLOAT))
        target_names = list(unreal.AnimationLibrary.get_animation_curve_names(target, unreal.RawCurveTrackTypes.RCT_FLOAT))
        assert set(source_names) == set(target_names), source_path
        for name in source_names:
            times, values = unreal.AnimationLibrary.get_float_keys(authored, name)
            other_times, other_values = unreal.AnimationLibrary.get_float_keys(target, name)
            factor = plan['distance_scale'] if str(name).casefold() == 'movedata_speed' else 1.
            assert len(times) == len(other_times) and all(abs(a-offset-b)<.00001 for a,b in zip(times,other_times)), (source_path, str(name), 'key times')
            assert len(values) == len(other_values)
            assert all(abs(a*factor-b) < .001 for a, b in zip(values, other_values)), (source_path, str(name), 'values')
            for i in range(17):
                time = target.get_play_length()*i/16
                expected = unreal.AnimationLibrary.get_float_value_at_time(authored,name,time+offset)*factor
                actual = unreal.AnimationLibrary.get_float_value_at_time(target,name,time)
                assert abs(expected-actual)<.01, (source_path,str(name),'interpolation',time,expected,actual)
        fields = ['RateScale', 'AdditiveAnimType', 'RefPoseType', 'RefFrameIndex',
            'bEnableRootMotion', 'RootMotionRootLock', 'bForceRootLock']
        assert raw(source, fields) == raw(target, fields), (source_path, 'authored settings')
        verify_timing(authored,target,offset)
        m = motion.sequence_pair(source_path, target_path)
        assert not m['failures'], m
        maximum = 0.
        for i in range(9):
            t = source.get_play_length()*i/8
            a, b = [unreal.AnimationLibrary.extract_root_track_transform(s, t).translation for s in [source, target]]
            maximum = max(maximum, math.sqrt(sum((getattr(b, axis)-getattr(a, axis)*plan['distance_scale'])**2 for axis in ['x','y','z'])))
        assert maximum < .1, (source_path, 'root distance scale', maximum)
        m['scaled_root_max_error_cm'] = maximum
        motion_rows.append(m)
        rows.append({'source': source_path, 'target': target_path, 'curves': len(source_names), 'passed': True})
        if len(rows)%64==0:
            unreal.SystemLibrary.collect_garbage()
        yield len(rows)
    protected = json.loads((REPORT/'ProtectedAssetsBefore.json').read_text(encoding='utf-8'))
    changed = [p for p, digest in protected.items() if p != 'Content/PADO/Player/ABP_PADOPlayer.uasset'
        and hashlib.sha256((ROOT/p).read_bytes()).hexdigest() != digest]
    assert not changed, 'Protected weapon/skeleton asset changed: '+str(changed)
    write('AssetValidation', {'sequences': rows, 'protected_files_checked': len(protected)-1,
        'protected_files_changed': changed, 'source_bank_rebaked': False, 'ads_graphs_preserved': True})
    write('MotionValidation', {'sequences': len(motion_rows), 'frames_per_sequence': 9,
        'failure_count': 0, 'rows': motion_rows})


def validate(plan):
    for _ in validation_steps(plan):
        pass


def event_time(event):
    text = event.export_text()
    return float(re.findall(r'\bLinkValue=([-+\d.eE]+)',text)[-1]), float(re.search(r'\bDuration=([-+\d.eE]+)',text)[1])


def verify_timing(source,target,offset):
    branch_map_path=REPORT/'BranchInMapping.json'
    branch_map=json.loads(branch_map_path.read_text(encoding='utf-8')) if branch_map_path.exists() else {}
    length = target.get_play_length()
    expected=[]
    for event in unreal.AnimationLibrary.get_animation_notify_events(source):
        time,duration=event_time(event)
        begin,end=time-offset,time+duration-offset
        state=bool(event.notify_state_class)
        if (end<=.00001 or begin>=length-.00001) if state else (begin<-.00001 or begin>length+.00001):
            continue
        expected.append((max(0.,min(length,begin)),max(0.,min(length,end))-max(0.,min(length,begin)) if state else 0.,event))
    def key(time,duration,event):
        track=int(re.search(r'\bTrackIndex=(\d+)',event.export_text())[1])
        return round(time,5),track,str(event.notify_name),round(duration,5)
    actual=sorted(unreal.AnimationLibrary.get_animation_notify_events(target),key=lambda e:key(*event_time(e),e))
    expected.sort(key=lambda e:key(*e))
    assert len(expected)==len(actual),(path(target),'notify count',len(expected),len(actual))
    for (time,duration,old),new in zip(expected,actual):
        other_time,other_duration=event_time(new)
        assert abs(time-other_time)<.00001 and abs(duration-other_duration)<.00001,(path(target),'event timing',old.notify_name,time,other_time,duration,other_duration)
        old_fields=old.to_dict();new_fields=new.to_dict()
        for key,value in old_fields.items():
            other=new_fields[key]
            if key in ['notify','notify_state_class']:
                assert bool(value)==bool(other),(path(target),key)
                if value:
                    assert value.get_class()==other.get_class()
                    a,b=raw(value,[]),raw(other,[])
                    for key in a:
                        for source_db,target_db in branch_map.items():
                            a[key]=a[key].replace(source_db+'.'+source_db.rsplit('/',1)[1],target_db+'.'+target_db.rsplit('/',1)[1])
                    b={k:v.replace(other.get_path_name(),value.get_path_name()) for k,v in b.items()}
                    if a!=b:
                        write('NotifyPayloadDifference',{'target':path(target),'source_notify':value.get_path_name(),
                            'target_notify':other.get_path_name(),'class':value.get_class().get_path_name(),
                            'differences':{k:[v,b.get(k)] for k,v in a.items() if b.get(k)!=v}})
                    assert a==b,(path(target),'notify payload',key)
            else:
                assert value==other,(path(target),'notify setting',key,value,other)
        old_track=int(re.search(r'\bTrackIndex=(\d+)',old.export_text())[1])
        new_track=int(re.search(r'\bTrackIndex=(\d+)',new.export_text())[1])
        assert old_track==new_track
    markers=[]
    for marker in unreal.AnimationLibrary.get_animation_sync_markers(source):
        time=marker.time-offset
        if -.00001<=time<=length+.00001:
            markers.append((str(marker.marker_name),max(0.,min(length,time))))
    actual_markers=[(str(m.marker_name),m.time) for m in unreal.AnimationLibrary.get_animation_sync_markers(target)]
    assert len(markers)==len(actual_markers)
    assert all(a[0]==b[0] and abs(a[1]-b[1])<.00001 for a,b in zip(markers,actual_markers))


def timing_steps(plan):
    rows=json.loads((REPORT/'SourcePhaseAll.json').read_text(encoding='utf-8'))['rows']
    progress=REPORT/'TimingApplied.json'
    applied=json.loads(progress.read_text(encoding='utf-8'))['rows'] if progress.exists() else []
    completed={r['source'] for r in applied}
    for row in rows:
        # The source FBXs trim one leading frame, except this clip which adds four.
        offset_frames=-4 if row['source'].endswith('/M_Neutral_Crouch_Box_B_RR_Lfoot_Rifle') else 1
        offset=offset_frames/30.
        source,target=load(row['neutral']),load(row['target'])
        if row['source'] in completed:
            try:
                verify_timing(source,target,offset)
                continue
            except AssertionError:
                applied=[r for r in applied if r['source']!=row['source']]
        assert unreal.PDAnimationAuthoringLibrary.copy_retimed_animation_metadata(source,target,offset,plan['distance_scale']),row
        save(target)
        verify_timing(source,target,offset)
        applied.append({'source':row['source'],'neutral':row['neutral'],'target':row['target'],
                        'source_start_time':offset,'offset_frames':offset_frames})
        write('TimingApplied',{'completed':len(applied),'total':len(rows),'rows':applied})
        if len(applied)%64==0:
            unreal.SystemLibrary.collect_garbage()
        yield len(applied)


def index_steps(plan):
    rows=[]
    for old in plan['databases']:
        database=load(plan['data_map'][old])
        count=unreal.PDAnimationAuthoringLibrary.build_pose_search_index(database)
        assert count>0,path(database)
        rows.append({'database':path(database),'poses':count,
                     'rows':len(unreal.PDAnimationAuthoringLibrary.get_database_animation_assets(database))})
        save(database)
        write('FinalIndexes',{'completed':len(rows),'total':len(plan['databases']),'rows':rows})
        yield len(rows)


def verify_data_settings(plan):
    replacements=dict(plan['data_map'])
    replacements.update({p:plan['source_to_target'][s] for p,s in plan['native_to_source'].items()})
    objects=sorted(((p+'.'+p.rsplit('/',1)[1],q+'.'+q.rsplit('/',1)[1]) for p,q in replacements.items()),key=lambda x:-len(x[0]))
    rows=[]
    for old,new in plan['data_map'].items():
        source,target=load(old),load(new)
        expected,actual=raw(source,[]),raw(target,[])
        expected={k:v for k,v in expected.items()}
        for key in expected:
            for a,b in objects:
                expected[key]=expected[key].replace(a,b)
        if isinstance(target,unreal.PoseSearchDatabase):
            assert list(target.get_editor_property('tags'))==list(source.get_editor_property('tags'))+[unreal.TPSAnimInstance.get_weapon_body_database_tag()]
            expected['Tags']=actual['Tags']
        differences=[k for k,v in expected.items() if actual.get(k)!=v]
        assert not differences,(new,differences)
        rows.append({'source':old,'target':new,'properties':len(expected)})
    write('SearchDataValidation',{'passed':True,'rows':rows})
    return len(rows)


def isolate_branch_in_databases(plan, settings_plan=None):
    """Keep Branch In registration inside the new native bank, preserving original shared DBs.

    settings_plan: the complete bank's plan when plan only adds databases to it.
    """
    legacy=json.loads((ROOT/'Saved/MetaHumanNativeMigration/Applied.json').read_text(encoding='utf-8'))['mapping']
    base='/Game/PADO/GASP/Characters/UEFN_Mannequin/Animations/ExperimentalStateMachineData/'
    aliases={base+name:DEST+'/Data/BranchIn/'+name for name in ['PSD_SM_CMC_Idles','PSD_SM_CMC_Loops','PSD_SM_CMC_Transitions']}
    before={}
    for source,destination in aliases.items():
        template=load(legacy[source])
        database=duplicate(path(template),destination)
        before[destination]=raw(template,['Schema','NormalizationSet','Tags','PoseSearchMode'])
    write('BranchInMapping',aliases)
    replacements={load(source):load(destination) for source,destination in aliases.items()}
    replacements.update({load(legacy[source]):load(destination) for source,destination in aliases.items()})
    sequences=[]
    changed=0
    timing={r['target']:r for r in json.loads((REPORT/'TimingApplied.json').read_text(encoding='utf-8'))['rows']}
    for i,p in enumerate(plan['source_to_target'].values()):
        sequence=load(p)
        count=unreal.PDAnimationAuthoringLibrary.remap_asset_references(sequence,replacements)
        assert count>=0,p
        row=timing[p]
        source=load(row['neutral'])
        # Clearing a DB's synchronized rows in the property editor clears the
        # corresponding notify's Database pointer. Restore from the source event
        # rather than relying on the target's current pointer during recovery.
        expected=[]
        length=sequence.get_play_length()
        for event in unreal.AnimationLibrary.get_animation_notify_events(source):
            if not isinstance(event.notify_state_class,unreal.AnimNotifyState_PoseSearchBranchIn):continue
            start,duration=event_time(event)
            begin,end=start-row['source_start_time'],start+duration-row['source_start_time']
            if end<=.00001 or begin>=length-.00001:continue
            begin,end=max(0.,min(length,begin)),max(0.,min(length,end))
            expected.append((begin,end-begin,event))
        actual=[e for e in unreal.AnimationLibrary.get_animation_notify_events(sequence)
                if isinstance(e.notify_state_class,unreal.AnimNotifyState_PoseSearchBranchIn)]
        expected.sort(key=lambda x:(round(x[0],5),round(x[1],5)))
        actual.sort(key=lambda e:tuple(round(x,5) for x in event_time(e)))
        assert len(expected)==len(actual),p
        for (time,duration,old),event in zip(expected,actual):
            other_time,other_duration=event_time(event)
            assert abs(time-other_time)<.00001 and abs(duration-other_duration)<.00001,p
            old_database=path(old.notify_state_class.get_editor_property('database'))
            destination=load(aliases[old_database]) if old_database else None
            if event.notify_state_class.get_editor_property('database')!=destination:
                event.notify_state_class.set_editor_property('database',destination)
                count+=1
        if count:
            changed+=1
            save(sequence)
        verify_timing(source,sequence,row['source_start_time'])
        for event in unreal.AnimationLibrary.get_animation_notify_events(sequence):
            state=event.notify_state_class
            if isinstance(state,unreal.AnimNotifyState_PoseSearchBranchIn):
                database_path=path(state.get_editor_property('database'))
                assert database_path is None or database_path in aliases.values(),p
        sequences.append(sequence)
        if (i+1)%64==0:print('RIFLE_BRANCH_REFERENCES',i+1,flush=True)
    results=[]
    for destination in aliases.values():
        database=load(destination)
        count=unreal.PDAnimationAuthoringLibrary.synchronize_rifle_branch_in_database(database,sequences)
        assert count>0,destination
        actual=unreal.PDAnimationAuthoringLibrary.get_database_animation_assets(database)
        assert all(path(a).startswith(DEST+'/Sequences/') for a in actual),destination
        assert raw(database,list(before[destination]))==before[destination]
        poses=unreal.PDAnimationAuthoringLibrary.build_pose_search_index(database)
        assert poses>0,destination
        save(database)
        results.append({'database':destination,'rows':count,'poses':poses})
    for _ in index_steps(plan):
        pass
    verify_data_settings(settings_plan or plan)
    protected=json.loads((REPORT/'ProtectedAssetsBefore.json').read_text(encoding='utf-8'))
    assert all(hashlib.sha256((ROOT/p).read_bytes()).hexdigest()==digest for p,digest in protected.items() if p!='Content/PADO/Player/ABP_PADOPlayer.uasset')
    write('BranchInValidation',{'passed':True,'sequences_checked':len(sequences),'sequences_with_references_remapped':changed,
        'databases':results,'bone_tracks_or_curve_keys_modified':False,'original_databases_saved':False})
    return results


def start_finalization():
    """Finish an existing bake across editor ticks; never rebakes bone tracks."""
    assert hasattr(unreal.PDAnimationAuthoringLibrary,'copy_retimed_animation_metadata'), 'Build/load the current editor module first'
    previous=getattr(unreal,'_rifle_finalization',None)
    assert previous is None or previous['done'], 'Finalization already running'
    plan=json.loads((REPORT/'Plan.json').read_text(encoding='utf-8'))
    def steps():
        for phase,iterator in [('timing',timing_steps(plan)),('validation',validation_steps(plan)),('index',index_steps(plan))]:
            for count in iterator:
                yield phase,count
    state={'done':False,'errors':[],'phase':'starting','count':0,'iterator':steps()}
    unreal._rifle_finalization=state
    def tick(_delta):
        if state.get('busy'):return
        state['busy']=True
        try:
            state['phase'],state['count']=next(state['iterator'])
        except StopIteration:
            state['done']=True
            unreal.unregister_slate_post_tick_callback(state['handle'])
            write('Applied',{'success':True,'sequences':len(plan['source_to_target']),
                'databases':len(plan['databases']),'metadata_aligned':True,'bones_rebaked_during_finalization':False,
                'router':plan['router'],'source_commit':json.loads((REPORT/'Sources.json').read_text(encoding='utf-8'))['source_commit']})
            write('Failure',{'resolved':True,'archived_attempts':'Failures/','finalization':'Applied.json'})
            print('RIFLE_FINALIZATION_COMPLETE')
        except Exception:
            state['done']=True;state['errors'].append(traceback.format_exc())
            unreal.unregister_slate_post_tick_callback(state['handle'])
            write('FinalizationFailure',{'phase':state['phase'],'count':state['count'],'errors':state['errors']})
            print('RIFLE_FINALIZATION_FAILED',state['errors'])
        finally:state['busy']=False
    state['handle']=unreal.register_slate_post_tick_callback(tick)
    return {'started':True,'sequences':len(plan['source_to_target']),'databases':len(plan['databases'])}


def run():
    REPORT.mkdir(parents=True, exist_ok=True)
    try:
        plan = preflight()
        bake(plan)
        build_data(plan)
        connect(plan)
        for _ in timing_steps(plan):
            pass
        isolate_branch_in_databases(plan)
        validate(plan)
        write('Applied', {'success': True, 'sequences': len(plan['source_to_target']), 'databases': len(plan['databases']),
            'router': plan['router'], 'source_commit': json.loads((REPORT/'Sources.json').read_text(encoding='utf-8'))['source_commit']})
        print('RIFLE_ASSETS_APPLIED')
    except Exception:
        write('Failure', {'traceback': traceback.format_exc()})
        raise


if __name__ == '__main__':
    run()
