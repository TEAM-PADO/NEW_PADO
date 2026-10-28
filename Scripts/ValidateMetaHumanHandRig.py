"""One focused Editor/PIE verification batch for visible-body hand IK.

PIE actors and the weapon are transient. Cleanup destroys them before stopping
the session; this module does not modify inventories, body assets or a map.
"""
import json
import math
import re
import shutil
import traceback
import unreal
import ConfigureMetaHumanHandRig as setup
from ConfigurePlayerBodyLayers import blocks


def distance(a, b):
    return math.sqrt(sum((getattr(a, n) - getattr(b, n)) ** 2 for n in ('x', 'y', 'z')))


def normalized(text, old_path=None, new_path=None):
    if old_path:
        text = text.replace(old_path, new_path)
    text = re.sub(r'NSLOCTEXT\("[^"]*",\s*"[^"]*",\s*("(?:\\.|[^"\\])*")\)', lambda m: m.group(1), text)
    text = re.sub(r'INVTEXT\(("(?:\\.|[^"\\])*")\)', lambda m: m.group(1), text)
    lines = []
    for line in text.splitlines():
        if 'CustomProperties Pin' in line and 'LinkedTo=' not in line:
            line = re.sub(r'PinId=[A-Fa-f0-9]+', 'PinId=UNCONNECTED', line)
        if not re.match(r'\s*(?:ErrorType|ErrorMsg|bHasCompilerMessage)=', line):
            lines.append(line)
    return '\n'.join(lines)


def validate_assets():
    report = {'source': {}, 'post_process': {}, 'bodies': {}}
    before = blocks(json.loads((setup.BACKUP/'ABP_PADOPlayer.json').read_text(encoding='utf-8'))['t3d_text'])
    after = setup.checked(unreal.CURemoteLibrary.export_blueprint_nodes_to_text(setup.SOURCE, 'AnimGraph'))
    current = blocks(after['t3d_text'])
    removed = ['PDHands_ControlRig'] + ['PDHands_Input' + str(i) for i in range(4)]
    assert set(current) == set(before) - set(removed)
    for name in current:
        if name not in ['AnimGraphNode_ComponentToLocalSpace_2', 'AnimGraphNode_PoseSearchHistoryCollector_0']:
            assert normalized(before[name]) == normalized(current[name]), name
    assert 'AnimGraphNode_ComponentToLocalSpace_2' in current['AnimGraphNode_PoseSearchHistoryCollector_0']
    report['source'] = {'nodes': len(current), 'removed_old_hand_stage': True, 'existing_logic_preserved': True}
    (setup.BACKUP/'AfterSource.json').write_text(json.dumps(after), encoding='utf-8')

    original = blocks(json.loads((setup.BACKUP/'ABP_Body_PostProcess.json').read_text(encoding='utf-8'))['t3d_text'])
    result = setup.checked(unreal.CURemoteLibrary.export_blueprint_nodes_to_text(setup.POST, 'AnimGraph'))
    post = blocks(result['t3d_text'])
    assert len(post) == len(original) + 5
    final_original = re.search(r'LinkedTo=\((\w+) [A-Fa-f0-9]+', original['AnimGraphNode_Root_0']).group(1)
    def duplicate_semantics(text, final_output=False):
        # UE duplicates Blueprint node/member identities while preserving their
        # names, properties, pin types/defaults and actual graph links.
        text = re.sub(r'NodeGuid=[A-Fa-f0-9]+', 'NodeGuid=DUPLICATED', text)
        text = re.sub(r'MemberGuid=[A-Fa-f0-9]+', 'MemberGuid=DUPLICATED', text)
        if final_output:
            text = '\n'.join(re.sub(r'LinkedTo=\([^)]*\)', 'LinkedTo=(NEW_FINAL_STAGE)', line)
                if 'PinName="Pose"' in line and 'EGPD_Output' in line else line for line in text.splitlines())
        return text
    for name in original:
        if name != 'AnimGraphNode_Root_0':
            assert duplicate_semantics(normalized(original[name], setup.ORIGINAL_POST + '.ABP_Body_PostProcess',
                setup.POST + '.ABP_PDMetaHuman_PostProcess'),name==final_original) == \
                duplicate_semantics(normalized(post[name]),name==final_original), name
    assert 'PDMetaHuman_Hands' in post['AnimGraphNode_Root_0']
    assert final_original in post['PDMetaHuman_Hands']
    assert 'OutputBonesToTransfer=' in post['PDMetaHuman_Hands']
    for name in setup.ARMS:
        assert 'BoneName="' + name + '"' in post['PDMetaHuman_Hands']
    report['post_process'] = {'nodes': len(post), 'original_nodes_preserved': len(original), 'hand_outputs': setup.ARMS}
    (setup.BACKUP/'AfterPostProcess.json').write_text(json.dumps(result), encoding='utf-8')
    state = json.loads((setup.BACKUP/'StateBefore.json').read_text(encoding='utf-8'))
    for name, path in setup.BODIES.items():
        mesh = unreal.load_asset(path)
        sockets = setup.socket_state(mesh)
        for socket, previous in state['bodies'][path]['sockets'].items():
            assert sockets[socket] == previous, (name, socket)
        assert set(sockets) == set(setup.SOCKETS)
        assert mesh.get_editor_property('post_process_anim_blueprint') == unreal.load_asset(setup.POST).generated_class()
        report['bodies'][name] = {'existing_sockets_preserved': True, 'post_process_assigned': True}
    for path in setup.RETARGETS:
        before = setup.checked((setup.BACKUP/(path.rsplit('/',1)[1]+'.json')).read_text(encoding='utf-8'))
        after = setup.checked(unreal.CURemoteLibrary.export_blueprint_nodes_to_text(path,'AnimGraph'))
        assert normalized(before['t3d_text']) == normalized(after['t3d_text']), path
    assert setup.checked(unreal.CURemoteLibrary.get_component_default(
        setup.PLAYER, 'HeldItemComponent.AttachmentComponent'))['value'] == state['player_attachment']
    report['runtime_retarget_graphs_unchanged'] = True
    report['success'] = True
    (setup.BACKUP/'AssetValidation.json').write_text(json.dumps(report,indent=2),encoding='utf-8')
    print('ASSET_VALIDATION',json.dumps(report))


