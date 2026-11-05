"""Finish interrupted motion checks with sparse captures and the existing camera.

Uses existing production-input probes. Nothing is saved to Content. Rendered
samples and numeric motion checks establish bounded coverage, not whole-bank
artistic acceptance. The interrupted high-frequency capture remains failed.
"""
import importlib.util
import json
import traceback
from pathlib import Path

import unreal

ROOT = Path(unreal.Paths.project_dir()).resolve()
REPORT = ROOT/'Saved/MetaHumanNativeMigration/RecoveryAudit/FinishedReview'


def module(name):
    spec = importlib.util.spec_from_file_location(name, str(ROOT/'Scripts'/(name+'.py')))
    value = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(value)
    return value


def start():
    REPORT.mkdir(parents=True, exist_ok=True)
    assert not (REPORT/'Result.json').exists(), 'Preserve completed review evidence'
    state_json = json.loads(unreal.TPSPortTestLibrary.capture_pie_state())
    world = next(w for w in state_json['worlds'] if w['net_mode'] == 'Standalone')
    pawn = unreal.find_object(None, next(p['path'] for p in world['pawns'] if p['locally_controlled']))
    controller = pawn.get_controller()
    # Editor scripting restricts EditDefaultsOnly fields on instances. Apply the
    # temporary observation pose through the project's existing property bridge.
    for name, value in {'IdleCameraPose': '(ArmLength=540,SocketOffset=(X=0,Y=0,Z=0),FieldOfView=45)',
                        'TraversalCameraArmExtension': '0',
                        'TraversalCameraSocketOffset': '(X=0,Y=0,Z=0)'}.items():
        response = json.loads(unreal.CURemoteLibrary.set_object_property_by_path(pawn.get_path_name(), name, value, False))
        assert response.get('success'), response
    boom = pawn.get_component_by_class(unreal.SpringArmComponent)
    camera = pawn.get_component_by_class(unreal.CameraComponent)
    for name, value in {'bUsePawnControlRotation': 'False', 'bDoCollisionTest': 'False',
                        'bEnableCameraLag': 'False', 'TargetArmLength': '540',
                        'TargetOffset': '(X=0,Y=0,Z=0)', 'SocketOffset': '(X=0,Y=0,Z=0)'}.items():
        # Editor component setters rerun SCS and replace replicated components in PIE.
        response = json.loads(unreal.CURemoteLibrary.set_object_property_by_path(boom.get_path_name(), name, value, False))
        assert response.get('success'), response
    boom.set_absolute(False, True, False)
    boom.set_world_rotation(unreal.Rotator(pitch=-12, yaw=70), False, True)
    camera.set_field_of_view(45)
    old_fps = unreal.SystemLibrary.get_console_variable_float_value('t.OverrideFPS')
    unreal.SystemLibrary.execute_console_command(pawn, 't.OverrideFPS 15', controller)
    module('TraversalProbe').start('NativeMetaHumanFinish', only_cases=['Hurdle', 'Mantle', 'Climb', 'Vault'])
    state = {'phase': 'traversal', 'frames': [], 'errors': [], 'done': False, 'capture_at': -1.0}
    unreal._pd_native_finish_review = state
    mesh = pawn.get_editor_property('mesh')

    def finish():
        state['done'] = True
        unreal.SystemLibrary.execute_console_command(pawn, 't.OverrideFPS '+str(old_fps), controller)
        output = {key: state[key] for key in ['phase', 'frames', 'errors', 'done']}
        output['coverage_limit'] = 'Sparse rendered samples plus input/pose recording do not certify every animation or all visual transitions.'
        (REPORT/'Result.json').write_text(json.dumps(output, indent=2), encoding='utf-8')
        unreal.unregister_slate_post_tick_callback(state['handle'])
        print('NATIVE_FINISH_REVIEW_COMPLETE', len(state['frames']), state['errors'])

    def tick(_delta):
        if state.get('busy'):
            return
        state['busy'] = True
        try:
            if not unreal.SystemLibrary.is_valid(pawn):
                raise RuntimeError('PIE pawn disappeared before review completion')
            if state['phase'] == 'traversal':
                if getattr(unreal, '_pd_suite_handle', None) is None:
                    options = {'sample_hz': 30, 'bone_names': ['pelvis', 'spine_03', 'head', 'thigh_l', 'calf_l',
                        'foot_l', 'ball_l', 'thigh_r', 'calf_r', 'foot_r', 'ball_r', 'hand_l', 'hand_r'],
                        'curve_names': ['MoveData_Speed', 'Enable_Warping', 'contact_l', 'contact_r']}
                    state['recording_output'] = module('VerifyGASPPlayerConnection').start('NativeMetaHumanFinish', stop_after='Landed', recording_options=options)
                    state['phase'] = 'locomotion'
                stage = getattr(unreal, '_pd_traversal_probe_state', {}).get('case', '')
            else:
                if getattr(unreal, '_animation_completion_probe', None) is None:
                    finish()
                    return
                stage = 'locomotion'
            time = pawn.get_game_time_since_creation()
            if time-state['capture_at'] < .2:
                return
            state['capture_at'] = time
            frame = 'frame_'+str(len(state['frames'])).zfill(4)+'.png'
            unreal.SystemLibrary.execute_console_command(pawn, 'Shot filename='+str(REPORT/frame)+' -nosuffix', controller)
            anim = mesh.get_anim_instance()
            montage = anim.get_current_active_montage()
            state['frames'].append({'file': frame, 'time': time, 'phase': state['phase'], 'case': stage,
                'montage': montage.get_path_name() if montage else '',
                'montage_position': anim.montage_get_position(montage) if montage else 0,
                'rotations': {bone: str(mesh.get_socket_transform(bone, unreal.RelativeTransformSpace.RTS_PARENT_BONE_SPACE).rotation)
                    for bone in ['pelvis', 'spine_03', 'thigh_l', 'calf_l', 'foot_l', 'thigh_r', 'calf_r', 'foot_r']}})
        except Exception:
            state['errors'].append(traceback.format_exc())
            finish()
        finally:
            state['busy'] = False
    state['handle'] = unreal.register_slate_post_tick_callback(tick)
    print('NATIVE_FINISH_REVIEW_STARTED')
