"""Use existing project MetaHumans for the three station service appearances.

Only this map's actor instances change. Native service actors own interactions.
"""
import json
from pathlib import Path
import unreal as u

MAP='/Game/PADO/Levels/Station/DeepStation/L_Station_Deep'
world=u.get_editor_subsystem(u.UnrealEditorSubsystem).get_editor_world()
assert world.get_path_name().split('.')[0]==MAP
actors=u.get_editor_subsystem(u.EditorActorSubsystem)
for actor in list(actors.get_all_level_actors()):
    if ('StationAppearance' in [str(t) for t in actor.tags]
        or actor.get_actor_label()=='Appearance fit test'):
        actors.destroy_actor(actor)
idle=u.load_asset('/Game/PADO/Player/Anims/MHC/GASP/Characters/MHC_Mannequin/Animations/Idle/M_Neutral_Stand_Idle_Loop')
assert idle
report=[]
for role,character in [('Blacksmith','Frigate'),('Supplier','Echo'),('CoreSpecialist','RangedEnemy')]:
    npc=next(a for a in actors.get_all_level_actors() if a.get_actor_label()==role+' service NPC')
    native=npc.get_component_by_class(u.SkeletalMeshComponent)
    native.set_visibility(False)
    native.set_hidden_in_game(True)
    pos=npc.get_actor_location();pos.z=2
    visual=actors.spawn_actor_from_class(
        u.load_asset('/Game/PADO/MHC/'+character+'/BP_'+character).generated_class(),
        pos,u.Rotator(yaw=npc.get_actor_rotation().yaw-90))
    visual.set_actor_label(role+' project character appearance')
    visual.set_folder_path('DeepStation/Gameplay/Service appearances')
    visual.tags=[u.Name('DeepStation'),u.Name('StationAppearance')]
    visual.attach_to_actor(npc,'None',u.AttachmentRule.KEEP_WORLD,
        u.AttachmentRule.KEEP_WORLD,u.AttachmentRule.KEEP_WORLD,False)
    body=next(c for c in visual.get_components_by_class(u.SkeletalMeshComponent) if c.get_name()=='Body')
    skeleton=body.skeletal_mesh_asset.get_editor_property('skeleton')
    idle_skeleton=idle.get_editor_property('skeleton')
    assert (skeleton==idle_skeleton or any(skeleton.get_path_name() in str(s)
        for s in idle_skeleton.get_editor_property('compatible_skeletons')))
    body.set_animation_mode(u.AnimationMode.ANIMATION_SINGLE_NODE)
    body.set_editor_property('animation_data',u.SingleAnimationPlayData(
        anim_to_play=idle,saved_looping=True,saved_playing=True,saved_play_rate=1.0))
    body.set_update_animation_in_editor(True)
    body.set_position(.5,False)
    for component in visual.get_components_by_class(u.PrimitiveComponent):
        component.set_collision_enabled(u.CollisionEnabled.NO_COLLISION)
    for component in visual.get_components_by_class(u.SkeletalMeshComponent):
        if component.get_name().startswith('SkeletalMesh'):
            component.set_leader_pose_component(body)
    lod=visual.get_component_by_class(u.LODSyncComponent)
    if lod:lod.set_editor_property('forced_lod',2)
    report.append({'role':role,'appearance':character,'reused_project_character':True})
u.EditorLoadingAndSavingUtils.save_map(world,MAP)
(Path(u.Paths.project_dir())/'Saved/DeepStation/npc_appearances.json').write_text(json.dumps(report,indent=2))
print('STATION_APPEARANCES_SAVED',report)
