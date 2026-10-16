"""Transient PIE equipment/pose inspection. Never changes inventory or saves a map."""
from pathlib import Path
import json
import math
import unreal

OUTPUT = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir())) / 'QuantumMigration'
GEAR = {
    'helmet': '/Game/MF_Military_MegaBundle/Mesh/Female/Helmet_Modules/Helmet_Basic_Plus/SKM_F_Helmet_Basic_Plus_Bege',
    'vest': '/Game/MF_Military_MegaBundle/Mesh/Female/Chest_Modules/VestDrops_2_Drops_1/SKM_F_VestDrops_2_Drops_1_Bege',
    'backpack': '/Game/MF_Military_MegaBundle/Mesh/Female/Backpack_Modules/Backpack_ncl/SKM_F_Backpack_Bege',
}
BONES = ['pelvis', 'spine_01', 'spine_05', 'head', 'clavicle_l', 'clavicle_r', 'upperarm_l', 'upperarm_r']


def distance(a, b):
    return math.sqrt((a.x-b.x)**2 + (a.y-b.y)**2 + (a.z-b.z)**2)


def spawn(context, actor_class, transform):
    # These public reflected spawning functions are marked BlueprintInternalUseOnly
    # and therefore have no generated Python aliases in UE 5.8.
    library = unreal.get_default_object(unreal.load_class(None, '/Script/Engine.GameplayStatics'))
    actor = library.call_method('BeginDeferredActorSpawnFromClass',
                                args=(context, actor_class.static_class(), transform,
                                      unreal.SpawnActorCollisionHandlingMethod.ALWAYS_SPAWN))
    library.call_method('FinishSpawningActor', args=(actor, transform))
    return actor


def attach(pawn):
    assert '/UEDPIE_' in pawn.get_path_name() or 'UEDPIE_' in pawn.get_path_name(), 'Requires a PIE pawn'
    body = next(c for c in pawn.get_components_by_class(unreal.SkeletalMeshComponent) if c.get_name() == 'Body')
    state = {'pawn': pawn, 'body': body, 'gear': {}, 'samples': []}
    for name, path in GEAR.items():
        actor = spawn(pawn, unreal.SkeletalMeshActor, pawn.get_actor_transform())
        comp = actor.get_component_by_class(unreal.SkeletalMeshComponent)
        comp.set_skeletal_mesh_asset(unreal.load_asset(path))
        comp.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
        actor.attach_to_component(body, 'None', unreal.AttachmentRule.SNAP_TO_TARGET,
                                  unreal.AttachmentRule.SNAP_TO_TARGET, unreal.AttachmentRule.SNAP_TO_TARGET, False)
        comp.set_leader_pose_component(body)
        state['gear'][name] = {'actor': actor, 'component': comp}
    unreal._quantum_equipment_probe = state
    print('Attached temporary Quantum gear to ' + pawn.get_path_name())


def sample(label):
    state = unreal._quantum_equipment_probe
    pawn, body = state['pawn'], state['body']
    velocity = pawn.get_velocity()
    instance = body.get_anim_instance()
    row = {'label': label, 'body_mesh': body.get_editor_property('skeletal_mesh_asset').get_path_name(),
           'body_anim': instance.get_class().get_path_name() if instance else None,
           'forced_lod': pawn.get_component_by_class(unreal.LODSyncComponent).get_editor_property('ForcedLOD'),
           'speed': math.hypot(velocity.x, velocity.y),
           'crouched': bool(pawn.get_editor_property('bIsCrouched')), 'gear': {}}
    for name, item in state['gear'].items():
        comp = item['component']
        deltas = {bone: distance(comp.get_socket_location(bone), body.get_socket_location(bone)) for bone in BONES}
        row['gear'][name] = {'max_bone_delta_cm': max(deltas.values()), 'bone_deltas_cm': deltas,
                              'leader_matches_body': comp.get_editor_property('leader_pose_component') == body}
    state['samples'].append(row)
    OUTPUT.mkdir(parents=True, exist_ok=True)
    (OUTPUT / 'runtime_samples.json').write_text(json.dumps(state['samples'], indent=2), encoding='utf-8')
    print('QUANTUM_RUNTIME=' + json.dumps(row))
    return row


def capture(label, rear=False):
    state = unreal._quantum_equipment_probe
    pawn = state['pawn']
    origin = pawn.get_actor_location()
    # Scene capture excludes UI overlays and writes a reproducible inspection image.
    camera = spawn(pawn, unreal.SceneCapture2D, unreal.Transform())
    location = origin + pawn.get_actor_forward_vector() * (-280 if rear else 280) + pawn.get_actor_right_vector() * 220 + unreal.Vector(0, 0, 90)
    target = origin + unreal.Vector(0, 0, 0)
    camera.set_actor_location(location, False, True)
    camera.set_actor_rotation(unreal.MathLibrary.find_look_at_rotation(location, target), False)
    light = spawn(pawn, unreal.PointLight, unreal.Transform(location=location + unreal.Vector(0, 0, 60)))
    light_component = light.get_component_by_class(unreal.PointLightComponent)
    light_component.set_intensity(25000.0)
    light_component.set_attenuation_radius(1000.0)
    comp = camera.get_component_by_class(unreal.SceneCaptureComponent2D)
    target_texture = unreal.RenderingLibrary.create_render_target2d(pawn, 1200, 1200, unreal.TextureRenderTargetFormat.RTF_RGBA8)
    comp.set_editor_property('texture_target', target_texture)
    comp.set_editor_property('capture_source', unreal.SceneCaptureSource.SCS_FINAL_COLOR_LDR)
    comp.set_editor_property('capture_every_frame', False)
    comp.set_editor_property('fov_angle', 42.0)
    comp.capture_scene()
    path = OUTPUT / 'Images'
    path.mkdir(parents=True, exist_ok=True)
    unreal.RenderingLibrary.export_render_target(pawn, target_texture, str(path), label + '.png')
    camera.destroy_actor()
    light.destroy_actor()
    print('QUANTUM_IMAGE=' + str(path / (label + '.png')))


def cleanup():
    state = getattr(unreal, '_quantum_equipment_probe', None)
    if state:
        for item in state['gear'].values():
            item['actor'].destroy_actor()
        del unreal._quantum_equipment_probe
