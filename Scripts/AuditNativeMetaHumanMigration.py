"""Compare every baked sequence with its preserved source; never edits assets.

Run start() inside the editor. Work is divided across Slate ticks so the editor
remains responsive; only audit reports under Saved are written.
"""
import json
import math
import re
import traceback
from pathlib import Path

import unreal

REPORT = Path(unreal.Paths.project_dir()).resolve() / 'Saved/MetaHumanNativeMigration/RecoveryAudit'
BONES = ['pelvis', 'spine_01', 'spine_03', 'head', 'upperarm_l', 'lowerarm_l',
         'hand_l', 'upperarm_r', 'lowerarm_r', 'hand_r', 'thigh_l', 'calf_l',
         'foot_l', 'thigh_r', 'calf_r', 'foot_r', 'index_01_l', 'index_01_r']


def angle(a, b):
    dot = abs(a.x*b.x + a.y*b.y + a.z*b.z + a.w*b.w)
    return math.degrees(2 * math.acos(min(1.0, dot)))


def sequence_pair(old, new):
    source = unreal.load_asset(old)
    target = unreal.load_asset(new)
    frames = [unreal.AnimationLibrary.get_num_frames(x) for x in [source, target]]
    samples = []
    for obj, count in zip([source, target], frames):
        poses = [list(unreal.AnimationLibrary.get_bone_poses_for_frame(
            obj, BONES, min(count - 1, round((count - 1) * i / 8)), False)) for i in range(9)]
        samples.append(poses)
    failures = []
    ranges = {}
    for bi, bone in enumerate(BONES):
        motion = [max(angle(poses[0][bi].rotation, frame[bi].rotation) for frame in poses)
                  for poses in samples]
        ranges[bone] = [round(v, 3) for v in motion]
        # Detect destroyed motion, not differences expected from IK and proportions.
        if motion[0] > 5 and motion[1] < 0.1:
            failures.append('Frozen target bone: ' + bone)
        for poses in samples:
            for frame in poses:
                transform = frame[bi]
                values = [transform.translation.x, transform.translation.y, transform.translation.z,
                          transform.rotation.x, transform.rotation.y, transform.rotation.z, transform.rotation.w,
                          transform.scale3d.x, transform.scale3d.y, transform.scale3d.z]
                if not all(math.isfinite(v) for v in values):
                    failures.append('Nonfinite transform: ' + bone)
                    break
    if frames[0] != frames[1]:
        failures.append('Different frame count')
    root_position_error, root_rotation_error = 0.0, 0.0
    for i in range(9):
        roots = [unreal.AnimationLibrary.extract_root_track_transform(obj, obj.get_play_length()*i/8)
                 for obj in [source, target]]
        a, b = [root.translation for root in roots]
        root_position_error = max(root_position_error, math.sqrt((a.x-b.x)**2+(a.y-b.y)**2+(a.z-b.z)**2))
        root_rotation_error = max(root_rotation_error, angle(roots[0].rotation, roots[1].rotation))
    return {'source': old, 'target': new, 'frames': frames, 'rotation_ranges_degrees': ranges,
            'root_position_error_cm': root_position_error, 'root_rotation_error_degrees': root_rotation_error,
            'root_comparison_limit': 'Raw source equality is diagnostic only. Proportional retargeting intentionally scales translation.',
            'failures': sorted(set(failures))}


def start(synchronous=False):
    REPORT.mkdir(parents=True, exist_ok=True)
    mapping = json.loads((REPORT.parent / 'Applied.json').read_text(encoding='utf-8'))['mapping']
    reg = unreal.AssetRegistryHelpers.get_asset_registry()
    pairs = [(old, new) for old, new in mapping.items()
             if str(reg.get_asset_by_object_path(old + '.' + old.rsplit('/', 1)[-1]).asset_class_path.asset_name) == 'AnimSequence']
    state = {'pairs': pairs, 'index': 0, 'results': [], 'errors': [], 'done': False}
    unreal._pd_native_motion_audit = state

    def tick(_delta):
        try:
            for _ in range(4):
                if state['index'] == len(pairs):
                    state['done'] = True
                    result = {'sequences': len(pairs), 'sampled_frames_per_sequence': 9, 'bones': BONES,
                              'results': state['results'], 'errors': state['errors'],
                              'failure_count': sum(bool(r['failures']) for r in state['results']),
                              'limits': 'Motion-loss detection is not proof of naturalness or equality of full poses.'}
                    (REPORT / 'AllSequenceMotion.json').write_text(json.dumps(result, indent=2), encoding='utf-8')
                    if state.get('handle') is not None:
                        unreal.unregister_slate_post_tick_callback(state['handle'])
                    print('ALL_SEQUENCE_MOTION_COMPLETE', result['sequences'], result['failure_count'])
                    return
                old, new = pairs[state['index']]
                state['results'].append(sequence_pair(old, new))
                state['index'] += 1
        except Exception:
            state['errors'].append(traceback.format_exc())
            state['done'] = True
            (REPORT / 'AllSequenceMotionFailure.json').write_text(json.dumps(state['errors'], indent=2), encoding='utf-8')
            if state.get('handle') is not None:
                unreal.unregister_slate_post_tick_callback(state['handle'])
    state['handle'] = None if synchronous else unreal.register_slate_post_tick_callback(tick)
    print('ALL_SEQUENCE_MOTION_STARTED', len(pairs))
    if synchronous:
        while not state['done']:
            tick(0.0)


