"""Opt-in PIE input/animation recorder. Execute through Narsha MCP, then call start(config).

Only live PIE input/actors are touched. This module does not start PIE, save assets,
replace the player, change a Chooser, or evaluate a Pose Search query itself.
"""
import json
import math
import time
from pathlib import Path
import unreal

OUTPUT_ROOT = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir())) / 'CrouchActionExit/20261015'
STATE_PROPERTIES = (
    'MovementMode', 'MovementState', 'RotationMode', 'Gait', 'Stance', 'MovementStyle', 'MovementDirection',
    'StateMachineState', 'Speed2D', 'HasVelocity', 'HasAcceleration', 'AccelerationAmount',
    'TargetRotationDelta', 'OffsetRootBoneEnabled', 'FootPlacementMode', 'LocomotionSetup',
    'UseExperimentalStateMachine', 'UseThreadSafeUpdateAnimation', 'MMDatabaseLOD',
    'HeldPose', 'AimState', 'bAiming', 'AimYaw', 'AimPitch', 'TPSAimWeight', 'TPSLeftHandIKWeight',
)
BONES = ('root', 'pelvis', 'spine_03', 'head', 'thigh_l', 'calf_l', 'foot_l', 'ball_l',
         'thigh_r', 'calf_r', 'foot_r', 'ball_r', 'hand_l', 'hand_r')
CURVES = ('MovingTraversal', 'DisableLegIK', 'DisableLeftLegIK', 'DisableRightLegIK',
          'FootPlanted_L', 'FootPlanted_R', 'Enable_FootIK_L', 'Enable_FootIK_R')


def _property(obj, name, default=None):
    try:
        return obj.get_editor_property(name)
    except Exception:
        return default


def _path(obj):
    return obj.get_path_name() if obj else None


def _vector(value):
    return [round(float(value.x), 5), round(float(value.y), 5), round(float(value.z), 5)]


def _scalar(value):
    if value is None or isinstance(value, (bool, int, float, str)):
        return value
    return str(value)


def discover():
    """Read-only, useful before choosing a live pawn and its peer instances."""
    result = []
    for world in unreal.EditorLevelLibrary.get_pie_worlds(True):
        for pawn in unreal.GameplayStatics.get_all_actors_of_class(world, unreal.Character):
            mesh = pawn.get_component_by_class(unreal.SkeletalMeshComponent)
            anim = mesh.get_anim_instance() if mesh else None
            state = _property(pawn, 'PlayerState')
            result.append({
                'world': _path(world), 'pawn': _path(pawn), 'class': _path(pawn.get_class()),
                'role': str(pawn.get_local_role()), 'local': pawn.is_locally_controlled(),
                'player_id': _property(state, 'PlayerId') if state else None,
                'anim': _path(anim.get_class()) if anim else None,
            })
    print(json.dumps(result, ensure_ascii=False))
    return result


def stop():
    """Stop only this recorder's inputs/callback; never stop the user's PIE session."""
    session = getattr(unreal, '_animation_completion_probe', None)
    if session:
        session['finish']('stopped')


