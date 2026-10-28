"""Production-input regression for grounded traversal exits and real air exits.

Runs host and autonomous owner in one listen-server PIE session. Writes evidence
under Saved only. Does not replace animations, suppress landings, or move the pawn
at the end of an action. Per-frame state is recorded by TraversalProbe.
"""
import importlib.util
import json
import traceback
from pathlib import Path

import unreal

ROOT = Path(unreal.Paths.project_dir()).resolve()
REPORT = ROOT/'Saved/MetaHumanNativeMigration/RecoveryAudit/TraversalHandoff'
CASES = ['Hurdle', 'Mantle', 'Climb', 'MantleInputBlendOut', 'ClimbInputBlendOut',
         'CancelClimb', 'Vault', 'Knockback', 'AfterKnockback', 'AirCatch']


def start(roles=('ListenServer', 'Client'), label_suffix='', report=None):
    global REPORT
    if report is not None:
        REPORT = Path(report)
    REPORT.mkdir(parents=True, exist_ok=True)
    assert not (REPORT/'Result.json').exists(), 'Preserve previous evidence; use a new report folder'
    worlds = json.loads(unreal.TPSPortTestLibrary.capture_pie_state())['worlds']
    host_world = next(w for w in worlds if w['net_mode'] == 'ListenServer')
    host = unreal.find_object(None, next(p['path'] for p in host_world['pawns'] if p['locally_controlled']))
    assert any(w['net_mode'] == 'Client' for w in worlds)
    components_before = [(unreal.find_object(None, p['path']), unreal.find_object(None, p['path']).get_component_by_class(unreal.PDTraversalComponent))
                         for w in worlds for p in w['pawns']]
    for name, value in {'IdleCameraPose': '(ArmLength=540,SocketOffset=(X=0,Y=0,Z=0),FieldOfView=45)',
                        'TraversalCameraArmExtension': '0',
                        'TraversalCameraSocketOffset': '(X=0,Y=0,Z=0)'}.items():
        data = json.loads(unreal.CURemoteLibrary.set_object_property_by_path(host.get_path_name(), name, value, False))
        assert data.get('success'), data
    boom = host.get_component_by_class(unreal.SpringArmComponent)
    # set_editor_property invokes PostEditChange on SCS components and reruns the
    # pawn's construction script, replacing replicated gameplay components in PIE.
    # These observation-only fields must use raw reflection or runtime setters.
    for name, value in {'bUsePawnControlRotation': 'False', 'bDoCollisionTest': 'False',
                        'bEnableCameraLag': 'False', 'TargetArmLength': '540',
                        'SocketOffset': '(X=0,Y=0,Z=0)'}.items():
        data = json.loads(unreal.CURemoteLibrary.set_object_property_by_path(boom.get_path_name(), name, value, False))
        assert data.get('success'), data
    boom.set_absolute(False, True, False)
    boom.set_world_rotation(unreal.Rotator(pitch=-12, yaw=70), False, True)
    host.get_component_by_class(unreal.CameraComponent).set_field_of_view(45)
    assert all(c and unreal.SystemLibrary.is_valid(c) and pawn.get_component_by_class(unreal.PDTraversalComponent) == c
               for pawn, c in components_before), 'Observation setup replaced a gameplay component'
    old_fps = unreal.SystemLibrary.get_console_variable_float_value('t.OverrideFPS')
    unreal.SystemLibrary.execute_console_command(host, 't.OverrideFPS 30', host.get_controller())
    spec = importlib.util.spec_from_file_location('pd_handoff_probe', str(ROOT/'Scripts/TraversalProbe.py'))
    probe = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(probe)
    state = {'role': roles[0], 'done': False, 'frames': [], 'errors': [], 'capture_at': -1.0, 'role_index': 0}
    unreal._pd_handoff_review = state
    def begin_role():
        label = 'Handoff'+('Host' if state['role'] == 'ListenServer' else 'Client')+label_suffix
        probe.start(label, only_cases=CASES, sample_interval=0, owner_mode=state['role'])
    begin_role()

    def finish():
        state['done'] = True
        unreal.SystemLibrary.execute_console_command(host, 't.OverrideFPS '+str(old_fps), host.get_controller())
        (REPORT/'Result.json').write_text(json.dumps({k: state[k] for k in ['role', 'done', 'frames', 'errors']}, indent=2), encoding='utf-8')
        unreal.unregister_slate_post_tick_callback(state['handle'])
        print('TRAVERSAL_HANDOFF_REVIEW_FINISHED', len(state['frames']), state['errors'])

    def tick(_delta):
        if state.get('busy'):
            return
        state['busy'] = True
        try:
            if getattr(unreal, '_pd_suite_handle', None) is None:
                if state['role_index']+1 < len(roles):
                    state['role_index'] += 1
                    state['role'] = roles[state['role_index']]
                    begin_role()
                else:
                    finish()
                    return
            phase = getattr(unreal, '_pd_traversal_probe_state', {})
            now = host.get_game_time_since_creation()
            case = phase.get('case', '')
            elapsed = now-phase.get('started', now)
            # Render a bounded sequence around the grounded handoff, including its
            # lead-in and follow-through. State still records every game frame.
            if (state['role'] != 'ListenServer' or phase.get('phase') != 'running'
                    or case not in ['Hurdle', 'Mantle', 'Climb']
                    or elapsed < {'Hurdle': .8, 'Mantle': 1.0, 'Climb': 1.6}[case]
                    or elapsed > {'Hurdle': 2.2, 'Mantle': 2.7, 'Climb': 3.5}[case]
                    or now-state['capture_at'] < .1):
                return
            state['capture_at'] = now
            frame = 'frame_'+str(len(state['frames'])).zfill(4)+'.png'
            unreal.SystemLibrary.execute_console_command(host, 'Shot filename='+str(REPORT/frame)+' -nosuffix', host.get_controller())
            state['frames'].append({'file': frame, 'case': case, 't': elapsed,
                'state': json.loads(unreal.PDTraversalEditorLibrary.capture_traversal_state(host))})
        except Exception:
            state['errors'].append(traceback.format_exc())
            finish()
        finally:
            state['busy'] = False
    state['handle'] = unreal.register_slate_post_tick_callback(tick)
    print('TRAVERSAL_HANDOFF_REVIEW_STARTED')
