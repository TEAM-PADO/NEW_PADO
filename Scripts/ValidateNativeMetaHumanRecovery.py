"""Observe actual traversal input, native montage playback and leg articulation.

Runs the existing gameplay probe and records rendered frames and parent-space
joint rotations. Does not substitute an animation or implement traversal logic.
"""
import importlib.util
import json
import math
import traceback
from pathlib import Path

import unreal

ROOT = Path(unreal.Paths.project_dir()).resolve()
REPORT = ROOT/'Saved/MetaHumanNativeMigration/RecoveryAudit/Traversal'
BONES = ['pelvis', 'spine_03', 'upperarm_l', 'upperarm_r', 'thigh_l', 'calf_l', 'foot_l',
         'thigh_r', 'calf_r', 'foot_r', 'VB ik_foot_l', 'VB ik_foot_r']


def start(label='NativeMetaHumanRecovery', report=None):
    global REPORT
    if report is not None:
        REPORT = Path(report)
    REPORT.mkdir(parents=True, exist_ok=True)
    state_json = json.loads(unreal.TPSPortTestLibrary.capture_pie_state())
    world = next(w for w in state_json['worlds'] if w['net_mode'] == 'Standalone')
    pawn = unreal.find_object(None, next(p['path'] for p in world['pawns'] if p['locally_controlled']))
    mesh = pawn.get_editor_property('mesh')
    assert '/MHC/' in mesh.get_editor_property('skeletal_mesh_asset').get_path_name()
    old_fps = unreal.SystemLibrary.get_console_variable_float_value('t.OverrideFPS')
    old_blur = unreal.SystemLibrary.get_console_variable_int_value('r.MotionBlurQuality')
    unreal.SystemLibrary.execute_console_command(pawn, 't.OverrideFPS 30', pawn.get_controller())
    unreal.SystemLibrary.execute_console_command(pawn, 'r.MotionBlurQuality 0', pawn.get_controller())
    spec = importlib.util.spec_from_file_location('pd_original_traversal_probe', str(ROOT/'Scripts/TraversalProbe.py'))
    probe = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(probe)
    probe.start(label, only_cases=['Hurdle', 'Mantle', 'Climb', 'Vault'])
    state = {'rows': [], 'errors': [], 'done': False}
    unreal._pd_native_traversal_recovery = state

    def finish():
        unreal.SystemLibrary.execute_console_command(pawn, 't.OverrideFPS '+str(old_fps), pawn.get_controller())
        unreal.SystemLibrary.execute_console_command(pawn, 'r.MotionBlurQuality '+str(old_blur), pawn.get_controller())
        summaries = []
        for case in ['Hurdle', 'Mantle', 'Climb', 'Vault']:
            active = [r for r in state['rows'] if r['case'] == case and r['traversal']['active']]
            ranges = {}
            for bone in BONES:
                quats = [r['rotations'][bone] for r in active]
                ranges[bone] = max((math.degrees(2*math.acos(min(1.0, abs(sum(a*b for a,b in zip(quats[0], q)))))) for q in quats), default=0)
            playing = [r for r in active if r['montage']]
            summaries.append({'case': case, 'active_frames': len(active), 'joint_range_degrees': ranges,
                              'montage_stopped_cleanup_frames': len(active)-len(playing),
                              'native_montages_only': bool(playing) and all('/Player/Anims/MHC/' in r['montage'] for r in playing)})
        state['done'] = True
        result = {'errors': state['errors'], 'summaries': summaries, 'frames': state['rows'],
                  'limit': 'Joint articulation and preserved source data do not by themselves certify natural movement.'}
        (REPORT/'RuntimeArticulation.json').write_text(json.dumps(result, indent=2), encoding='utf-8')
        unreal.unregister_slate_post_tick_callback(state['handle'])
        print('NATIVE_TRAVERSAL_ARTICULATION_COMPLETE', len(state['rows']), state['errors'])

    def tick(_delta):
        try:
            if getattr(unreal, '_pd_suite_handle', None) is None:
                finish()
                return
            phase = unreal._pd_traversal_probe_state
            if phase['phase'] != 'running':
                return
            traversal = json.loads(unreal.PDTraversalEditorLibrary.capture_traversal_state(pawn))
            anim = mesh.get_anim_instance()
            montage = anim.get_current_active_montage()
            index = len(state['rows'])
            rotations = {}
            for bone in BONES:
                q = mesh.get_socket_transform(bone, unreal.RelativeTransformSpace.RTS_PARENT_BONE_SPACE).rotation
                rotations[bone] = [q.x, q.y, q.z, q.w]
            frame = 'frame_'+str(index).zfill(4)+'.png'
            unreal.SystemLibrary.execute_console_command(pawn, 'Shot filename='+str(REPORT/frame)+' -nosuffix', pawn.get_controller())
            state['rows'].append({'case': phase.get('case'), 'file': frame,
                                  'time': pawn.get_game_time_since_creation(), 'rotations': rotations,
                                  'montage': montage.get_path_name() if montage else '',
                                  'montage_position': anim.montage_get_position(montage) if montage else 0,
                                  'traversal': traversal})
        except Exception:
            state['errors'].append(traceback.format_exc())
            finish()
    state['handle'] = unreal.register_slate_post_tick_callback(tick)
    print('NATIVE_TRAVERSAL_ARTICULATION_STARTED')