def spawn(context, cls, transform):
    lib = unreal.get_default_object(unreal.load_class(None, '/Script/Engine.GameplayStatics'))
    actor = lib.call_method('BeginDeferredActorSpawnFromClass', args=(context, cls, transform,
        unreal.SpawnActorCollisionHandlingMethod.ALWAYS_SPAWN))
    lib.call_method('FinishSpawningActor', args=(actor, transform))
    return actor


def spawn_weapon(pawn, definition):
    lib = unreal.get_default_object(unreal.load_class(None, '/Script/Engine.GameplayStatics'))
    transform=pawn.get_actor_transform()
    actor=lib.call_method('BeginDeferredActorSpawnFromClass',args=(pawn,unreal.PDWorldItemActor.static_class(),
        transform,unreal.SpawnActorCollisionHandlingMethod.ALWAYS_SPAWN))
    assert actor.initialize_item(definition)
    lib.call_method('FinishSpawningActor',args=(actor,transform))
    return actor


def start_runtime():
    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world()
    assert world and 'UEDPIE_' in world.get_path_name()
    pawn = unreal.GameplayStatics.get_player_character(world, 0)
    assert pawn
    hand = pawn.get_component_by_class(unreal.PDHeldItemComponent)
    assert not hand.get_held_item(), 'Preserve an existing held item; use a clean PIE session.'
    body = next(c for c in pawn.get_components_by_class(unreal.SkeletalMeshComponent) if c.get_name() == 'Body')
    state = {'pawn': pawn, 'body': body, 'hand': hand, 'rows': [],
        'original_mesh': body.get_editor_property('skeletal_mesh_asset'),
        'original_anim_class': body.get_editor_property('anim_class')}
    unreal._mh_hand_validation = state
    definition = unreal.load_asset('/Game/PADO/Item/Definition/DA_Item_AssaultRifle')
    weapon = spawn_weapon(pawn, definition)
    state['weapon'] = weapon
    assert hand.try_pick_up(weapon)
    assert hand.get_attachment_component_for_item(definition) == body
    pawn.set_aim_intent(True)
    print('RUNTIME_STARTED',pawn.get_path_name())


