"""Actual production-controller inputs on a transient flat PIE fixture.

Use start(label) through Narsha MCP in standalone or dedicated-server PIE. The
recorder saves actor/animation/actual-camera samples without modifying game assets.
"""
import json
import runpy
from pathlib import Path
import unreal

ROOT = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())).resolve()


def start(label, stop_after=None, recording_options=None, start_from=None, owner_mode=None):
    assert ROOT == Path(__file__).resolve().parents[1]
    captured = json.loads(unreal.TPSPortTestLibrary.capture_pie_state())
    worlds = captured['worlds']
    chosen = next(w for w in worlds if w['net_mode'] == owner_mode) if owner_mode else next((w for w in worlds if w['net_mode'] == 'Client'), worlds[0])
    own_info = next(p for p in chosen['pawns'] if p['locally_controlled'])
    owner = unreal.find_object(None, own_info['path'])
    identity = owner.get_editor_property('PlayerState').get_editor_property('PlayerId')
    peers, authority = [], None
    for w in worlds:
        for p in w['pawns']:
            actor = unreal.find_object(None, p['path'])
            if actor.get_editor_property('PlayerState').get_editor_property('PlayerId') == identity:
                peers.append(actor.get_path_name())
                if w['net_mode'] in ('Standalone', 'DedicatedServer', 'ListenServer'):
                    authority = actor
            elif w['net_mode'] in ('Standalone', 'DedicatedServer', 'ListenServer'):
                actor.set_actor_location(unreal.Vector(-7000, -7000, 10100), False, True)
    assert authority and peers
    statics = unreal.get_default_object(unreal.GameplayStatics)
    for world in unreal.EditorLevelLibrary.get_pie_worlds(True):
        transform = unreal.Transform(location=unreal.Vector(0, 0, 9990), scale=unreal.Vector(200, 200, .2))
        floor = statics.call_method('BeginDeferredActorSpawnFromClass', args=(world, unreal.StaticMeshActor.static_class(),
            transform, unreal.SpawnActorCollisionHandlingMethod.ALWAYS_SPAWN, None, unreal.SpawnActorScaleMethod.MULTIPLY_WITH_ROOT))
        mesh = floor.get_component_by_class(unreal.StaticMeshComponent)
        mesh.set_mobility(unreal.ComponentMobility.MOVABLE)
        assert mesh.set_static_mesh(unreal.load_asset('/Engine/BasicShapes/Cube'))
        mesh.set_collision_profile_name('BlockAll')
        mesh.set_mobility(unreal.ComponentMobility.STATIC)
        statics.call_method('FinishSpawningActor', args=(floor, transform, unreal.SpawnActorScaleMethod.MULTIPLY_WITH_ROOT))
    authority.get_component_by_class(unreal.CharacterMovementComponent).stop_movement_immediately()
    authority.set_actor_location_and_rotation(unreal.Vector(0, 0, 10100), unreal.Rotator(), False, True)
    controller = owner.get_controller()
    controller.reset_ignore_input_flags()
    controller.set_control_rotation(unreal.Rotator())
    actions = {name: controller.get_editor_property(prop).get_path_name() for name, prop in {
        'move': 'MoveAction', 'walk': 'WalkAction', 'sprint': 'SprintAction',
        'crouch': 'CrouchAction', 'jump': 'JumpAction'}.items()}
    stages = []

    def stage(name, seconds, move=None, walk=False, sprint=False, crouch=False, jump=False, expect=None, yaw=None):
        values = {}
        if move is not None:
            values['move'] = [move[0], move[1], 0]
        for key, enabled in [('walk', walk), ('sprint', sprint), ('crouch', crouch), ('jump', jump)]:
            if enabled:
                values[key] = [1, 0, 0]
        record = {'name': name, 'duration': seconds, 'input': values, 'expect': expect or {}}
        if seconds < .3:
            record['expect']['pulse_only'] = True
        if yaw is not None:
            record['view_yaw'] = yaw
        stages.append(record)

    stage('Idle', 1.5, expect={'max_speed': 10})
    stage('WalkStart', 2, (0, 1), walk=True, expect={'min_speed': 100})
    stage('WalkArc', 1.5, (-.5, 1), walk=True, expect={'min_speed': 100})
    stage('WalkReverse', 1.5, (0, -1), walk=True, expect={'min_speed': 100})
    stage('WalkStop', 1.3, expect={'max_speed': 10})
    stage('RunStart', 2, (0, 1), expect={'min_speed': 300})
    stage('RunTurn', 1.5, (1, 0), expect={'min_speed': 300})
    stage('RunReverse', 1.5, (0, -1), expect={'min_speed': 300})
    stage('RunStop', 1.3, expect={'max_speed': 10})
    stage('SprintStart', 2, (0, 1), sprint=True, expect={'min_speed': 450})
    stage('SprintTurn', 1.5, (0, 1), sprint=True, yaw=90, expect={'min_speed': 450})
    stage('SprintToRun', 1.5, (0, 1), expect={'min_speed': 300})
    stage('RunToWalk', 1.5, (0, 1), walk=True, expect={'min_speed': 100})
    stage('WalkToRun', 1.5, (0, 1), expect={'min_speed': 300})
    stage('StopBeforeCrouch', 1.3, expect={'max_speed': 10})
    stage('CrouchPressHold', 1.2, crouch=True, expect={'crouched': True, 'sliding': False})
    stage('CrouchReleasedRetained', .8, expect={'crouched': True})
    stage('CrouchMove', 2, (0, 1), expect={'crouched': True, 'min_speed': 100, 'sliding': False})
    stage('CrouchPrism', 1.5, (1, 1), expect={'crouched': True, 'min_speed': 100})
    stage('CrouchReverse', 1.5, (0, -1), expect={'crouched': True, 'min_speed': 100})
    stage('CrouchStop', 1.3, expect={'crouched': True, 'max_speed': 10})
    stage('StandPress', .2, crouch=True)
    stage('StandReleased', 1, expect={'crouched': False})
    stage('JumpPress', .12, jump=True)
    stage('JumpAir', .45, expect={'falling': True})
    stage('Landed', 1.8, expect={'falling': False, 'max_speed': 10})
    stage('SprintCrouchApproach', 2, (0, 1), sprint=True, expect={'min_speed': 450})
    stage('SprintCrouchToggleOn', 1, (0, 1), sprint=True, crouch=True,
          expect={'crouched': True, 'max_speed': 160, 'custom_mode_active': False})
    stage('SprintCrouchReleasedRetained', 1.2, (0, 1), sprint=True,
          expect={'crouched': True, 'max_speed': 160, 'custom_mode_active': False})
    stage('SprintCrouchStop', 1.2, expect={'max_speed': 10, 'crouched': True})
    stage('CrouchToSprint', 1.5, (0, 1), sprint=True, expect={'crouched': False, 'min_speed': 450})
    stage('SprintAutoExitReleased', 1.2, expect={'crouched': False, 'max_speed': 10})
    stage('RecrouchForJump', .2, crouch=True)
    stage('RecrouchForJumpSettled', .8, expect={'crouched': True})
    stage('JumpFromCrouchPress', .15, jump=True)
    stage('JumpFromCrouchAir', .45, expect={'crouched': False, 'falling': True})
    stage('JumpFromCrouchLanded', 1.8, expect={'crouched': False, 'falling': False, 'max_speed': 10})
    stage('RapidCrouchOn', .15, crouch=True)
    stage('RapidCrouchReleased', .15)
    stage('RapidSprintOn', .15, sprint=True)
    stage('RapidSprintReleased', .15)
    stage('RapidRecrouch', .15, crouch=True)
    stage('RapidRecrouchReleased', .15)
    stage('RapidSprintRepress', .15, sprint=True)
    stage('RapidFinalSettled', 1, expect={'crouched': False})
    stage('FinalStop', 2, expect={'max_speed': 10, 'sliding': False, 'crouched': False})
    if stop_after is not None:
        stages = stages[:next(i for i, value in enumerate(stages) if value['name'] == stop_after)+1]
    if start_from is not None:
        stages = stages[next(i for i, value in enumerate(stages) if value['name'] == start_from):]
    config = {'label': label, 'expected_project': str(ROOT), 'pawn_path': owner.get_path_name(),
              'observe_paths': peers, 'actions': actions, 'stages': stages, 'sample_hz': 120,
              'bone_names': [], 'curve_names': [], 'capture_camera': True, 'screenshot_stages': []}
    config.update(recording_options or {})
    module = runpy.run_path(str(ROOT / 'Scripts/RecordGASPPlayerMotion.py'))
    return module['start'](config)