def start(config):
    """Required: expected_project, label, pawn_path, actions, stages.

    actions maps move/walk/sprint/crouch/jump/aim to exact InputAction paths.
    stages is a list of {name,duration,input:{action:[x,y,z]},view_yaw?,expect?}.
    Input is actual EnhancedInput injection, including native processing next tick.
    Omitting a previously held action releases it. Boolean values are [1,0,0].
    'expect' may specify crouched/falling/min_speed/max_speed/selection_required.
    Optional observe_paths restricts network peers; otherwise same PlayerId is used.
    Optional sample_hz=20. Optional curve_names overrides CURVES.
    Original source toggles require pulse stages; do not pretend hold/release has
    identical semantics until the original input bindings have been inspected.
    """
    assert getattr(unreal, '_animation_completion_probe', None) is None, 'Recorder already running'
    expected = Path(config['expected_project']).resolve()
    actual = Path(unreal.Paths.project_dir()).resolve()
    assert str(expected).casefold() == str(actual).casefold(), (str(expected), str(actual))
    label = config['label']
    assert label and all(c.isalnum() or c in '_-' for c in label), 'Unsafe label'
    output = OUTPUT_ROOT / label
    output.mkdir(parents=True, exist_ok=True)
    assert not (output / 'Result.json').exists(), 'Use a fresh label, preserve prior evidence'
    pawn = unreal.find_object(None, config['pawn_path'])
    assert pawn and pawn.is_locally_controlled(), 'Must drive a live local PIE pawn'
    assert 'UEDPIE_' in pawn.get_path_name(), 'Recorder is PIE-only'
    controller = pawn.get_controller()
    assert controller, 'Local controller unavailable'
    observation_camera=unreal.find_object(None,config['camera_path']) if config.get('camera_path') else None
    subsystem = unreal.get_default_object(unreal.load_class(None, '/Script/Engine.SubsystemBlueprintLibrary')).call_method(
        'GetLocalPlayerSubsystem', args=(controller, unreal.EnhancedInputLocalPlayerSubsystem.static_class()))
    assert subsystem, 'EnhancedInput local player subsystem unavailable'
    actions = {name: unreal.load_asset(path) for name, path in config['actions'].items()}
    assert all(actions.values()), 'An InputAction did not load'
    stages = list(config['stages'])
    assert stages and all(s['duration'] > 0 for s in stages), 'Empty/invalid stages'
    identity = _property(_property(pawn, 'PlayerState'), 'PlayerId')
    observations = []
    requested_paths = config.get('observe_paths')
    for info in discover():
        if requested_paths and info['pawn'] not in requested_paths:
            continue
        if not requested_paths and info['pawn'] != _path(pawn) and (identity is None or info['player_id'] != identity):
            continue
        actor = unreal.find_object(None, info['pawn'])
        mesh = actor.get_component_by_class(unreal.SkeletalMeshComponent)
        anim = mesh.get_anim_instance()
        assert anim, 'Peer has no animation instance: ' + info['pawn']
        observations.append((info, actor, mesh, anim))
    assert observations, 'No observation peers'
    supported_properties = {}
    for info, _, _, anim in observations:
        supported_properties[info['pawn']] = [name for name in STATE_PROPERTIES
                                             if _property(anim, name) is not None]
    (output / 'Configuration.json').write_text(json.dumps({
        'config': config, 'project': str(actual), 'peers': [p[0] for p in observations],
        'available_properties': supported_properties,
        'notes': ['Selected result is observed; the recorder never runs a search query.',
                  'Foot velocities are measurements, not proof of visual foot sliding.',
                  'Curve values of absent curves are zero; validate curve existence separately.'],
    }, ensure_ascii=False, indent=2), encoding='utf-8')
    samples = []
    result = {'label': label, 'project': str(actual), 'cases': [], 'errors': [], 'status': 'running'}
    state = {'index': -1, 'stage_at': None, 'sample_at': -1., 'active': set(), 'values': {}, 'finished': False,
             'screenshot_done': False}
    started = float(pawn.get_game_time_since_creation())
    interval = 1.0 / config.get('sample_hz', 20)
    before_rotation = controller.get_control_rotation()

    def inject(values):
        for name in state['active'] - set(values):
            subsystem.inject_input_vector_for_action(actions[name], unreal.Vector(), [], [])
        state['active'] = set(values)
        state['values'] = values

    def snapshot(elapsed, case_elapsed):
        record = {'t': round(elapsed, 5), 'stage_t': round(case_elapsed, 5),
                  'case': stages[state['index']]['name'], 'peers': []}
        for info, actor, mesh, anim in observations:
            selected = _property(anim, 'CurrentSelectedAnim')
            database = _property(anim, 'CurrentSelectedDatabase')
            candidates = _property(anim, 'ValidDatabases', [])
            movement = actor.get_component_by_class(unreal.CharacterMovementComponent)
            velocity = actor.get_velocity()
            props = {name: _scalar(_property(anim, name)) for name in supported_properties[info['pawn']]}
            body = {
                'pawn': info['pawn'], 'role': info['role'], 'local': info['local'], 'world': info['world'],
                'location': _vector(actor.get_actor_location()), 'velocity': _vector(velocity),
                'yaw': float(actor.get_actor_rotation().yaw),
                'speed': math.hypot(velocity.x, velocity.y),
                'crouched': bool(_property(actor, 'bIsCrouched', _property(actor, 'is_crouched', False))),
                'wants_crouch': bool(_property(movement, 'bWantsToCrouch', False)),
                'falling': movement.is_falling(), 'movement_mode': str(_property(movement, 'MovementMode')),
                'custom_mode_active': _property(movement, 'MovementMode') == unreal.MovementMode.MOVE_CUSTOM,
                'sliding': bool(movement.is_sliding()) if hasattr(movement, 'is_sliding') else False,
                'slide_elapsed': float(movement.get_slide_elapsed_time()) if hasattr(movement, 'get_slide_elapsed_time') else 0.,
                'selected_animation': _path(selected), 'selected_database': _path(database),
                'candidate_databases': [_path(d) for d in candidates],
                'database_tags': [str(x) for x in _property(anim, 'CurrentDatabaseTags', [])],
                'montage': _path(anim.get_current_active_montage()), 'properties': props,
                'bones_world': {bone: _vector(mesh.get_socket_location(bone)) for bone in config.get('bone_names', BONES)
                                if mesh.get_bone_index(bone) != -1},
                'curves': {curve: float(anim.get_curve_value(curve))
                           for curve in config.get('curve_names', CURVES)},
            }
            if config.get('capture_camera') and info['local']:
                boom=actor.get_component_by_class(unreal.SpringArmComponent)
                camera=actor.get_component_by_class(unreal.CameraComponent)
                body['camera']={'location':_vector(camera.get_world_location()),
                    'pivot':_vector(boom.get_world_location()+boom.get_editor_property('target_offset')),
                    'target_offset':_vector(boom.get_editor_property('target_offset')),
                    'socket_offset':_vector(boom.get_editor_property('socket_offset')),
                    'fov':float(camera.get_editor_property('field_of_view'))}
                manager=_property(actor.get_controller(), 'PlayerCameraManager')
                if manager:
                    body['camera']['view_location']=_vector(manager.get_camera_location())
            if config.get('capture_combat'):
                body['hand_rotations_world']={bone:[float(getattr(mesh.get_socket_rotation(bone),axis)) for axis in ('pitch','yaw','roll')] for bone in ('hand_l','hand_r') if mesh.get_bone_index(bone)!=-1}
                held=actor.get_component_by_class(unreal.PDHeldItemComponent)
                item=held.get_held_item() if held else None
                magazine=item.get_magazine_component() if item else None
                body['combat']={'item':_path(item),'definition':_path(item.get_item_definition()) if item else None,
                    'ammo':magazine.get_current_magazine_ammo() if magazine else None,
                    'capacity':magazine.get_magazine_capacity() if magazine else None,
                    'reloading':magazine.is_reloading() if magazine else False,
                    'hands_blocked':held.are_hands_blocked() if held else None}
            record['peers'].append(body)
        samples.append(record)

    def finish_case():
        stage = stages[state['index']]
        records = [s for s in samples if s['case'] == stage['name']]
        # Use settled observations for state assertions; retain every transient sample in JSONL.
        settled = [s for s in records if s['stage_t'] >= min(.5, stage['duration'] * .4)]
        own = [p for s in settled for p in s['peers'] if p['pawn'] == config['pawn_path']]
        expected = stage.get('expect', {})
        failures = []
        for key in ('crouched', 'falling', 'sliding', 'custom_mode_active'):
            if key in expected and not any(p[key] == expected[key] for p in own):
                failures.append(key + ' expected state was never observed')
        for name,wanted in expected.get('properties_contain',{}).items():
            if not any(wanted in str(p['properties'].get(name,'')) for p in own):
                failures.append(name+' expected '+wanted+' was never observed')
        if 'min_speed' in expected and not any(p['speed'] >= expected['min_speed'] for p in own):
            failures.append('Expected movement speed was never reached')
        if 'max_speed' in expected and own and own[-1]['speed'] > expected['max_speed']:
            failures.append('Final speed exceeds expected stop tolerance')
        if expected.get('database_contains') and not any(expected['database_contains'] in (p['selected_database'] or '') for p in own):
            failures.append('Required database was not selected: ' + expected['database_contains'])
        if expected.get('selection_required', True) and own and not any(p['selected_animation'] and p['selected_database'] for p in own):
            failures.append('No Motion Matching result observed')
        if not own and not expected.get('pulse_only',False):
            failures.append('No settled owner samples')
        finite = all(math.isfinite(v) for s in records for p in s['peers']
                     for v in p['location'] + p['velocity'])
        if not finite:
            failures.append('Non-finite actor transform or velocity')
        summary = {'name': stage['name'], 'samples': len(records), 'passed': not failures,
                   'failures': failures, 'peer_summaries': []}
        for info, _, _, _ in observations:
            rows = [p for s in settled for p in s['peers'] if p['pawn'] == info['pawn']]
            summary['peer_summaries'].append({
                'pawn': info['pawn'], 'local': info['local'], 'role': info['role'], 'samples': len(rows),
                'selected_animations': sorted({p['selected_animation'] for p in rows if p['selected_animation']}),
                'selected_databases': sorted({p['selected_database'] for p in rows if p['selected_database']}),
                'candidate_databases': sorted({d for p in rows for d in p['candidate_databases']}),
                'max_speed': max((p['speed'] for p in rows), default=0),
                'crouch_seen': any(p['crouched'] for p in rows), 'fall_seen': any(p['falling'] for p in rows),
                'missing_selection_samples': sum(not p['selected_animation'] or not p['selected_database'] for p in rows),
                'final_location': rows[-1]['location'] if rows else None,
            })
        result['cases'].append(summary)
        (output / 'Progress.json').write_text(json.dumps(result, ensure_ascii=False, indent=2), encoding='utf-8')
        print('ANIMATION_COMPLETION_CASE', label, stage['name'], not failures)

    def finish(status):
        if state['finished']:
            return
        state['finished'] = True
        inject({})
        controller.set_control_rotation(before_rotation)
        result['status'] = status
        result['passed'] = status == 'completed' and not result['errors'] and all(c['passed'] for c in result['cases'])
        (output / 'Samples.jsonl').write_text('\n'.join(json.dumps(s, ensure_ascii=False) for s in samples), encoding='utf-8')
        (output / 'Result.json').write_text(json.dumps(result, ensure_ascii=False, indent=2), encoding='utf-8')
        handle = unreal._animation_completion_probe['handle']
        unreal.unregister_slate_post_tick_callback(handle)
        unreal._animation_completion_probe = None
        print('ANIMATION_COMPLETION_FINISHED', label, result['passed'], str(output))

    def tick(_delta):
        try:
            elapsed = float(pawn.get_game_time_since_creation()) - started
            if state['index'] < 0 or elapsed - state['stage_at'] >= stages[state['index']]['duration']:
                if state['index'] >= 0:
                    finish_case()
                state['index'] += 1
                if state['index'] == len(stages):
                    finish('completed')
                    return
                stage = stages[state['index']]
                state['stage_at'] = elapsed
                state['screenshot_done'] = False
                if 'view_yaw' in stage:
                    controller.set_control_rotation(unreal.Rotator(pitch=stage.get('view_pitch', 0), yaw=stage['view_yaw']))
                inject(stage.get('input', {}))
                print('ANIMATION_COMPLETION_STAGE', label, stage['name'])
            stage = stages[state['index']]
            # FInputActionValue has no reflected fields. Keep its construction in native
            # code through the vector overload instead of round-tripping that struct in Python.
            for name, xyz in state['values'].items():
                subsystem.inject_input_vector_for_action(actions[name], unreal.Vector(*xyz), [], [])
            if observation_camera:
                target=pawn.get_actor_location()+unreal.Vector(0,0,0)
                camera_location=target+unreal.Vector(-450,-450,230)
                observation_camera.set_actor_location_and_rotation(camera_location,
                    unreal.MathLibrary.find_look_at_rotation(camera_location,target),False,True)
            if (not state['screenshot_done'] and stage['name'] in config.get('screenshot_stages', [])
                    and elapsed - state['stage_at'] >= stage['duration'] * .6):
                screenshot = str(output / (stage['name'] + '.png')).replace('\\', '/')
                unreal.SystemLibrary.execute_console_command(pawn, 'HighResShot 1280x720 filename="' + screenshot + '"', controller)
                state['screenshot_done'] = True
            if elapsed - state['sample_at'] >= interval:
                snapshot(elapsed, elapsed - state['stage_at'])
                state['sample_at'] = elapsed
        except Exception as error:
            result['errors'].append(repr(error))
            finish('error')

    handle = unreal.register_slate_post_tick_callback(tick)
    unreal._animation_completion_probe = {'handle': handle, 'finish': finish, 'output': str(output)}
    print('ANIMATION_COMPLETION_STARTED', label, len(observations), 'peers')
    return str(output)
