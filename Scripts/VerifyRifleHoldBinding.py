"""Observe compiled node inputs and rendered bones during production controller inputs.

Criteria: the Hold layers follow the selected database's WeaponBody tag (0 with it, 1 without),
non-aim motion of the rifle-set held poses (ApplyRifleLocomotion.RIFLE_SET_POSES) never plays a clip
without weapon arms (jumps and landings included), and without left-hand IK the left hand stays
on the clip's grip (its position in the right hand's frame does not drift). With left-hand IK the
hand goes to the weapon's own socket; that socket error is reported, not judged.
Local asset checks default to one standalone player. Use owner_mode='ListenServer'
only when the change requires observing replicated behavior in a two-player session.
"""
import importlib.util
import json
import math
import traceback
from pathlib import Path
import unreal

ROOT = Path(unreal.Paths.project_dir()).resolve()
OUT = ROOT/'Saved/RifleLocomotionMigration/BindingRepair/Runtime'
RIFLE = '/Game/PADO/Player/Anims/MHC/RifleLocomotion/'
ARMS = ['upperarm_l', 'lowerarm_l', 'hand_l', 'upperarm_r', 'lowerarm_r', 'hand_r']
BODY = ['pelvis', 'spine_03', 'thigh_l', 'calf_l', 'foot_l', 'thigh_r', 'calf_r', 'foot_r']
# Fixed game-time step: sampling and blending must not depend on the editor's real frame rate.
FIXED_FPS = 30
# The pack's clips keep the left hand within 1.27 cm of one grip; allow retarget variation on top.
GRIP_TOLERANCE_CM = 3.
# After a held-pose change the Motion Matching blend (and the weight, a frame later) still settles.
SETTLE_SECONDS = .8
HOLD_NODES = ('AnimGraphNode_LayeredBoneBlend_1', 'PDLayer_HoldRightArm', 'PDLayer_SelectHoldArms')


def _vector(value):
    return value.x, value.y, value.z


def _rifle_set_poses():
    spec = importlib.util.spec_from_file_location('rifle_set', str(ROOT/'Scripts/ApplyRifleLocomotion.py'))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    # Python spells EPDHeldPose::SniperRifle as SNIPER_RIFLE.
    return {''.join('_'+c if c.isupper() and i else c for i, c in enumerate(p)).upper() for p in module.RIFLE_SET_POSES}


def evaluate(rows):
    """Judge recorded samples; also usable on a saved Samples.jsonl."""
    errors = []
    steps = [b['t']-a['t'] for a, b in zip(rows, rows[1:])]
    if max(steps, default=1.) > 3./FIXED_FPS:
        errors.append('Sampling step too coarse: %.3f s' % max(steps, default=0.))
    tag = str(unreal.TPSAnimInstance.get_weapon_body_database_tag())
    changed, samples = {}, []
    for row in rows:
        for peer in row['peers']:
            last = changed.setdefault(peer['pawn'], [peer['held_pose'], row['t']])
            if last[0] != peer['held_pose']:
                last[:] = [peer['held_pose'], row['t']]
            samples.append((row, peer, row['t']-last[1] >= SETTLE_SECONDS))
    rifle_set = _rifle_set_poses()
    rifle = [(row, peer) for row, peer, settled in samples if settled and peer['aim_weight'] <= .001
             and any(pose+':' in peer['held_pose'].upper() for pose in rifle_set)]
    standing = [peer['grip_rel'] for row, peer in rifle if row['case'] == 'StandReleased']
    reference = [sum(v[i] for v in standing)/len(standing) for i in range(3)] if standing else None
    if not reference: errors.append('No standing rifle grip reference')
    for row, peer, settled in samples:
        for name in HOLD_NODES[:2]:
            if not peer['inputs'][name].get('binding'): errors.append('Missing Binding: '+name)
        selector = peer['inputs']['PDLayer_SelectHoldArms']
        active = HOLD_NODES[1] if selector.get('active_value') else HOLD_NODES[0]
        weights = peer['inputs'][active].get('weights')
        if settled and (not weights or abs(weights[0]-(0. if tag in peer['tags'] else 1.)) > .001):
            errors.append('Hold weight does not follow the database tag: '+row['case']+' '+active)
        if row['phase_t'] > .8 and row['phase'] != 'ground':
            if selector.get('active_value') != ('PISTOL' in peer['held_pose'].upper()):
                errors.append('Hold branch mismatch: '+row['phase'])
            if row['phase'] in ['RifleAim', 'PistolAim'] and peer['aim_weight'] <= .001:
                errors.append('Aim did not activate: '+row['phase'])
        if not peer['hair_visible']: errors.append('Groom invisible')
    drift, socket_error = [], {}
    for row, peer in rifle:
        if (peer['post_left_ik_weight'] or 0.) > .001 and peer['grip_socket_valid']:
            # Left-hand IK moves the hand to this weapon's own socket; sockets are authored per weapon.
            pose = peer['held_pose'].split('.')[-1].split(':')[0]
            socket_error[pose] = max(socket_error.get(pose, 0.), peer['grip_error_cm'])
        elif reference:
            drift.append(math.dist(peer['grip_rel'], reference))
            if drift[-1] > GRIP_TOLERANCE_CM: errors.append('Left hand left the rifle: '+row['case'])
    for row, peer in rifle:
        if tag not in peer['tags'] or not (peer['selection'] or '').startswith(RIFLE):
            errors.append('Rifle motion played a clip without weapon arms: '+row['case'])
    stats = {'rifle_samples': len(rifle), 'airborne_rifle_samples': sum(p['falling'] for _, p in rifle),
             'grip_reference': reference, 'grip_max_drift_cm': max(drift, default=0.),
             'socket_grip_error_max_cm': socket_error}
    return errors, stats


