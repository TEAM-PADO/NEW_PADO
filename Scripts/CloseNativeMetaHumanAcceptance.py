"""Close the explicitly listed migration checks in one existing listen-server PIE.

Reuses the production input recorder and gameplay entry points. All fixtures,
camera changes and items are PIE-only. Prior successful checks are not rerun.
"""
import importlib.util
import json
import math
import re
import traceback
from pathlib import Path
import unreal

ROOT = Path(unreal.Paths.project_dir()).resolve()
OUT = ROOT/'Saved/MetaHumanNativeMigration/RecoveryAudit/ClosingAcceptance'
DEST = '/Game/PADO/Player/Anims/MHC/'


def module(name):
    spec = importlib.util.spec_from_file_location(name, str(ROOT/'Scripts'/(name+'.py')))
    value = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(value)
    return value


def prop(obj, name, default=None):
    try:
        return obj.get_editor_property(name)
    except Exception:
        return default


def vec(v):
    return [float(v.x), float(v.y), float(v.z)]


def start(owner_mode='ListenServer', report=None, skip_locomotion=False, include_ragdoll=True, world_tick_equip=True):
    global OUT
    if report:
        OUT = Path(report)
    OUT.mkdir(parents=True, exist_ok=True)
    assert not (OUT/'Result.json').exists(), 'Preserve the previous receipt'
    worlds = json.loads(unreal.TPSPortTestLibrary.capture_pie_state())['worlds']
    host_world = next(w for w in worlds if w['net_mode'] == 'ListenServer')
    host = unreal.find_object(None, next(p['path'] for p in host_world['pawns'] if p['locally_controlled']))
    own_world = next(w for w in worlds if w['net_mode'] == owner_mode)
    driver = unreal.find_object(None, next(p['path'] for p in own_world['pawns'] if p['locally_controlled']))
    identity = driver.get_editor_property('PlayerState').get_editor_property('PlayerId')
    pawn = next(unreal.find_object(None, p['path']) for p in host_world['pawns']
                if unreal.find_object(None, p['path']).get_editor_property('PlayerState').get_editor_property('PlayerId') == identity)
    peers = [unreal.find_object(None, p['path']) for w in worlds for p in w['pawns']
             if unreal.find_object(None, p['path']).get_editor_property('PlayerState').get_editor_property('PlayerId') == identity]
    assert len(peers) == 2
    controller = host.get_controller()
    if skip_locomotion:
        pawn.get_component_by_class(unreal.CharacterMovementComponent).stop_movement_immediately()
        pawn.set_actor_location_and_rotation(unreal.Vector(0, 0, 10100), unreal.Rotator(), False, True)
        driver.get_controller().reset_ignore_input_flags()
        driver.get_controller().set_control_rotation(unreal.Rotator())
        controller.set_view_target_with_blend(pawn)
    for name, value in {'IdleCameraPose': '(ArmLength=540,SocketOffset=(X=0,Y=0,Z=0),FieldOfView=45)',
                        'ShoulderedCameraPose': '(ArmLength=540,SocketOffset=(X=0,Y=0,Z=0),FieldOfView=45)',
                        'AimingCameraPose': '(ArmLength=540,SocketOffset=(X=0,Y=0,Z=0),FieldOfView=45)',
                        'TraversalCameraArmExtension': '0'}.items():
        assert json.loads(unreal.CURemoteLibrary.set_object_property_by_path(pawn.get_path_name(), name, value, False))['success']
    boom = pawn.get_component_by_class(unreal.SpringArmComponent)
    identities = [(p, p.get_component_by_class(unreal.PDHeldItemComponent)) for p in peers]
    for name, value in {'bUsePawnControlRotation': 'False', 'bDoCollisionTest': 'False',
                        'bEnableCameraLag': 'False', 'TargetArmLength': '540',
                        'SocketOffset': '(X=0,Y=0,Z=0)'}.items():
        assert json.loads(unreal.CURemoteLibrary.set_object_property_by_path(boom.get_path_name(), name, value, False))['success']
    boom.set_absolute(False, True, False)
    boom.set_world_rotation(unreal.Rotator(pitch=-12, yaw=60), False, True)
    pawn.get_component_by_class(unreal.CameraComponent).set_field_of_view(45)
    assert all(p.get_component_by_class(unreal.PDHeldItemComponent) == c for p, c in identities)
    for command in ['t.OverrideFPS 30', 'r.ScreenPercentage 60']:
        unreal.SystemLibrary.execute_console_command(pawn, command, controller)
    state = {'phase': 'weapons' if skip_locomotion else 'locomotion', 'stage': '', 'frames': [], 'samples': [], 'cases': [],
             'errors': [], 'done': False, 'capture_at': -1., 'sample_at': -1., 'index': -1}
    unreal._pd_close_native_acceptance = state
    recorder = module('VerifyGASPPlayerConnection')
    state['locomotion_output'] = None if skip_locomotion else recorder.start('NativeMetaHumanClosingTransitions',
        start_from='SprintCrouchApproach', owner_mode='ListenServer',
        recording_options={'sample_hz': 30, 'bone_names': ['pelvis', 'spine_03', 'thigh_l', 'calf_l',
            'foot_l', 'thigh_r', 'calf_r', 'foot_r', 'hand_l', 'hand_r']})
    held = pawn.get_component_by_class(unreal.PDHeldItemComponent)
    health = pawn.get_component_by_class(unreal.PDHealthComponent)
    inventory = pawn.get_editor_property('PlayerState').get_component_by_class(unreal.PDInventoryComponent)
    assert held and health and inventory
    stages = []
    for weapon_name, ammo_name in [('AssaultRifle', 'Rifle'), ('Pistol', 'Pistol'),
                                  ('Shotgun', 'Shotgun'), ('SniperRifle', 'Sniper')]:
        stages.extend([(weapon_name, ammo_name, 'Equip', 1.0),
                       (weapon_name, ammo_name, 'Shoulder', 1.0),
                       (weapon_name, ammo_name, 'Aim', 1.0),
                       (weapon_name, ammo_name, 'Fire', .55),
                       (weapon_name, ammo_name, 'AfterFire', .8),
                       (weapon_name, ammo_name, 'Reload', 6.0),
                       (weapon_name, ammo_name, 'Recovered', 1.0)])
    if include_ragdoll:
        stages.append(('SniperRifle', 'Sniper', 'Ragdoll', 4.0))

    def queue(target, name):
        assert unreal.TPSPortTestLibrary.queue_world_call(target, name, 0), name

    def spawn(name, ammo_name):
        if held.has_held_item():
            assert held.destroy_held_item()
        queue(driver, 'StopShouldering')
        driver.set_aim_intent(False)
        definition = unreal.load_asset('/Game/PADO/Item/Definition/DA_Item_'+name)
        ammo = unreal.load_asset('/Game/PADO/Item/Definition/Ammo/DA_Item_Ammo_'+ammo_name+'_Basic')
        if world_tick_equip:
            state['ammo_added'] = str(inventory.server_create_item(ammo.item_id, 10))
            assert inventory.server_create_item(definition.item_id, 1) == unreal.PDItemContainerResult.SUCCESS
            entry = next(e for e in inventory.get_entries() if e.item.item_id.export_text() == definition.item_id.export_text())
            # Inventory-created weapons begin empty. Prepare a valid loaded
            # fixture before equipping, so fire then reload tests a used magazine.
            removed_result, loaded = inventory.server_remove_from_slot(entry.slot_index, 1)
            assert removed_result == unreal.PDItemContainerResult.SUCCESS
            trait = next(t for t in definition.traits if isinstance(t, unreal.PDItemMagazineTrait))
            text = re.sub(r'\bLoadedAmmo=\d+', 'LoadedAmmo='+str(trait.capacity), loaded.export_text())
            text = re.sub(r'LoadedAmmoItemId=\(TagName="[^"]*"\)',
                          'LoadedAmmoItemId='+trait.starting_ammo_item_id.export_text(), text)
            assert loaded.import_text(text) and loaded.loaded_ammo == trait.capacity
            assert inventory.server_add_item(loaded) == unreal.PDItemContainerResult.SUCCESS
            entry = next(e for e in inventory.get_entries() if e.item.instance_id.export_text() == loaded.instance_id.export_text())
            target = next((e for e in inventory.get_equipment_entries() if e.slot_index == 0), None)
            command = unreal.PDInventoryCommand(type=unreal.PDInventoryCommandType.EQUIP,
                source_slot=entry.slot_index, expected_source_id=entry.item.instance_id,
                expected_source_quantity=entry.item.quantity, target_slot=0,
                expected_target_id=target.item.instance_id if target else unreal.Guid())
            commands = pawn.get_controller().get_component_by_class(unreal.PDInventoryCommandComponent)
            assert unreal.TPSPortTestLibrary.queue_inventory_command(commands, command, 0)
            state['weapon'] = None
            state['magazine'] = None
            return
        state['ammo_added'] = str(inventory.server_create_item(ammo.item_id, 60))
        statics = unreal.get_default_object(unreal.GameplayStatics)
        transform = pawn.get_actor_transform()
        actor = statics.call_method('BeginDeferredActorSpawnFromClass', args=(pawn, unreal.PDWorldItemActor.static_class(),
            transform, unreal.SpawnActorCollisionHandlingMethod.ALWAYS_SPAWN, None, unreal.SpawnActorScaleMethod.MULTIPLY_WITH_ROOT))
        assert actor.initialize_item(definition)
        statics.call_method('FinishSpawningActor', args=(actor, transform, unreal.SpawnActorScaleMethod.MULTIPLY_WITH_ROOT))
        assert held.try_pick_up(actor)
        state['weapon'] = actor
        state['magazine'] = actor.get_magazine_component()
        state['capacity'] = state['magazine'].get_magazine_capacity()

    def snapshot(now):
        row = {'t': now, 'stage': state['stage'], 'peers': []}
        for p in peers:
            mesh = p.get_editor_property('mesh')
            anim = mesh.get_anim_instance()
            h = p.get_component_by_class(unreal.PDHeldItemComponent)
            item = h.get_held_item()
            mag = item.get_magazine_component() if item else None
            montage = anim.get_current_active_montage() if anim else None
            points = {b: vec(mesh.get_socket_location(b)) for b in ['pelvis', 'spine_03', 'head',
                'calf_l', 'foot_l', 'calf_r', 'foot_r', 'hand_l', 'hand_r']}
            assert all(math.isfinite(x) for point in points.values() for x in point)
            if montage:
                assert montage.get_path_name().startswith(DEST), montage.get_path_name()
            row['peers'].append({'pawn': p.get_path_name(), 'role': str(p.get_local_role()),
                'mesh': mesh.get_path_name(), 'post_process': str(mesh.get_post_process_instance().get_class()) if mesh.get_post_process_instance() else None,
                'held_pose': str(prop(anim, 'HeldPose')), 'aim_state': str(prop(anim, 'AimState')),
                'item': item.get_path_name() if item else None,
                'attached_to_mesh': bool(item and item.root_component.get_attach_parent() == mesh),
                'ammo': mag.get_current_magazine_ammo() if mag else None,
                'capacity': mag.get_magazine_capacity() if mag else None,
                'reloading': mag.is_reloading() if mag else False,
                'montage': montage.get_path_name() if montage else None,
                'montage_position': anim.montage_get_position(montage) if montage else 0,
                'ik_weight': float(prop(anim, 'TPSLeftHandIKWeight', 0)),
                'grip': str(prop(anim, 'ActiveLeftHandGrip')),
                'dead': p.get_component_by_class(unreal.PDHealthComponent).is_dead(),
                'physics': mesh.is_simulating_physics(), 'bones_world': points})
        state['samples'].append(row)

    def finish_stage():
        weapon, _, phase, duration = stages[state['index']]
        rows = [r for r in state['samples'] if r['stage'] == state['stage']]
        owners = [r['peers'][0] for r in rows]
        failures = []
        def require(value, message):
            if not value:
                failures.append(message)
        if phase != 'Ragdoll':
            for peer_index in range(len(peers)):
                settled = [r['peers'][peer_index] for r in rows[-5:]]
                require(settled and all(p['attached_to_mesh'] for p in settled), 'Weapon attachment did not settle on native mesh: '+str(peer_index))
                require(settled and all(p['post_process'] for p in settled), 'Native post process missing: '+str(peer_index))
        if phase == 'AfterFire':
            require(state['magazine'].get_current_magazine_ammo() < state['capacity'], 'Actual fire did not consume ammunition')
        if phase == 'Reload':
            require(any(p['reloading'] for p in owners), 'Actual reload never became active')
            require(any(p['montage'] and 'Reload' in p['montage'] for p in owners), 'Native reload montage never played')
            require(state['magazine'].get_current_magazine_ammo() == state['capacity'], 'Reload Complete notify did not fill magazine')
            require(not state['magazine'].is_reloading(), 'Reload state did not clear')
        if phase == 'Recovered':
            require(all(not p['reloading'] and p['montage'] is None for p in owners[-5:]), 'Reload did not return to normal animation')
        if phase == 'Ragdoll':
            require(all(r['peers'][i]['dead'] and r['peers'][i]['physics'] for r in rows[-5:] for i in range(len(peers))), 'Death/physics did not reach both native bodies')
            require(health.get_ragdoll_mesh() == pawn.get_editor_property('mesh'), 'Physics used a different body')
        state['cases'].append({'name': state['stage'], 'passed': not failures, 'failures': failures, 'samples': len(rows)})
        (OUT/'Progress.json').write_text(json.dumps(state['cases'], indent=2), encoding='utf-8')

    def finish():
        state['done'] = True
        queue(driver, 'StopAttacking')
        unreal.unregister_slate_post_tick_callback(state['handle'])
        result = {k: state[k] for k in ['phase', 'cases', 'errors', 'done', 'frames', 'locomotion_output']}
        result['passed'] = not state['errors'] and bool(state['cases']) and all(c['passed'] for c in state['cases'])
        (OUT/'Samples.jsonl').write_text('\n'.join(json.dumps(s) for s in state['samples']), encoding='utf-8')
        (OUT/'Result.json').write_text(json.dumps(result, indent=2), encoding='utf-8')
        print('NATIVE_ACCEPTANCE_FINISHED', result['passed'], len(state['cases']), state['errors'])

    def tick(_delta):
        if state.get('busy'):
            return
        state['busy'] = True
        try:
            now = pawn.get_game_time_since_creation()
            if state['phase'] == 'locomotion':
                rec = getattr(unreal, '_animation_completion_probe', None)
                if rec is None:
                    data = json.loads((Path(state['locomotion_output'])/'Result.json').read_text(encoding='utf-8'))
                    state['cases'].append({'name': 'RemainingLocomotionTransitions', 'passed': data['passed'], 'failures': data['errors'], 'count': len(data['cases'])})
                    assert data['passed'], 'Remaining locomotion transitions failed'
                    state['phase'] = 'weapons'
                else:
                    state['stage'] = 'Locomotion'
            if state['phase'] == 'weapons':
                if state['index'] < 0 or now-state['stage_at'] >= stages[state['index']][3]:
                    if state['index'] >= 0:
                        finish_stage()
                    state['index'] += 1
                    if state['index'] == len(stages):
                        finish()
                        return
                    weapon, ammo_name, phase, duration = stages[state['index']]
                    state['stage'] = weapon+'_'+phase
                    state['stage_at'] = now
                    if phase == 'Equip': spawn(weapon, ammo_name)
                    elif phase == 'Shoulder': queue(driver, 'StartShouldering')
                    elif phase == 'Aim': queue(driver, 'ToggleAiming')
                    elif phase == 'Fire': queue(driver, 'StartAttacking')
                    elif phase == 'AfterFire': queue(driver, 'StopAttacking')
                    elif phase == 'Reload': queue(driver, 'ReloadHeldItem')
                    elif phase == 'Ragdoll': assert health.kill(None, None)
                if world_tick_equip and state.get('magazine') is None and held.has_held_item():
                    state['weapon'] = held.get_held_item()
                    state['magazine'] = state['weapon'].get_magazine_component()
                    state['capacity'] = state['magazine'].get_magazine_capacity()
            if now-state['sample_at'] >= .04:
                snapshot(now)
                state['sample_at'] = now
            if now-state['capture_at'] >= .2:
                file = 'frame_'+str(len(state['frames'])).zfill(4)+'.png'
                unreal.SystemLibrary.execute_console_command(pawn, 'Shot filename='+str(OUT/file)+' -nosuffix', controller)
                state['frames'].append({'file': file, 't': now, 'stage': state['stage']})
                state['capture_at'] = now
        except Exception:
            state['errors'].append(traceback.format_exc())
            finish()
        finally:
            state['busy'] = False
    state['handle'] = unreal.register_slate_post_tick_callback(tick)
    print('NATIVE_ACCEPTANCE_STARTED')
