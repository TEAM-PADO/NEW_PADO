"""Focused named-grip verification in one PIE session; all test actors are transient."""
import hashlib
import json
import math
import traceback
import unreal
import ConfigureNamedHandGrips as config
import ValidateMetaHumanHandRig as body_test


def distance(a, b):
    return math.sqrt(sum((getattr(a, c) - getattr(b, c)) ** 2 for c in ('x', 'y', 'z')))


def validate_assets():
    migration = json.loads((config.REPORT / 'Migration.json').read_text(encoding='utf-8'))
    for row in migration['weapons']:
        mesh = unreal.load_asset(row['mesh'])
        current = config.socket_state(mesh)
        assert all(current[k] == v for k, v in row['existing_sockets'].items())
        for name in config.GRIPS:
            if row['weapon'] == 'Pistol' and name == 'LH_Default':
                assert not mesh.find_socket(name), 'Pistol idle deliberately has no support-hand grip.'
                continue
            socket = mesh.find_socket(name)
            assert str(socket.bone_name) == row['parent']
            expected = unreal.Transform()
            assert expected.import_text(row['socket_transform'])
            actual = socket.get_socket_local_transform()
            assert distance(actual.translation, expected.translation) < 0.00001
            assert distance(actual.scale3d, expected.scale3d) < 0.00001
            assert min(math.sqrt(sum((getattr(actual.rotation, c) - sign * getattr(expected.rotation, c)) ** 2
                for c in ('x', 'y', 'z', 'w'))) for sign in (1, -1)) < 0.00002
        definition = unreal.load_asset('/Game/PADO/Item/Definition/DA_Item_' + row['weapon'])
        assert definition.presentation.hand_ik.left_hand_target == unreal.Transform()
        skeleton = mesh.skeleton.get_path_name().split('.')[0].removeprefix('/Game/')
        rel = 'Content/' + skeleton + '.uasset'
        original = config.REPORT / ('Packages/' + skeleton + '.uasset')
        assert hashlib.sha256((config.ROOT / rel).read_bytes()).digest() == hashlib.sha256(original.read_bytes()).digest()
    report = {'success': True, 'weapons': config.WEAPONS, 'sockets': config.GRIPS,
        'existing_sockets_and_skeleton_files_preserved': True, 'migration_preserves_current_authored_targets': True}
    (config.REPORT / 'AssetValidation.json').write_text(json.dumps(report, indent=2), encoding='utf-8')
    print('NAMED_GRIP_ASSETS', json.dumps(report))


def _swap(name):
    state = unreal._mh_hand_validation
    if state.get('weapon'):
        assert state['hand'].destroy_held_item()
    definition = unreal.load_asset('/Game/PADO/Item/Definition/DA_Item_' + name)
    state['weapon'] = body_test.spawn_weapon(state['pawn'], definition)
    assert state['hand'].try_pick_up(state['weapon'])


def _sample(label, selected, released=False):
    state = unreal._mh_hand_validation
    body, weapon = state['body'], state['weapon']
    source = state['pawn'].mesh.get_anim_instance()
    post = body.get_post_process_instance()
    assert str(source.active_left_hand_grip) == selected
    assert abs(source.tps_left_hand_ik_weight - post.tps_left_hand_ik_weight) < 0.0001
    assert weapon.root_component.get_attach_parent() == body
    row = {'label': label, 'selected': selected, 'aiming': source.aiming,
        'weight': source.tps_left_hand_ik_weight, 'release_curve': post.get_curve_value('DisableLeftHandIK'),
        'attached_to_body': True}
    if released:
        assert row['weight'] < 0.001, row
    else:
        assert row['weight'] > 0.999, row
        mesh = weapon.get_item_mesh()
        goal = unreal.MathLibrary.compose_transforms(weapon.get_item_definition().presentation.hand_ik.left_hand_target,
            mesh.get_socket_transform(selected))
        relative = unreal.MathLibrary.make_relative_transform(goal, body.get_socket_transform('hand_r'))
        row['cached_target_error_cm'] = distance(relative.translation, source.tps_left_hand_target_relative.translation)
        row['wrist_to_socket_cm'] = distance(goal.translation, body.get_socket_location('hand_l'))
        assert row['cached_target_error_cm'] < 0.1, row
        if label in ('Pistol_Aim', 'OverrideCleared'):
            assert row['wrist_to_socket_cm'] < 0.5, row
    return row