def start_data_fidelity(only_paths=None, synchronous=False):
    """Check every curve key, sync marker, montage/composite segment and base pose."""
    applied = json.loads((REPORT.parent/'Applied.json').read_text(encoding='utf-8'))
    mapping = applied['mapping']
    speed_receipt = REPORT/'SpeedCurveScaleApplied.json'
    speed_scale = json.loads(speed_receipt.read_text(encoding='utf-8')) if speed_receipt.exists() else None
    if speed_scale is None and 'native_speed_scale' in applied:
        speed_scale = {'distance_scale': applied['native_speed_scale'], 'rows': [{'source': path} for path in mapping]}
    scaled_speed_sources = {row['source'] for row in speed_scale['rows']} if speed_scale else set()
    reg = unreal.AssetRegistryHelpers.get_asset_registry()
    pairs = [(a, b) for a, b in mapping.items()
             if str(reg.get_asset_by_object_path(a+'.'+a.rsplit('/', 1)[-1]).asset_class_path.asset_name)
             in ['AnimSequence', 'AnimMontage', 'AnimComposite', 'BlendSpace', 'BlendSpace1D', 'AimOffsetBlendSpace', 'AimOffsetBlendSpace1D']]
    if only_paths is not None:
        pairs = [(a, b) for a, b in pairs if a in only_paths]
    properties = ['Notifies', 'AuthoredSyncMarkers', 'RateScale', 'AdditiveAnimType', 'RefPoseType',
                  'RefPoseSeq', 'RefFrameIndex', 'bEnableRootMotion', 'RootMotionRootLock', 'bForceRootLock',
                  'SlotAnimTracks', 'AnimationTrack', 'SampleData', 'BlendParameters']
    state = {'pairs': pairs, 'index': 0, 'results': [], 'errors': [], 'done': False}
    unreal._pd_native_data_audit = state

    def normalize(value, old, new):
        # Local notify object names retain their identity; only package ownership changes.
        value = value.replace(old+'.'+old.rsplit('/', 1)[-1], new+'.'+new.rsplit('/', 1)[-1])
        for a, b in mapping.items():
            if a in value:
                value = value.replace(a+'.'+a.rsplit('/', 1)[-1], b+'.'+b.rsplit('/', 1)[-1])
        # Retargeting refreshes this stale source cache from the referenced clip;
        # segment start/end/rate and montage length remain the authored contract.
        return re.sub(r'CachedPlayLength=[-+0-9.eE]+,?', '', value)

    def tick(_delta):
        try:
            for _ in range(4):
                if state['index'] == len(pairs):
                    state['done'] = True
                    output = {k: state[k] for k in ['index', 'results', 'errors']}
                    output['failure_count'] = sum(bool(r['differences']) for r in state['results'])
                    filename = 'DataFidelityRecheck.json' if only_paths is not None else 'DataFidelity.json'
                    (REPORT/filename).write_text(json.dumps(output, indent=2), encoding='utf-8')
                    if state.get('handle') is not None:
                        unreal.unregister_slate_post_tick_callback(state['handle'])
                    print('DATA_FIDELITY_COMPLETE', state['index'], output['failure_count'])
                    return
                old, new = pairs[state['index']]
                source, target = unreal.load_asset(old), unreal.load_asset(new)
                exports = [json.loads(unreal.PADOAnimationMigrationLibrary.export_authored_properties(x, properties, False)) for x in [source, target]]
                props = [{p['name']: p['value'] for p in v['object']['properties']} for v in exports]
                differences = [key for key, value in props[0].items()
                               if normalize(value, old, new) != normalize(props[1].get(key, ''), old, new)]
                curve_count = 0
                if isinstance(source, unreal.AnimSequenceBase):
                    names = [list(unreal.AnimationLibrary.get_animation_curve_names(x, unreal.RawCurveTrackTypes.RCT_FLOAT)) for x in [source, target]]
                    if set(names[0]) != set(names[1]):
                        differences.append('FloatCurveNames')
                    for name in set(names[0]) & set(names[1]):
                        left, right = [unreal.AnimationLibrary.get_float_keys(x, name) for x in [source, target]]
                        if str(name).casefold() == 'movedata_speed' and old in scaled_speed_sources:
                            expected = [v*speed_scale['distance_scale'] for v in left[1]]
                            equal = (list(left[0]) == list(right[0]) and len(expected) == len(right[1])
                                     and all(abs(a-b) < .001 for a,b in zip(expected, right[1])))
                        else:
                            equal = [list(v) for v in left] == [list(v) for v in right]
                        if not equal:
                            differences.append('FloatCurveKeys:'+str(name))
                        curve_count += 1
                state['results'].append({'source': old, 'target': new, 'curves_checked': curve_count,
                                         'differences': differences})
                state['index'] += 1
        except Exception:
            state['errors'].append(traceback.format_exc())
            state['done'] = True
            (REPORT/'DataFidelityFailure.json').write_text(json.dumps(state['errors'], indent=2), encoding='utf-8')
            if state.get('handle') is not None:
                unreal.unregister_slate_post_tick_callback(state['handle'])
    state['handle'] = None if synchronous else unreal.register_slate_post_tick_callback(tick)
    print('DATA_FIDELITY_STARTED', len(pairs))
    if synchronous:
        while not state['done']:
            tick(0.0)
