"""Editor checks for effective defaults, direct native parents and retired references."""
import json
from pathlib import Path
import unreal

ROOT = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()))
FOLDER = ROOT / 'Saved/TPSMigration/InheritanceConsolidation'
PLAYER = '/Game/PADO/Player/BP_PADOPlayer'
GAME_MODE = '/Game/PADO/Player/BP_PADOGameMode'
ANIM = '/Game/PADO/Player/ABP_PADOPlayer'
OLD_ANIM = '/Game/PADO/GASP/TPS/Animation/ABP_TPSPlayer'
RETIRED = ['/Game/PADO/GASP/Blueprints/SandboxCharacter_CMC_ABP', OLD_ANIM,
           '/Game/PADO/GASP/TPS/Blueprints/BP_TPSPlayer', '/Game/PADO/GASP/TPS/Blueprints/BP_TPSGameMode']


def value(v):
    if isinstance(v, (bool, int, float, str)) or v is None:
        return v
    if isinstance(v, unreal.Object):
        return v.get_path_name()
    if isinstance(v, unreal.StructBase):
        return v.export_text()
    return str(v)


def fields(obj, names):
    return {name: value(obj.get_editor_property(name)) for name in names}


def snapshot(anim_path):
    player = unreal.get_default_object(unreal.load_asset(PLAYER).generated_class())
    mesh = player.get_editor_property('mesh')
    movement = player.get_editor_property('character_movement')
    boom = player.get_editor_property('camera_boom')
    camera = player.get_editor_property('follow_camera')
    capsule = player.get_editor_property('capsule_component')
    anim = unreal.get_default_object(unreal.load_asset(anim_path).generated_class())
    mode = unreal.get_default_object(unreal.load_asset(GAME_MODE).generated_class())
    return {
        'player': fields(player, ['animation_profile', 'input_mapping', 'mapping_priority', 'move_action', 'look_action',
                                 'gamepad_look_action', 'gamepad_look_rate', 'jump_action', 'aim_action', 'sprint_action', 'walk_action', 'crouch_action',
                                 'replicates', 'use_controller_rotation_pitch', 'use_controller_rotation_yaw', 'use_controller_rotation_roll']),
        'mesh': fields(mesh, ['skeletal_mesh_asset', 'anim_class', 'relative_location', 'relative_rotation', 'relative_scale3d',
                             'visibility_based_anim_tick_option', 'animation_mode']),
        'movement': fields(movement, ['max_walk_speed', 'max_walk_speed_crouched', 'max_acceleration', 'braking_deceleration_walking',
                                     'jump_z_velocity', 'air_control', 'gravity_scale', 'orient_rotation_to_movement', 'use_controller_desired_rotation',
                                     'rotation_rate', 'nav_agent_props']),
        'boom': fields(boom, ['target_arm_length', 'socket_offset', 'target_offset', 'use_pawn_control_rotation',
                             'enable_camera_lag', 'camera_lag_speed', 'do_collision_test']),
        'camera': fields(camera, ['field_of_view', 'use_pawn_control_rotation', 'relative_location', 'relative_rotation']),
        'capsule': fields(capsule, ['capsule_radius', 'capsule_half_height']),
        'anim': fields(anim, ['heavy_land_speed_threshold', 'offset_root_bone_enabled', 'use_experimental_state_machine',
                             'use_thread_safe_update_animation', 'locomotion_setup', 'foot_placement_mode', 'strafe_offset_animation',
                             'plant_settings_default', 'plant_settings_stops', 'interpolation_settings_default', 'interpolation_settings_stops',
                             'trajectory_generation_data_idle', 'trajectory_generation_data_moving', 'MovementDirectionBias']),
        'mode': fields(mode, ['default_pawn_class', 'player_controller_class', 'game_state_class', 'player_state_class', 'hud_class'])
    }


def capture_before():
    result = snapshot(OLD_ANIM)
    (FOLDER / 'EffectiveDefaultsBefore.json').write_text(json.dumps(result, indent=2), encoding='utf-8')
    print('Captured', sum(len(v) for v in result.values()), 'effective gameplay/animation defaults')


def verify():
    before = json.loads((FOLDER / 'EffectiveDefaultsBefore.json').read_text())
    before['mesh']['anim_class'] = ANIM + '.ABP_PADOPlayer_C'
    after = snapshot(ANIM)
    differences = [group + '.' + name for group in before for name in before[group] if before[group][name] != after[group][name]]
    parents = {p: unreal.load_asset(p).get_blueprint_parent_class().get_path_name() for p in [PLAYER, ANIM, GAME_MODE]}
    expected = {PLAYER: '/Script/PADO.TPSCharacterBase', ANIM: '/Script/PADO.TPSAnimInstance', GAME_MODE: '/Script/Engine.GameModeBase'}
    assert parents == expected, parents
    registry = unreal.AssetRegistryHelpers.get_asset_registry()
    retired_assets = [p for p in RETIRED if registry.get_assets_by_package_name(p)]
    dependency_options = unreal.AssetRegistryDependencyOptions(
        include_soft_package_references=True, include_hard_package_references=True,
        include_searchable_names=True, include_soft_management_references=True,
        include_hard_management_references=True)
    retired_refs = {p: [str(ref) for ref in (registry.get_referencers(p, dependency_options) or [])] for p in RETIRED}
    assert not retired_assets and not any(retired_refs.values()), (retired_assets, retired_refs)
    graphs = json.loads(unreal.CURemoteLibrary.get_blueprint_graphs(ANIM))
    names = [g['name'] for g in graphs['graphs']]
    assert 'AnimGraph' in names and 'TPSWeaponPose' in names and 'State Controller' in names, names
    assert not differences, differences
    result = {'success': True, 'parents': parents, 'defaults_compared': sum(len(v) for v in before.values()),
              'differences': differences, 'retired_assets': retired_assets, 'retired_references': retired_refs,
              'anim_graphs': graphs['graph_count']}
    (FOLDER / 'AssetValidation.json').write_text(json.dumps(result, indent=2), encoding='utf-8')
    print(json.dumps(result))
    return result