def start():
    assert not hasattr(unreal, '_named_grip_test'), 'A batch is already running.'
    body_test.start_runtime()
    s = unreal._mh_hand_validation
    source = s['pawn'].mesh.get_anim_instance()
    batch = {'index': 0, 'phase': 'settle', 'elapsed': 0.0, 'rows': [], 'transition_samples': [], 'complete': False}
    unreal._named_grip_test = batch

    def override(name):
        source.set_left_hand_grip_override(unreal.Name(name))

    def reload():
        montage = unreal.load_asset('/Game/PADO/Player/Anims/UEFN/Pistol/UEFN_MM_Pistol_Reload_Montage')
        assert montage and source.montage_play(montage) > 0
        source.montage_set_position(montage, 1.1)
        source.montage_pause(montage)
        batch['montage'] = montage

    def reload_sample():
        row = _sample('ReloadCurve', 'LH_Aim')
        assert row['release_curve'] > 0.99, row
        return row

    # Existing grip locations are identical initially. A real existing magazine
    # socket proves that arbitrary names can select a different moving part.
    stages = [
        ('Rifle_Aim', lambda: None, lambda: _sample('Rifle_Aim', 'LH_Aim')),
        ('Rifle_Default', lambda: s['pawn'].set_aim_intent(False), lambda: _sample('Rifle_Default', 'LH_Default')),
        ('Pistol_Aim', lambda: (_swap('Pistol'), s['pawn'].set_aim_intent(True)), lambda: _sample('Pistol_Aim', 'LH_Aim')),
        ('CustomGrip', lambda: override('MagazineSocket'), lambda: _sample('CustomGrip', 'MagazineSocket')),
        ('Release', lambda: override('None'), lambda: _sample('Release', 'None', True)),
        ('MissingGrip', lambda: override('LH_TestMissing'), lambda: _sample('MissingGrip', 'LH_TestMissing', True)),
        ('OverrideCleared', source.clear_left_hand_grip_override, lambda: _sample('OverrideCleared', 'LH_Aim')),
        ('ReloadCurve', reload, reload_sample),
        ('ItemSwapClearsOverride', lambda: (source.montage_stop(0), override('None'), _swap('Shotgun')),
            lambda: _sample('ItemSwapClearsOverride', 'LH_Aim')),
        ('Sniper_Aim', lambda: _swap('SniperRifle'), lambda: _sample('Sniper_Aim', 'LH_Aim')),
    ]

    def finish(error=None):
        batch['complete'] = True
        if error:
            batch['error'] = error
        unreal.unregister_slate_post_tick_callback(batch.pop('tick_handle'))
        batch.pop('montage', None)
        body_test.cleanup()
        batch['success'] = error is None
        (config.REPORT / 'RuntimeValidation.json').write_text(json.dumps(batch, indent=2), encoding='utf-8')
        print('NAMED_GRIP_RUNTIME_FINISHED', json.dumps({'success': batch['success'], 'cases': len(batch['rows']), 'error': error}))

    def tick(dt):
        try:
            label, action, check = stages[batch['index']]
            if batch['phase'] == 'action':
                action()
                batch['elapsed'] = 0.0
                batch['phase'] = 'settle'
                return
            batch['elapsed'] += dt
            if label == 'CustomGrip' and str(source.active_left_hand_grip) == 'MagazineSocket':
                target = unreal.MathLibrary.make_relative_transform(s['weapon'].get_item_mesh().get_socket_transform('MagazineSocket'),
                    s['body'].get_socket_transform('hand_r'))
                batch['transition_samples'].append({'seconds': batch['elapsed'],
                    'remaining_cm': distance(target.translation, source.tps_left_hand_target_relative.translation)})
            if batch['elapsed'] < 0.8:
                return
            batch['rows'].append(check())
            batch['index'] += 1
            if batch['index'] == len(stages):
                finish()
            else:
                batch['phase'] = 'action'
        except Exception:
            finish(traceback.format_exc())

    batch['tick_handle'] = unreal.register_slate_post_tick_callback(tick)
    print('NAMED_GRIP_RUNTIME_STARTED')


def start_equip_boundary():
    """Regression for an action selecting a grip immediately after pickup."""
    body_test.start_runtime()
    state = unreal._mh_hand_validation
    source = state['pawn'].mesh.get_anim_instance()
    source.set_left_hand_grip_override(unreal.Name('None'))
    batch = {'index': 0, 'elapsed': 0.0, 'rows': [], 'complete': False}
    unreal._grip_boundary_test = batch

    def tick(dt):
        try:
            batch['elapsed'] += dt
            if batch['elapsed'] < 0.5:
                return
            if batch['index'] == 0:
                batch['rows'].append(_sample('ImmediatePickupRelease', 'None', True))
                _swap('Pistol')
                source.set_left_hand_grip_override(unreal.Name('MagazineSocket'))
            elif batch['index'] == 1:
                batch['rows'].append(_sample('ImmediateNewItemGrip', 'MagazineSocket'))
                source.clear_left_hand_grip_override()
            else:
                batch['rows'].append(_sample('OverrideCleared', 'LH_Aim'))
                finish()
                return
            batch['index'] += 1
            batch['elapsed'] = 0.0
        except Exception:
            finish(traceback.format_exc())

    def finish(error=None):
        unreal.unregister_slate_post_tick_callback(batch.pop('tick_handle'))
        body_test.cleanup()
        batch['complete'] = True
        batch['success'] = error is None
        if error:
            batch['error'] = error
        (config.REPORT / 'EquipBoundaryValidation.json').write_text(json.dumps(batch, indent=2), encoding='utf-8')
        print('EQUIP_BOUNDARY_FINISHED', json.dumps(batch))

    batch['tick_handle'] = unreal.register_slate_post_tick_callback(tick)
