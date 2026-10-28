"""One rendered PIE review of the rebaked bank, using existing input probes.

Captures final full-body movement for review. A passing gameplay probe alone does
not certify visual quality or all clips in the bank. No content assets are saved.
"""
import importlib.util
import json
import math
import traceback
from pathlib import Path

import unreal

ROOT = Path(unreal.Paths.project_dir()).resolve()
REPORT = ROOT/'Saved/MetaHumanNativeMigration/RecoveryAudit/FinalRenderedReview'


def module(name):
    spec = importlib.util.spec_from_file_location(name, str(ROOT/'Scripts'/(name+'.py')))
    value = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(value)
    return value


def start():
    REPORT.mkdir(parents=True, exist_ok=True)
    assert not (REPORT/'LocomotionFrames.json').exists(), 'Preserve prior final-review evidence'
    world_data = json.loads(unreal.TPSPortTestLibrary.capture_pie_state())
    world = next(w for w in world_data['worlds'] if w['net_mode'] == 'Standalone')
    pawn = unreal.find_object(None, next(p['path'] for p in world['pawns'] if p['locally_controlled']))
    controller = pawn.get_controller()
    old_fps = unreal.SystemLibrary.get_console_variable_float_value('t.OverrideFPS')
    old_blur = unreal.SystemLibrary.get_console_variable_int_value('r.MotionBlurQuality')
    traversal = module('ValidateNativeMetaHumanRecovery')
    traversal.start('NativeMetaHumanFinal', REPORT/'Traversal')
    state = {'phase': 'traversal', 'frames': [], 'errors': [], 'done': False, 'camera': None, 'capture_at': -1.0}
    unreal._pd_native_final_review = state

    def finish():
        state['done'] = True
        unreal.SystemLibrary.execute_console_command(pawn, 't.OverrideFPS '+str(old_fps), controller)
        unreal.SystemLibrary.execute_console_command(pawn, 'r.MotionBlurQuality '+str(old_blur), controller)
        controller.set_view_target_with_blend(pawn)
        if state['camera']:
            state['camera'].destroy_actor()
        (REPORT/'LocomotionFrames.json').write_text(json.dumps({k: state[k] for k in ['phase', 'frames', 'errors', 'done']}, indent=2), encoding='utf-8')
        unreal.unregister_slate_post_tick_callback(state['handle'])
        print('NATIVE_FINAL_RENDER_COMPLETE', len(state['frames']), state['errors'])

    def tick(_delta):
        if state.get('busy'):
            return
        state['busy'] = True
        try:
            if state['phase'] == 'traversal':
                if not unreal._pd_native_traversal_recovery['done']:
                    return
                assert not unreal._pd_native_traversal_recovery['errors']
                statics = unreal.get_default_object(unreal.GameplayStatics)
                transform = unreal.Transform(location=pawn.get_actor_location()+unreal.Vector(350, -350, 80))
                camera = statics.call_method('BeginDeferredActorSpawnFromClass', args=(pawn, unreal.CameraActor.static_class(),
                    transform, unreal.SpawnActorCollisionHandlingMethod.ALWAYS_SPAWN, None, unreal.SpawnActorScaleMethod.MULTIPLY_WITH_ROOT))
                statics.call_method('FinishSpawningActor', args=(camera, transform, unreal.SpawnActorScaleMethod.MULTIPLY_WITH_ROOT))
                camera.get_component_by_class(unreal.CameraComponent).set_field_of_view(45)
                state['camera'] = camera
                controller.set_view_target_with_blend(camera)
                unreal.SystemLibrary.execute_console_command(pawn, 't.OverrideFPS 30', controller)
                unreal.SystemLibrary.execute_console_command(pawn, 'r.MotionBlurQuality 0', controller)
                options = {'camera_path': camera.get_path_name(), 'sample_hz': 30,
                           'bone_names': ['root', 'pelvis', 'spine_03', 'head', 'thigh_l', 'calf_l', 'foot_l', 'ball_l',
                                          'thigh_r', 'calf_r', 'foot_r', 'ball_r', 'hand_l', 'hand_r'],
                           'curve_names': ['Enable_Warping', 'MoveData_Speed', 'FootPlanted_L', 'FootPlanted_R']}
                state['recording_output'] = module('VerifyGASPPlayerConnection').start('NativeMetaHumanFinal', stop_after='Landed', recording_options=options)
                state['configuration'] = json.loads((Path(state['recording_output'])/'Configuration.json').read_text(encoding='utf-8'))['config']
                state['phase'] = 'locomotion'
                state['started'] = pawn.get_game_time_since_creation()
                return
            if getattr(unreal, '_animation_completion_probe', None) is None:
                finish()
                return
            elapsed = pawn.get_game_time_since_creation()-state['started']
            remaining, stage_name = elapsed, 'finished'
            for stage in state['configuration']['stages']:
                if remaining < stage['duration']:
                    stage_name = stage['name']
                    break
                remaining -= stage['duration']
            if elapsed-state['capture_at'] < 1.0/15.0-.001:
                return
            state['capture_at'] = elapsed
            index = len(state['frames'])
            frame = 'frame_'+str(index).zfill(4)+'.png'
            unreal.SystemLibrary.execute_console_command(pawn, 'Shot filename='+str(REPORT/frame)+' -nosuffix', controller)
            state['frames'].append({'file': frame, 'time': elapsed, 'stage': stage_name})
        except Exception:
            state['errors'].append(traceback.format_exc())
            finish()
        finally:
            state['busy'] = False
    state['handle'] = unreal.register_slate_post_tick_callback(tick)
    print('NATIVE_FINAL_RENDER_STARTED')