def sample(label, expect_released=False, max_error=0.2):
    s = unreal._mh_hand_validation
    body, pawn, weapon = s['body'], s['pawn'], s['weapon']
    post = body.get_post_process_instance()
    assert isinstance(post, unreal.PDMetaHumanAnimInstance), str(post)
    target = unreal.MathLibrary.compose_transforms(post.tps_left_hand_target_relative, body.get_socket_transform('hand_r'))
    left = body.get_socket_transform('hand_l')
    err = distance(target.translation, left.translation)
    weapon_mesh = weapon.get_item_mesh()
    grip = unreal.MathLibrary.compose_transforms(weapon.get_item_definition().presentation.hand_ik.left_hand_target,
        weapon_mesh.get_socket_transform(pawn.mesh.get_anim_instance().active_left_hand_grip))
    row = {'label': label, 'mesh': body.get_editor_property('skeletal_mesh_asset').get_path_name(),
        'main_anim': body.get_anim_instance().get_class().get_path_name(),
        'post_anim': post.get_class().get_path_name(), 'weight': post.tps_left_hand_ik_weight,
        'release_curve': post.get_curve_value('DisableLeftHandIK'),
        'relative_target_error_cm':err, 'weapon_target_error_cm':distance(grip.translation,left.translation),
        'source_vs_body_right_hand_cm':distance(pawn.mesh.get_socket_location('hand_r'),body.get_socket_location('hand_r')),
        'attached_to_body':weapon.root_component.get_attach_parent()==body}
    assert row['attached_to_body']
    assert row['weight'] > 0.99
    if expect_released:
        assert row['release_curve'] > 0.99 and err > 1.0, row
    else:
        assert row['release_curve'] < 0.01 and err < max_error and row['weapon_target_error_cm'] < max_error, row
    s['rows'].append(row)
    (setup.BACKUP/'RuntimeValidation.json').write_text(json.dumps(s['rows'],indent=2),encoding='utf-8')
    print('BODY_SAMPLE',json.dumps(row))


def switch_body(name):
    s=unreal._mh_hand_validation
    assert name in setup.BODIES
    s['body'].set_skeletal_mesh_asset(unreal.load_asset(setup.BODIES[name]))
    path=setup.RETARGETS[1 if name=='Quantum' else 0]
    s['body'].set_anim_instance_class(unreal.load_asset(path).generated_class())
    print('BODY_SWITCHED',name)


def cleanup():
    s=getattr(unreal,'_mh_hand_validation',None)
    if not s: return
    s['pawn'].set_aim_intent(False)
    if s.get('weapon'):
        if s['hand'].get_held_item():
            assert s['hand'].destroy_held_item()
        elif unreal.SystemLibrary.is_valid(s['weapon']):
            s['weapon'].destroy_actor()
    s['body'].set_skeletal_mesh_asset(s['original_mesh'])
    s['body'].set_anim_instance_class(s['original_anim_class'])
    del unreal._mh_hand_validation
    print('TRANSIENT_TEST_CLEANED')


