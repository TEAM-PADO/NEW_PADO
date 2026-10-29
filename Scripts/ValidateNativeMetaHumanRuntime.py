"""One listen-server PIE probe of native MetaHuman locomotion, attachment and montage playback."""
import json
import math
import time
import traceback
from pathlib import Path
import unreal

REPORT=Path('F:/UE_Project/NEW_PADO/Saved/MetaHumanNativeMigration')
DEST='/Game/PADO/Player/Anims/MHC/'

def require(value,message):
    if not value: raise RuntimeError(message)

def start():
    initial=json.loads(unreal.TPSPortTestLibrary.capture_pie_state())
    server=next(w for w in initial['worlds'] if w['net_mode'] in ['ListenServer','Listen Server'])
    client=next(w for w in initial['worlds'] if w['net_mode']=='Client')
    local=next(p for p in client['pawns'] if p['locally_controlled'])
    host=unreal.find_object(None,server['pawns'][0]['path'])
    pawn=unreal.find_object(None,local['path'])
    samples=[]
    state={'pawn':pawn,'host':host,'samples':samples,'errors':[],'started':time.monotonic(),'game_started':pawn.get_game_time_since_creation(),'stage':0,'created':[]}
    unreal._native_mhc_probe=state

    def capture(label):
        snapshot=json.loads(unreal.TPSPortTestLibrary.capture_pie_state())
        rows=[]
        for world in snapshot['worlds']:
            for info in world['pawns']:
                actor=unreal.find_object(None,info['path'])
                mesh=actor.get_editor_property('mesh')
                anim=mesh.get_anim_instance()
                require(isinstance(anim,unreal.TPSAnimInstance),'Missing native locomotion '+info['path'])
                require('SKM_UEFN' not in mesh.get_editor_property('skeletal_mesh_asset').get_path_name(),'Mannequin still drives runtime')
                require(not any(c.get_name()=='Body' for c in actor.get_components_by_class(unreal.SkeletalMeshComponent)),'Redundant Body remains')
                hand=actor.get_component_by_class(unreal.PDHeldItemComponent)
                health=actor.get_component_by_class(unreal.PDHealthComponent)
                require(health.get_ragdoll_mesh()==mesh,'Ragdoll does not resolve the native MetaHuman mesh')
                rifle=unreal.load_asset('/Game/PADO/Item/Definition/DA_Item_AssaultRifle')
                require(hand.get_attachment_component_for_item(rifle)==mesh,'Weapon attachment does not resolve native MetaHuman mesh')
                db=anim.get_editor_property('CurrentSelectedDatabase')
                seq=anim.get_editor_property('CurrentSelectedAnim')
                if db: require(db.get_path_name().startswith(DEST),'Legacy Motion Matching database')
                if seq: require(seq.get_path_name().startswith(DEST),'Legacy selected animation')
                if world['net_mode']=='Client': require(db and seq,'Motion Matching has not selected a native animation')
                for bone in ['pelvis','foot_l','foot_r','hand_l','hand_r']:
                    loc=mesh.get_socket_location(bone)
                    require(all(math.isfinite(v) for v in [loc.x,loc.y,loc.z]),'Invalid bone pose '+bone)
                post=mesh.get_post_process_instance()
                require(isinstance(post,unreal.PDMetaHumanAnimInstance),'Final hand post-process missing')
                rows.append({'world':world['net_mode'],'actor':info['path'],'mesh':mesh.get_editor_property('skeletal_mesh_asset').get_path_name(),'database':db.get_path_name() if db else None,'sequence':seq.get_path_name() if seq else None,'speed':anim.get_editor_property('Speed2D'),'post_process':post.get_class().get_path_name()})
        samples.append({'label':label,'rows':rows})

    def finish():
        for obj in state['created']:
            if unreal.SystemLibrary.is_valid(obj): obj.destroy_actor()
        report={'success':not state['errors'],'errors':state['errors'],'samples':samples}
        (REPORT/'PIEValidation.json').write_text(json.dumps(report,indent=2,ensure_ascii=False),encoding='utf-8')
        unreal.unregister_slate_post_tick_callback(state['handle'])
        unreal._native_mhc_probe=None
        print('MHC_NATIVE_PIE_COMPLETE',report['success'],state['errors'])

    def tick(_delta):
        try:
            elapsed=pawn.get_game_time_since_creation()-state['game_started']
            if state['stage']==0 and elapsed>1:
                capture('Idle')
                require(unreal.TPSPortTestLibrary.drive_client(client['pie_instance'],3.0,unreal.Vector2D(0,1),False,False,unreal.Rotator(yaw=90)),'Cannot drive local client')
                state['stage']=1
            elif state['stage']==1 and elapsed>3:
                capture('Moving')
                require(any(r['speed']>10 for r in samples[-1]['rows'] if r['world']=='Client'),'Locomotion did not advance')
                pawn.set_crouch_intent(True)
                state['stage']=2
            elif state['stage']==2 and elapsed>5:
                capture('Crouched')
                pawn.set_crouch_intent(False)
                pawn.jump()
                state['stage']=3
            elif state['stage']==3 and elapsed>5.4:
                capture('Jumping')
                pawn.stop_jumping()
                state['stage']=4
            elif state['stage']==4 and elapsed>8:
                capture('Landed')
                anim=host.get_editor_property('mesh').get_anim_instance()
                montage=unreal.load_asset(DEST+'Weapons/Rifle/MHC_MM_Rifle_Reload_Montage')
                require(montage and anim.montage_play(montage)>0,'Native MetaHuman reload montage cannot play')
                state['stage']=5
            elif state['stage']==5 and elapsed>8.4:
                capture('ReloadMontage')
                state['stage']=6
            elif state['stage']==6 and elapsed>11:
                capture('Finished')
                finish()
        except Exception:
            state['errors'].append(traceback.format_exc())
            finish()
    state['handle']=unreal.register_slate_post_tick_callback(tick)
    print('MHC_NATIVE_PIE_STARTED')