def audit_speed_curves():
    """Inspect actual curve presence; absence/zero alpha means the speed path is inactive."""
    receipt = REPORT.parent
    mapping = json.loads((receipt.parent/'Applied.json').read_text(encoding='utf-8'))['mapping']
    reg = unreal.AssetRegistryHelpers.get_asset_registry()
    pairs = [(a, b) for a, b in mapping.items() if str(reg.get_asset_by_object_path(a+'.'+a.rsplit('/', 1)[-1]).asset_class_path.asset_name) == 'AnimSequence']
    state = {'index': 0, 'rows': [], 'errors': [], 'done': False}
    unreal._pd_native_speed_curves = state

    def tick(_delta):
        if state.get('busy'):
            return
        state['busy'] = True
        try:
            for _ in range(16):
                if state['index'] == len(pairs):
                    state['done'] = True
                    (receipt/'SpeedCurveCoverage.json').write_text(json.dumps({k: state[k] for k in ['index', 'rows', 'errors', 'done']}, indent=2), encoding='utf-8')
                    unreal.unregister_slate_post_tick_callback(state['handle'])
                    print('NATIVE_SPEED_CURVES_COMPLETE', len(pairs))
                    return
                old, new = pairs[state['index']]
                seq = unreal.load_asset(old)
                names = [str(n) for n in unreal.AnimationLibrary.get_animation_curve_names(seq, unreal.RawCurveTrackTypes.RCT_FLOAT)]
                names_lower = {name.casefold() for name in names}
                curves = {}
                for name in ['MoveData_Speed', 'Enable_Warping']:
                    if name.casefold() in names_lower:
                        times, values = unreal.AnimationLibrary.get_float_keys(seq, name)
                        curves[name] = {'keys': len(times), 'min': min(values, default=0), 'max': max(values, default=0)}
                samples = []
                if len(curves) == 2:
                    target = unreal.load_asset(new)
                    for i in range(1, 8):
                        time = seq.get_play_length()*i/8
                        alpha = unreal.AnimationLibrary.get_float_value_at_time(seq, 'Enable_Warping', time)
                        values = [unreal.AnimationLibrary.get_float_value_at_time(obj, 'MoveData_Speed', time) for obj in [seq, target]]
                        if alpha < .5 or values[0] < 50:
                            continue
                        half = min(.01, seq.get_play_length()/32)
                        speeds = []
                        for obj in [seq, target]:
                            a, b = [unreal.AnimationLibrary.extract_root_track_transform(obj, time+offset).translation for offset in [-half, half]]
                            speeds.append(math.hypot(b.x-a.x, b.y-a.y)/(2*half))
                        samples.append({'time': time, 'warping_alpha': alpha, 'source_curve_cm_s': values[0],
                            'target_curve_cm_s': values[1], 'source_root_cm_s': speeds[0], 'target_root_cm_s': speeds[1]})
                state['rows'].append({'source': old, 'target': new, 'curve_names': names, 'speed_curves': curves, 'speed_samples': samples})
                state['index'] += 1
        except Exception:
            state['errors'].append(traceback.format_exc())
            state['done'] = True
            (receipt/'SpeedCurveCoverageFailure.json').write_text(json.dumps(state['errors']), encoding='utf-8')
            unreal.unregister_slate_post_tick_callback(state['handle'])
        finally:
            state['busy'] = False
    state['handle'] = unreal.register_slate_post_tick_callback(tick)