def start_body_batch(calibrate=False):
    """Pose sampling for initial grip fitting, or verification of the finished setup."""
    assert not (calibrate and (setup.ROOT/'Saved/MetaHumanHandRig/NamedGrips/Migration.json').exists()), \
        'Named grips are active; fit weapon mesh sockets instead of recalibrating the old mesh-space target.'
    s=unreal._mh_hand_validation
    assert not s.get('tick_handle'), 'A batch is already running.'
    weapons=['AssaultRifle','Pistol','Shotgun','SniperRifle']
    s['batch']={'calibrate':calibrate,'index':0,'phase':'setup','elapsed':0.0,
        'cases':[(b,w) for b in setup.BODIES for w in weapons],'rows':[],'complete':False}
    if calibrate:
        s['original_grips']={}
        for name in weapons:
            path='/Game/PADO/Item/Definition/DA_Item_'+name
            d=unreal.load_asset(path)
            s['original_grips'][name]=d.presentation.hand_ik.left_hand_target.copy()
            dst=setup.BACKUP/('Packages/'+path.removeprefix('/Game/')+'.uasset')
            dst.parent.mkdir(parents=True,exist_ok=True)
            if not dst.exists():shutil.copy2(setup.ROOT/('Content/'+path.removeprefix('/Game/')+'.uasset'),dst)

    def finish(error=None):
        batch=s['batch']
        if error:batch['error']=error
        batch['complete']=True
        unreal.unregister_slate_post_tick_callback(s.pop('tick_handle'))
        filename='GripReachSamples.json' if calibrate else 'BodyWeaponValidation.json'
        (setup.BACKUP/filename).write_text(json.dumps(batch,indent=2),encoding='utf-8')
        print('BODY_BATCH_FINISHED',filename,error or 'success')

    def tick(dt):
        try:
            batch=s['batch']
            body_name,weapon_name=batch['cases'][batch['index']]
            if batch['phase']=='setup':
                if s.get('weapon'):
                    assert s['hand'].destroy_held_item()
                    s['weapon']=None
                switch_body(body_name)
                definition=unreal.load_asset('/Game/PADO/Item/Definition/DA_Item_'+weapon_name)
                w=spawn_weapon(s['pawn'],definition)
                s['weapon']=w
                assert s['hand'].try_pick_up(w)
                s['pawn'].set_aim_intent(True)
                batch['phase']='settle';batch['elapsed']=0.0
                return
            batch['elapsed']+=dt
            if batch['elapsed']<2.0:return
            if calibrate:
                b,w=s['body'],s['weapon']
                t=w.get_item_definition().presentation.hand_ik.left_hand_target
                wt=w.get_item_mesh().get_world_transform()
                goal=unreal.MathLibrary.compose_transforms(t,wt).translation
                shoulder=b.get_socket_location('upperarm_l');elbow=b.get_socket_location('lowerarm_l');hand=b.get_socket_location('hand_l')
                reach=distance(shoulder,elbow)+distance(elbow,hand)
                unit=unreal.MathLibrary.compose_transforms(unreal.Transform(location=unreal.Vector(0,-1,0)),wt).translation-wt.translation
                r=goal-shoulder
                dot=lambda a,b:sum(getattr(a,n)*getattr(b,n) for n in ('x','y','z'))
                aa=dot(unit,unit);bb=2*dot(r,unit);cc=dot(r,r)-(reach-2.0)**2
                disc=bb*bb-4*aa*cc
                assert cc<=0 or disc>=0,(body_name,weapon_name,'No reachable point along the foregrip axis')
                shift=0.0 if cc<=0 else max(0.0,(-bb-math.sqrt(disc))/(2*aa))
                assert shift<20.0,(body_name,weapon_name,shift)
                batch['rows'].append({'body':body_name,'weapon':weapon_name,'reach_cm':reach,
                    'initial_goal_distance_cm':distance(shoulder,goal),'required_slide_back_cm':shift})
            else:
                sample(body_name+' '+weapon_name+' ADS')
                batch['rows'].append(s['rows'][-1])
            batch['index']+=1
            if batch['index']==len(batch['cases']):finish()
            else:batch['phase']='setup'
        except Exception:
            finish(traceback.format_exc())

    s['tick_handle']=unreal.register_slate_post_tick_callback(tick)
    print('BODY_BATCH_STARTED','calibration' if calibrate else 'validation',len(s['batch']['cases']))


def apply_grip_fitting():
    s=unreal._mh_hand_validation
    batch=s['batch']
    assert batch['calibrate'] and batch['complete'] and not batch.get('error'),batch
    shifts={}
    for name,original in s['original_grips'].items():
        need=max(row['required_slide_back_cm'] for row in batch['rows'] if row['weapon']==name)
        shift=math.ceil(need*10)/10
        d=unreal.load_asset('/Game/PADO/Item/Definition/DA_Item_'+name)
        p=d.presentation;ik=p.hand_ik;t=original.copy()
        v=t.translation;t.translation=unreal.Vector(v.x,v.y-shift,v.z)
        ik.set_editor_property('left_hand_target',t);p.set_editor_property('hand_ik',ik)
        d.set_editor_property('presentation',p)
        # EditorAssetLibrary refuses package saves during PIE. Save this reviewed
        # fitting after the transient session ends, once validation is complete.
        shifts[name]={'slide_back_cm':shift,'initial_target':str(original),'fitted_target':str(t)}
    (setup.BACKUP/'GripFitting.json').write_text(json.dumps(shifts,indent=2),encoding='utf-8')
    print('GRIP_FITTING',json.dumps(shifts))


def save_grip_fitting():
    """Call after cleanup() and stopping PIE; Unreal rejects package saves in PIE."""
    assert unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world() is None
    fitting=json.loads((setup.BACKUP/'GripFitting.json').read_text(encoding='utf-8'))
    for name in fitting:
        definition=unreal.load_asset('/Game/PADO/Item/Definition/DA_Item_'+name)
        assert unreal.EditorAssetLibrary.save_loaded_asset(definition,False)
    print('GRIP_ASSETS_SAVED',list(fitting))