def start(label='RifleBindingRepair', focused_air=False, output_dir=None, owner_mode='Standalone'):
    global OUT
    if output_dir: OUT = Path(output_dir)
    elif focused_air: OUT = ROOT/'Saved/RifleLocomotionMigration/BindingRepair/AirTransition'
    OUT.mkdir(parents=True, exist_ok=True)
    assert not (OUT/'Result.json').exists(), 'Preserve prior evidence'
    worlds = json.loads(unreal.TPSPortTestLibrary.capture_pie_state())['worlds']
    world = next(w for w in worlds if w['net_mode'] == owner_mode)
    pawn = unreal.find_object(None, next(p['path'] for p in world['pawns'] if p['locally_controlled']))
    identity = pawn.get_editor_property('PlayerState').get_editor_property('PlayerId')
    peers = [unreal.find_object(None, p['path']) for w in worlds for p in w['pawns']
             if unreal.find_object(None, p['path']).get_editor_property('PlayerState').get_editor_property('PlayerId') == identity]
    assert len(peers) == (1 if owner_mode == 'Standalone' else 2)
    controller = pawn.get_controller()
    held = pawn.get_component_by_class(unreal.PDHeldItemComponent)
    inventory = pawn.get_editor_property('PlayerState').get_component_by_class(unreal.PDInventoryComponent)
    commands = controller.get_component_by_class(unreal.PDInventoryCommandComponent)
    subsystem = unreal.get_default_object(unreal.load_class(None, '/Script/Engine.SubsystemBlueprintLibrary')).call_method(
        'GetLocalPlayerSubsystem', args=(controller, unreal.EnhancedInputLocalPlayerSubsystem.static_class()))
    aim = controller.get_editor_property('AimHoldAction')
    assert aim and not held.has_held_item()

    def equip(asset):
        definition = unreal.load_asset('/Game/PADO/Item/Definition/DA_Item_'+asset)
        assert inventory.server_create_item(definition.item_id, 1) == unreal.PDItemContainerResult.SUCCESS
        entry = next(e for e in inventory.get_entries() if e.item.item_id.export_text() == definition.item_id.export_text())
        target = next((e for e in inventory.get_equipment_entries() if e.slot_index == 0), None)
        command = unreal.PDInventoryCommand(type=unreal.PDInventoryCommandType.EQUIP, source_slot=entry.slot_index,
            expected_source_id=entry.item.instance_id, expected_source_quantity=entry.item.quantity, target_slot=0,
            expected_target_id=target.item.instance_id if target else unreal.Guid())
        assert unreal.TPSPortTestLibrary.queue_inventory_command(commands, command, 0)

    for prop, value in {'IdleCameraPose':'(ArmLength=540,SocketOffset=(X=0,Y=0,Z=0),FieldOfView=45)'}.items():
        assert json.loads(unreal.CURemoteLibrary.set_object_property_by_path(pawn.get_path_name(), prop, value, False))['success']
    boom = pawn.get_component_by_class(unreal.SpringArmComponent)
    for prop, value in {'bUsePawnControlRotation':'False', 'bDoCollisionTest':'False', 'bEnableCameraLag':'False',
                        'TargetArmLength':'540', 'SocketOffset':'(X=0,Y=0,Z=0)'}.items():
        assert json.loads(unreal.CURemoteLibrary.set_object_property_by_path(boom.get_path_name(), prop, value, False))['success']
    boom.set_absolute(False, True, False)
    boom.set_world_rotation(unreal.Rotator(pitch=-12, yaw=70), False, True)
    pawn.get_component_by_class(unreal.CameraComponent).set_field_of_view(45)
    cvars = {n:unreal.SystemLibrary.get_console_variable_float_value(n)
             for n in ['t.OverrideFPS', 'r.ScreenPercentage', 'r.MotionBlurQuality']}
    for command in ['t.OverrideFPS '+str(FIXED_FPS), 'r.ScreenPercentage 60', 'r.MotionBlurQuality 0']:
        unreal.SystemLibrary.execute_console_command(pawn, command, controller)
    spec = importlib.util.spec_from_file_location('binding_ground_probe', str(ROOT/'Scripts/VerifyGASPPlayerConnection.py'))
    probe = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(probe)
    recording = Path(probe.start(label, stop_after='Landed', start_from='StandReleased' if focused_air else None,
        owner_mode=owner_mode, recording_options={'sample_hz':15 if focused_air else 10}))
    config = json.loads((recording/'Configuration.json').read_text(encoding='utf-8'))['config']
    stages = config['stages']
    started = pawn.get_game_time_since_creation()
    node_names = list(HOLD_NODES)
    # Discover the Motion Matching editor identity, without relying on the generated runtime field name.
    prefix = '/Game/PADO/Player/ABP_PADOPlayer.ABP_PADOPlayer:'
    node_names += [n.get_name() for n in unreal.ObjectIterator(unreal.AnimGraphNode_Base)
                   if n.get_path_name().startswith(prefix) and n.get_class().get_name() == 'AnimGraphNode_MotionMatching']
    state = {'phase':'ground', 'at':started, 'sample_at':-1., 'shot_at':-1., 'rows':[], 'frames':[], 'errors':[], 'done':False}
    unreal._pd_binding_review = state
    extras = [('LandingSettle', 3.), ('RunBeforeJump', 2.), ('RunJumpPress', .12), ('RunJumpAir', .5),
              ('RunLanded', 3.), ('RunAfterLand', 1.), ('StopAfterLand', 2.),
              ('RifleAim', 2.5), ('RifleRelease', 2.), ('DropRifle', 2.), ('Pistol', 2.),
              ('PistolAim', 2.5), ('PistolRelease', 2.), ('DropPistol', 2.),
              ('Shotgun',2.),('DropShotgun',1.),('Sniper',2.),('DropSniper',1.),('RifleAgain',2.5)]
    equip('AssaultRifle')

    def sample(now):
        case = state['phase']
        if case == 'ground':
            elapsed = now-started
            end = 0.
            for stage in stages:
                end += stage['duration']
                if elapsed < end:
                    case = stage['name']; break
        row = {'t':now-started, 'phase':state['phase'], 'phase_t':now-state['at'], 'case':case, 'peers':[]}
        for peer in peers:
            mesh = peer.get_editor_property('mesh')
            anim = mesh.get_anim_instance()
            selected = anim.get_editor_property('CurrentSelectedAnim')
            inputs = json.loads(unreal.TPSPortAnimationLibrary.capture_animation_node_inputs(anim, node_names))
            local = {}
            for bone in ARMS+BODY:
                q = mesh.get_socket_transform(bone, unreal.RelativeTransformSpace.RTS_WORLD).rotation
                parent = str(mesh.get_parent_bone(bone))
                if parent != 'None':
                    p = mesh.get_socket_transform(parent, unreal.RelativeTransformSpace.RTS_WORLD).rotation
                    q = p.inversed()*q
                local[bone] = [q.x,q.y,q.z,q.w]
            row['peers'].append({'pawn':peer.get_path_name(), 'inputs':inputs, 'local_rotations':local,
                'selection':selected.get_path_name() if selected else None,
                'held_pose':str(anim.get_editor_property('HeldPose')), 'tags':[str(t) for t in anim.get_editor_property('CurrentDatabaseTags')],
                'tps_hold_weight':anim.get_editor_property('TPSHoldArmsWeight'), 'aim_weight':anim.get_editor_property('TPSAimWeight'),
                'grip_rel':list(_vector(unreal.MathLibrary.inverse_transform_location(
                    mesh.get_socket_transform('hand_r', unreal.RelativeTransformSpace.RTS_WORLD), mesh.get_socket_location('hand_l')))),
                'falling':peer.get_component_by_class(unreal.CharacterMovementComponent).is_falling(),
                'hair_visible':all(g.is_visible() for g in peer.get_components_by_class(unreal.GroomComponent))})
            hand = peer.get_component_by_class(unreal.PDHeldItemComponent)
            item = hand.get_held_item()
            post = mesh.get_post_process_instance()
            observed = row['peers'][-1]
            observed['left_ik_weight'] = anim.tps_left_hand_ik_weight
            observed['post_left_ik_weight'] = post.tps_left_hand_ik_weight if post else None
            observed['left_release_curve'] = post.get_curve_value('DisableLeftHandIK') if post else None
            observed['grip'] = str(anim.active_left_hand_grip)
            observed['grip_socket_valid'] = bool(item and item.get_item_mesh().does_socket_exist(anim.active_left_hand_grip))
            if observed['grip_socket_valid']:
                goal = unreal.MathLibrary.compose_transforms(item.get_item_definition().presentation.hand_ik.left_hand_target,
                    item.get_item_mesh().get_socket_transform(anim.active_left_hand_grip))
                observed['grip_error_cm'] = (goal.translation-mesh.get_socket_location('hand_l')).length()
                observed['left_reach_cm'] = (goal.translation-mesh.get_socket_location('upperarm_l')).length()
                observed['left_arm_length_cm'] = ((mesh.get_socket_location('lowerarm_l')-mesh.get_socket_location('upperarm_l')).length()
                    +(mesh.get_socket_location('hand_l')-mesh.get_socket_location('lowerarm_l')).length())
        state['rows'].append(row)

    def finish():
        state['done'] = True
        unreal.unregister_slate_post_tick_callback(state['handle'])
        subsystem.inject_input_vector_for_action(aim, unreal.Vector(), [], [])
        if focused_air:
            subsystem.inject_input_vector_for_action(controller.get_editor_property('MoveAction'), unreal.Vector(), [], [])
        for name,value in cvars.items():
            unreal.SystemLibrary.execute_console_command(pawn, name+' '+str(value), controller)
        result = json.loads((recording/'Result.json').read_text(encoding='utf-8')) if (recording/'Result.json').exists() else {}
        errors = list(state['errors'])
        if not result.get('passed'): errors.append('Production input recorder failed')
        judged, stats = evaluate(state['rows'])
        errors += judged
        (OUT/'Samples.jsonl').write_text('\n'.join(json.dumps(r) for r in state['rows']), encoding='utf-8')
        report = {'passed':not errors,'errors':sorted(set(errors)), 'input_cases':len(result.get('cases',[])), **stats,
                  'recording':str(recording), 'frames':state['frames'], 'extra_cases':extras, 'cvars_restored':cvars}
        (OUT/'Result.json').write_text(json.dumps(report, indent=2), encoding='utf-8')
        print('BINDING_RUNTIME_FINISHED',report['passed'],report['errors'])

    def tick(_delta):
        if state.get('busy'): return
        state['busy'] = True
        try:
            now = pawn.get_game_time_since_creation()
            if state['phase'] == 'ground' and getattr(unreal,'_animation_completion_probe',None) is None:
                state['extra'] = -1
            if 'extra' in state and (state['extra'] < 0 or now-state['at'] >= extras[state['extra']][1]):
                state['extra'] += 1
                if state['extra'] == len(extras): finish();return
                phase = extras[state['extra']][0]
                state['phase'] = phase; state['at'] = now
                if phase.startswith('Drop'): assert unreal.TPSPortTestLibrary.queue_world_call(held,'TryDropHeldItem',0)
                if phase == 'Pistol': equip('Pistol')
                if phase == 'Shotgun': equip('Shotgun')
                if phase == 'Sniper': equip('SniperRifle')
                if phase == 'RifleAgain': equip('AssaultRifle')
            if state['phase'] != 'ground':
                value = 1 if state['phase'] in ['RifleAim','PistolAim'] else 0
                subsystem.inject_input_vector_for_action(aim, unreal.Vector(value,0,0), [], [])
                move = controller.get_editor_property('MoveAction')
                running = state['phase'] in ['GroundResume','RunBeforeJump','RunJumpPress','RunJumpAir','RunLanded','RunAfterLand']
                subsystem.inject_input_vector_for_action(move, unreal.Vector(0,1 if running else 0,0), [], [])
                jump = controller.get_editor_property('JumpAction')
                subsystem.inject_input_vector_for_action(jump, unreal.Vector(1 if state['phase']=='RunJumpPress' else 0,0,0), [], [])
            if now-state['sample_at'] >= .035:
                sample(now);state['sample_at'] = now
            air_review = state['phase'] in ['LandingSettle','RunBeforeJump','RunJumpPress','RunJumpAir','RunLanded','RunAfterLand','StopAfterLand']
            if now-state['shot_at'] >= (.065 if air_review else .22):
                name = 'frame_'+str(len(state['frames'])).zfill(4)+'.png'
                unreal.SystemLibrary.execute_console_command(pawn, 'Shot filename='+str(OUT/name)+' -nosuffix', controller)
                state['frames'].append({'file':name,'t':now-started,'phase':state['phase']})
                state['shot_at'] = now
        except Exception:
            state['errors'].append(traceback.format_exc());finish()
        finally:
            state['busy'] = False
    state['handle'] = unreal.register_slate_post_tick_callback(tick)
    print('BINDING_RUNTIME_STARTED', node_names)
