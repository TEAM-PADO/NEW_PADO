"""One production-input PIE pass for rifle ground motion and moving equip boundaries."""
import importlib.util
import json
import math
import traceback
from pathlib import Path
import unreal

ROOT = Path(unreal.Paths.project_dir()).resolve()
OUT = ROOT/'Saved/RifleLocomotionMigration/Runtime'
RIFLE = '/Game/PADO/Player/Anims/MHC/RifleLocomotion/'


def start(label='RifleNativeGround'):
    OUT.mkdir(parents=True, exist_ok=True)
    assert not (OUT/'Result.json').exists(), 'Preserve previous evidence'
    worlds = json.loads(unreal.TPSPortTestLibrary.capture_pie_state())['worlds']
    world = next(w for w in worlds if w['net_mode'] == 'ListenServer')
    pawn = unreal.find_object(None, next(p['path'] for p in world['pawns'] if p['locally_controlled']))
    identity = pawn.get_editor_property('PlayerState').get_editor_property('PlayerId')
    peers = [unreal.find_object(None, p['path']) for w in worlds for p in w['pawns']
        if unreal.find_object(None, p['path']).get_editor_property('PlayerState').get_editor_property('PlayerId') == identity]
    assert len(peers) == 2
    appearance=[]
    for peer in peers:
        mesh=peer.get_editor_property('mesh')
        appearance.append({'pawn':peer.get_path_name(),'body':mesh.get_skeletal_mesh_asset().get_path_name(),
            'grooms':[{'component':g.get_name(),'visible':g.is_visible(),
                       'groom':g.get_editor_property('groom_asset').get_path_name() if g.get_editor_property('groom_asset') else None}
                      for g in peer.get_components_by_class(unreal.GroomComponent)]})
    controller = pawn.get_controller()
    held = pawn.get_component_by_class(unreal.PDHeldItemComponent)
    assert not held.has_held_item(), 'Fixture requires empty hands'
    inventory = pawn.get_editor_property('PlayerState').get_component_by_class(unreal.PDInventoryComponent)
    commands = controller.get_component_by_class(unreal.PDInventoryCommandComponent)
    definition = unreal.load_asset('/Game/PADO/Item/Definition/DA_Item_AssaultRifle')
    assert inventory and commands and definition
    protected = [(p, p.get_component_by_class(unreal.PDHeldItemComponent)) for p in peers]
    assert json.loads(unreal.CURemoteLibrary.set_object_property_by_path(pawn.get_path_name(), 'IdleCameraPose',
        '(ArmLength=540,SocketOffset=(X=0,Y=0,Z=0),FieldOfView=45)', False))['success']
    boom = pawn.get_component_by_class(unreal.SpringArmComponent)
    for name, value in {'bUsePawnControlRotation':'False', 'bDoCollisionTest':'False', 'bEnableCameraLag':'False',
        'TargetArmLength':'540', 'SocketOffset':'(X=0,Y=0,Z=0)'}.items():
        assert json.loads(unreal.CURemoteLibrary.set_object_property_by_path(boom.get_path_name(), name, value, False))['success']
    boom.set_absolute(False, True, False)
    boom.set_world_rotation(unreal.Rotator(pitch=-12, yaw=70), False, True)
    pawn.get_component_by_class(unreal.CameraComponent).set_field_of_view(45)
    assert all(p.get_component_by_class(unreal.PDHeldItemComponent) == c for p, c in protected)
    for command in ['t.OverrideFPS 30', 'r.ScreenPercentage 60', 'r.MotionBlurQuality 0']:
        unreal.SystemLibrary.execute_console_command(pawn, command, controller)
    spec = importlib.util.spec_from_file_location('rifle_input_recorder', str(ROOT/'Scripts/VerifyGASPPlayerConnection.py'))
    probe = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(probe)
    recording = probe.start(label, stop_after='StandReleased', owner_mode='ListenServer', recording_options={
        'sample_hz':30, 'capture_combat':True,
        'bone_names':['pelvis','spine_03','thigh_l','calf_l','foot_l','thigh_r','calf_r','foot_r','hand_l','hand_r']})
    subsystem = unreal.get_default_object(unreal.load_class(None,'/Script/Engine.SubsystemBlueprintLibrary')).call_method(
        'GetLocalPlayerSubsystem', args=(controller,unreal.EnhancedInputLocalPlayerSubsystem.static_class()))
    move = controller.get_editor_property('MoveAction')
    state = {'phase':'ground', 'phase_at':pawn.get_game_time_since_creation(), 'frames':[], 'rows':[], 'errors':[],
             'capture_at':-1., 'sample_at':-1., 'done':False, 'recording':recording, 'label':label}
    unreal._pd_rifle_review = state

    def equip():
        assert inventory.server_create_item(definition.item_id, 1) == unreal.PDItemContainerResult.SUCCESS
        entry = next(e for e in inventory.get_entries() if e.item.item_id.export_text() == definition.item_id.export_text())
        target = next((e for e in inventory.get_equipment_entries() if e.slot_index == 0), None)
        command = unreal.PDInventoryCommand(type=unreal.PDInventoryCommandType.EQUIP, source_slot=entry.slot_index,
            expected_source_id=entry.item.instance_id, expected_source_quantity=entry.item.quantity, target_slot=0,
            expected_target_id=target.item.instance_id if target else unreal.Guid())
        assert unreal.TPSPortTestLibrary.queue_inventory_command(commands, command, 0)
    equip()

    def sample(now):
        row = {'t':now, 'phase':state['phase'], 'phase_t':now-state['phase_at'], 'peers':[]}
        for p in peers:
            mesh = p.get_editor_property('mesh')
            anim = mesh.get_anim_instance()
            selected = anim.get_editor_property('CurrentSelectedAnim')
            database = anim.get_editor_property('CurrentSelectedDatabase')
            tags = [str(t) for t in anim.get_editor_property('CurrentDatabaseTags')]
            bone_names = ['pelvis','spine_03','thigh_l','calf_l','foot_l','thigh_r','calf_r','foot_r','hand_l','hand_r']
            bones = {b:[float(getattr(mesh.get_socket_location(b),a)) for a in ['x','y','z']] for b in bone_names}
            assert all(math.isfinite(v) for t in bones.values() for v in t)
            row['peers'].append({'pawn':p.get_path_name(),'role':str(p.get_local_role()),
                'selection':selected.get_path_name() if selected else None, 'database':database.get_path_name() if database else None,
                'tags':tags, 'hold_weight':float(anim.get_editor_property('TPSHoldArmsWeight')),
                'aim_weight':float(anim.get_editor_property('TPSAimWeight')), 'held_pose':str(anim.get_editor_property('HeldPose')),
                'speed':math.hypot(p.get_velocity().x,p.get_velocity().y), 'bones_world':bones})
        state['rows'].append(row)

    def finish():
        state['done'] = True
        subsystem.inject_input_vector_for_action(move, unreal.Vector(), [], [])
        unreal.unregister_slate_post_tick_callback(state['handle'])
        failures = list(state['errors'])
        recording_result = json.loads((Path(recording)/'Result.json').read_text(encoding='utf-8')) if (Path(recording)/'Result.json').exists() else None
        if not recording_result or not recording_result['passed']:
            failures.append('Ground input recorder did not pass')
        for phase, rifle in [('ground',True),('drop_moving',False),('reequip_moving',True),('settled',True)]:
            rows = [r for r in state['rows'] if r['phase'] == phase and r['phase_t'] >= 1.0]
            if not rows:
                failures.append('Missing settled samples: '+phase)
                continue
            for pi in range(2):
                body = [r['peers'][pi] for r in rows]
                if not all(bool(p['selection'] and p['selection'].startswith(RIFLE)) == rifle for p in body):
                    failures.append('Wrong motion set: '+phase+' peer '+str(pi))
                if not all(abs(p['hold_weight']-(0. if rifle else 1.)) < .01 for p in body):
                    failures.append('Hold did not follow the motion set: '+phase+' peer '+str(pi))
                if any(p['aim_weight'] > .001 for p in body):
                    failures.append('Unrequested aiming during ground probe')
        result = {'passed':not failures,'failures':failures,'input_cases':len(recording_result['cases']) if recording_result else 0,
            'recording':recording,'frames':state['frames'],'roles':[str(p.get_local_role()) for p in peers],
            'moving_drop_and_reequip':True,'appearance':appearance}
        (OUT/'Samples.jsonl').write_text('\n'.join(json.dumps(r) for r in state['rows']),encoding='utf-8')
        (OUT/'Result.json').write_text(json.dumps(result,indent=2),encoding='utf-8')
        print('RIFLE_RUNTIME_FINISHED',result['passed'],failures)

    def tick(_delta):
        if state.get('busy'):
            return
        state['busy'] = True
        try:
            now = pawn.get_game_time_since_creation()
            if state['phase'] == 'ground' and getattr(unreal,'_animation_completion_probe',None) is None:
                state['phase'] = 'drop_moving';state['phase_at'] = now
                assert unreal.TPSPortTestLibrary.queue_world_call(held,'TryDropHeldItem',0)
            elif state['phase'] == 'drop_moving' and now-state['phase_at'] >= 2.5:
                state['phase'] = 'reequip_moving';state['phase_at'] = now;equip()
            elif state['phase'] == 'reequip_moving' and now-state['phase_at'] >= 2.5:
                state['phase'] = 'settled';state['phase_at'] = now
                subsystem.inject_input_vector_for_action(move,unreal.Vector(),[],[])
            elif state['phase'] == 'settled' and now-state['phase_at'] >= 2.:
                finish();return
            if state['phase'] in ['drop_moving','reequip_moving']:
                subsystem.inject_input_vector_for_action(move,unreal.Vector(0,1,0),[],[])
            if now-state['sample_at'] >= .03:
                sample(now);state['sample_at'] = now
            if now-state['capture_at'] >= .15:
                name='frame_'+str(len(state['frames'])).zfill(4)+'.png'
                unreal.SystemLibrary.execute_console_command(pawn,'Shot filename='+str(OUT/name)+' -nosuffix',controller)
                state['frames'].append({'file':name,'t':now,'phase':state['phase']})
                state['capture_at']=now
        except Exception:
            state['errors'].append(traceback.format_exc());finish()
        finally:
            state['busy']=False
    state['handle']=unreal.register_slate_post_tick_callback(tick)
    print('RIFLE_RUNTIME_STARTED',label)
