"""Create the flying drone enemy's assets from the AdvancedCompanionDroneSystem pack and PADO assets.

- DA_Item_DroneGun: drone-only gun duplicated from DA_Item_AssaultRifle (rifle function values and ammo as
  placeholders). Pack gun mesh SM_AerisSkillGun on the drone's arm_03 bone, no player draw/fire montage,
  its own fire/tracer cues.
- GCN_DroneGunFire / GCN_DroneGunTracer: duplicated from the rifle cues under their own tags. The fire cue
  uses the pack's muzzle flash and shot sound.
- DA_Drone_Equipment: AI equipment preset with the drone gun and rifle ammo (from the rifle-only preset).
- ABP_PDDrone: anim blueprint of PDDroneAnimInstance on the pack skeleton (graph is authored separately).
- BP_PDDrone: PDDrone with the pack mesh, eye socket, engine/death sounds, death effect and the preset.
  Until ABP_PDDrone has a graph the mesh plays the pack idle pose.
- BP_PDDroneController / GA_DroneAttack: empty Blueprint children of PDDroneController / PDDroneAttackAbility, so
  combat, detection, search, patrol and volley values are edited in their Class Defaults. BP_PDDrone uses both.
- M_DroneSearchBeam / MI_DroneSearchBeam: the search light's beam (additive cone; the engine cone mesh on
  BP_PDDrone's SearchBeam). Volumetric fog is not used for the drone light (low resolution, trails on moving lights).

A created asset is set up once; later runs only report, so values tuned in the editor are kept. The only exception is
BP_PDDrone's controller and attack ability (pointed at the two Blueprints while they still use the C++ classes) and
its held item hand socket (arm_03 while it is still the default HandItem) and its search beam (mesh and material while
it has no mesh).
Run through Unreal's PythonScript commandlet after building PADOEditor.
"""
import json

import unreal

PACK = '/Game/AdvancedCompanionDroneSystem/'
DRONE_MESH = PACK + 'Mesh/Drone/Aeris/SKM_AerisDrone'
DRONE_SKELETON = PACK + 'Mesh/Drone/Aeris/SK_AerisDrone'
DRONE_IDLE = PACK + 'Mesh/Drone/Aeris/Animation/AnimationSequence/AS_Aeris_Idle'
GUN_MESH = PACK + 'Mesh/Drone/Aeris/SM_AerisSkillGun'
MUZZLE_FLASH = PACK + 'Particles/NS_MuzzleFlash'
# The pack's Sounds/SC_* root assets are sound concurrency settings; the playable cues are in Sounds/Cues.
SHOT_SOUND = PACK + 'Sounds/Cues/SC_SkillShotGun1'
ENGINE_SOUND = PACK + 'Sounds/Cues/SC_EngineLoop'
ATTENUATION = PACK + 'Sounds/SA_DroneSoundAtenuation'
DEATH_SOUND = PACK + 'Sounds/Cues/SC_SmallExplosion'
DEATH_EFFECT = PACK + 'Particles/NS_DissolveDrone'

RIFLE = '/Game/PADO/Item/Definition/DA_Item_AssaultRifle'
GUN = '/Game/PADO/Item/Definition/AI/Drone/DA_Item_DroneGun'
FX = '/Game/PADO/Item/FX/'
CUES = {
    'DroneGun/GCN_DroneGunFire': ('AssaultRifle/GCN_AssaultRifleFire', 'GameplayCue.Weapon.DroneGun.Fire'),
    'DroneGun/GCN_DroneGunTracer': ('AssaultRifle/GCN_AssaultRifleTracer', 'GameplayCue.Weapon.DroneGun.Tracer'),
}
CUE_TAGS = {
    'GameplayCue.Weapon.AssaultRifle.Fire': 'GameplayCue.Weapon.DroneGun.Fire',
    'GameplayCue.Weapon.AssaultRifle.Tracer': 'GameplayCue.Weapon.DroneGun.Tracer',
}
PRESET_SOURCE = '/Game/PADO/AI/BluePrints/DA/DA_Resident_Middle_Equipment_RifleOnly'
PRESET = '/Game/PADO/AI/BluePrints/DA/DA_Drone_Equipment'
ABP = '/Game/PADO/AI/BluePrints/Drone/ABP_PDDrone'
BP = '/Game/PADO/AI/BluePrints/Drone/BP_PDDrone'
CONTROLLER_BP = '/Game/PADO/AI/BluePrints/Drone/BP_PDDroneController'
ATTACK_BP = '/Game/PADO/AI/BluePrints/Drone/GA_DroneAttack'
BEAM_MESH = '/Engine/BasicShapes/Cone'
BEAM_MATERIAL = '/Game/PADO/AI/BluePrints/Drone/M_DroneSearchBeam'
BEAM_INSTANCE = '/Game/PADO/AI/BluePrints/Drone/MI_DroneSearchBeam'

report = []


def tag(name):
    result = unreal.GameplayTag()
    result.import_text('(TagName="' + name + '")')
    return result


def tag_name(value):
    return str(value.get_editor_property('tag_name'))


def duplicate(source, target):
    if unreal.EditorAssetLibrary.does_asset_exist(target):
        return unreal.load_asset(target), False
    asset = unreal.EditorAssetLibrary.duplicate_asset(source, target)
    if asset is None:
        raise RuntimeError('Could not duplicate ' + source + ' to ' + target)
    return asset, True


def save(asset):
    if not unreal.EditorAssetLibrary.save_loaded_asset(asset, only_if_is_dirty=False):
        raise RuntimeError('Could not save ' + asset.get_path_name())


def load(path):
    asset = unreal.load_asset(path)
    if asset is None:
        raise RuntimeError('Missing asset ' + path)
    return asset


def group_end(text, start):
    """Index just past the parenthesized group that opens at text[start]."""
    depth = 0
    quoted = False
    for index in range(start, len(text)):
        char = text[index]
        if char == '"':
            quoted = not quoted
        elif not quoted and char == '(':
            depth += 1
        elif not quoted and char == ')':
            depth -= 1
            if depth == 0:
                return index + 1
    raise RuntimeError('Unbalanced text: ' + text[start:start + 200])


def split_items(group):
    """Top-level '(...)' items of an exported array group '((...),(...))'."""
    items = []
    index = 1
    while index < len(group) - 1:
        if group[index] == '(':
            end = group_end(group, index)
            items.append(group[index:end])
            index = end
        else:
            index += 1
    return items


def replace_array(text, key, change):
    start = text.find(key + '=(')
    if start < 0:
        raise RuntimeError('No ' + key + ' in ' + text[:300])
    open_index = start + len(key) + 1
    end = group_end(text, open_index)
    items = change(split_items(text[open_index:end]))
    return text[:open_index] + '(' + ','.join(items) + ')' + text[end:]


def with_asset(item, field, asset_path):
    start = item.find(field + '=')
    if start < 0:
        raise RuntimeError('No ' + field + ' in ' + item)
    value_start = start + len(field) + 1
    value_end = group_end(item, value_start) if item[value_start] == '(' else item.find(',', value_start)
    if value_end < 0:
        value_end = len(item) - 1
    return item[:value_start] + '"' + load(asset_path).get_path_name() + '"' + item[value_end:]


def create_cues():
    for target, (source, cue_tag) in CUES.items():
        blueprint, created = duplicate(FX + source, FX + target)
        if created:
            cdo = unreal.get_default_object(blueprint.generated_class())
            cdo.set_editor_property('gameplay_cue_tag', tag(cue_tag))
            if target.endswith('Fire'):
                # The effect fields are default-only and Python refuses to set them on struct copies, so the
                # whole effect struct goes through its text: first muzzle flash and first shot sound become the
                # pack's, the rest (rifle shells) is dropped.
                effects = cdo.get_editor_property('burst_effects')
                text = effects.export_text()
                text = replace_array(text, 'BurstParticles', lambda items: [with_asset(items[0], 'NiagaraSystem', MUZZLE_FLASH)])
                text = replace_array(text, 'BurstSounds', lambda items: [with_asset(items[0], 'Sound', SHOT_SOUND)])
                copy = type(effects)()
                copy.import_text(text)
                cdo.set_editor_property('burst_effects', copy)
                check = cdo.get_editor_property('burst_effects').export_text()
                if 'NS_MuzzleFlash.NS_MuzzleFlash' not in check or 'SC_SkillShotGun1' not in check or 'SC_Shells' in check:
                    raise RuntimeError(target + ': burst effects were not replaced: ' + check[:600])
            unreal.BlueprintEditorLibrary.compile_blueprint(blueprint)
            save(blueprint)
        report.append({'asset': target, 'created': created})


def create_gun():
    asset, created = duplicate(RIFLE, GUN)
    if created:
        asset.set_editor_property('item_id', tag('Item.Id.Weapon.Drone.Gun'))
        asset.set_editor_property('display_name', unreal.Text('드론 총기'))
        asset.set_editor_property('icon', None)
        presentation = asset.get_editor_property('presentation')
        presentation.set_editor_property('skeletal_mesh', None)
        presentation.set_editor_property('static_mesh', load(GUN_MESH))
        presentation.set_editor_property('holder_socket_name_override', 'arm_03')
        asset.set_editor_property('presentation', presentation)
        # The draw montage and fire montage are player animations; the drone body has no slot for them.
        asset.set_editor_property('traits', [t for t in asset.get_editor_property('traits')
                                             if not isinstance(t, unreal.PDItemDrawTrait)])
        action = asset.get_editor_property('use_action')
        montage = action.get_editor_property('action_montage')
        montage.set_editor_property('montage', None)
        action.set_editor_property('action_montage', montage)
        layout = [(tag_name(h.get_editor_property('hook_tag')), list(h.get_editor_property('fragments')))
                  for h in action.get_editor_property('action_hooks')]
        for name, fragments in layout:
            for fragment in fragments:
                if isinstance(fragment, unreal.PDExecuteGameplayCueFragment):
                    current = tag_name(fragment.get_editor_property('cue_tag'))
                    if current in CUE_TAGS:
                        fragment.set_editor_property('cue_tag', tag(CUE_TAGS[current]))
        action.set_editor_property('action_hooks', [
            unreal.PDActionHookStruct(hook_tag=tag(name), fragments=fragments) for name, fragments in layout])
        if unreal.PDItemAuthoringLibrary.validate_item_definition(asset) is None:
            raise RuntimeError(GUN + ': item definition validation failed')
        save(asset)
    report.append({'asset': GUN, 'created': created,
                   'item_id': tag_name(asset.get_editor_property('item_id'))})
    return asset


def create_preset(gun):
    asset, created = duplicate(PRESET_SOURCE, PRESET)
    if created:
        asset.set_editor_property('primary_weapon', gun)
        save(asset)
    report.append({'asset': PRESET, 'created': created,
                   'primary_weapon': asset.get_editor_property('primary_weapon').get_path_name()})
    return asset


def create_anim_blueprint():
    if unreal.EditorAssetLibrary.does_asset_exist(ABP):
        report.append({'asset': ABP, 'created': False})
        return load(ABP)
    factory = unreal.AnimBlueprintFactory()
    factory.set_editor_property('target_skeleton', load(DRONE_SKELETON))
    factory.set_editor_property('parent_class', unreal.PDDroneAnimInstance)
    folder, name = ABP.rsplit('/', 1)
    asset = unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, folder, unreal.AnimBlueprint, factory)
    if asset is None:
        raise RuntimeError('Could not create ' + ABP)
    unreal.BlueprintEditorLibrary.compile_blueprint(asset)
    save(asset)
    report.append({'asset': ABP, 'created': True})
    return asset


def create_blueprint(preset):
    created = not unreal.EditorAssetLibrary.does_asset_exist(BP)
    if created:
        factory = unreal.BlueprintFactory()
        factory.set_editor_property('parent_class', unreal.PDDrone)
        folder, name = BP.rsplit('/', 1)
        blueprint = unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, folder, unreal.Blueprint, factory)
        if blueprint is None:
            raise RuntimeError('Could not create ' + BP)
        unreal.BlueprintEditorLibrary.compile_blueprint(blueprint)
        cdo = unreal.get_default_object(blueprint.generated_class())
        mesh = load(DRONE_MESH)
        body = cdo.get_editor_property('mesh')
        body.set_editor_property('skeletal_mesh_asset', mesh)
        # The pack mesh faces +X like the actor. Center its bounds on the capsule.
        origin = mesh.get_bounds().origin
        body.set_editor_property('relative_location', unreal.Vector(-origin.x, -origin.y, -origin.z))
        body.set_editor_property('animation_mode', unreal.AnimationMode.ANIMATION_SINGLE_NODE)
        play = body.get_editor_property('animation_data')
        play.set_editor_property('anim_to_play', load(DRONE_IDLE))
        play.set_editor_property('saved_looping', True)
        play.set_editor_property('saved_playing', True)
        body.set_editor_property('animation_data', play)
        cdo.set_editor_property('eye_socket_name', 'laser')
        cdo.set_editor_property('engine_sound', load(ENGINE_SOUND))
        cdo.set_editor_property('engine_attenuation', load(ATTENUATION))
        cdo.set_editor_property('death_sound', load(DEATH_SOUND))
        cdo.set_editor_property('death_sound_attenuation', load(ATTENUATION))
        cdo.set_editor_property('death_effect', load(DEATH_EFFECT))
        cdo.get_editor_property('ai_equipment').set_editor_property('equipment_preset', preset)
        unreal.BlueprintEditorLibrary.compile_blueprint(blueprint)
        save(blueprint)
    blueprint = load(BP)
    cdo = unreal.get_default_object(blueprint.generated_class())
    body = cdo.get_editor_property('mesh')
    report.append({
        'asset': BP, 'created': created,
        'mesh': str(body.get_editor_property('skeletal_mesh_asset').get_path_name()),
        'mesh_location': str(body.get_editor_property('relative_location')),
        'anim_mode': str(body.get_editor_property('animation_mode')),
        'eye_socket': str(cdo.get_editor_property('eye_socket_name')),
        'engine_sound': str(cdo.get_editor_property('engine_sound')),
        'preset': str(cdo.get_editor_property('ai_equipment').get_editor_property('equipment_preset')),
        'controller': str(cdo.get_editor_property('ai_controller_class')),
    })


def create_child_blueprint(path, parent_class):
    """Empty Blueprint child whose Class Defaults expose the parent's tuning values."""
    created = not unreal.EditorAssetLibrary.does_asset_exist(path)
    if created:
        factory = unreal.BlueprintFactory()
        factory.set_editor_property('parent_class', parent_class)
        folder, name = path.rsplit('/', 1)
        blueprint = unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, folder, unreal.Blueprint, factory)
        if blueprint is None:
            raise RuntimeError('Could not create ' + path)
        unreal.BlueprintEditorLibrary.compile_blueprint(blueprint)
        save(blueprint)
    report.append({'asset': path, 'created': created})
    return load(path).generated_class()


def connect(source, target, input_names):
    """Connects source's first output to the first of input_names that the target accepts."""
    for name in input_names:
        if unreal.MaterialEditingLibrary.connect_material_expressions(source, '', target, name):
            return
    raise RuntimeError('Could not connect %s to %s %s' % (source.get_name(), target.get_name(), input_names))


def create_beam_material():
    """Additive unlit two-sided beam. Brightest at the light, fades along the cone, at its silhouette, where it meets
    geometry and near the camera. BeamColor/BeamIntensity are set per drone by PDDrone; the rest are tuned in the instance."""
    created = not unreal.EditorAssetLibrary.does_asset_exist(BEAM_MATERIAL)
    if created:
        tools = unreal.AssetToolsHelpers.get_asset_tools()
        folder, name = BEAM_MATERIAL.rsplit('/', 1)
        material = tools.create_asset(name, folder, unreal.Material, unreal.MaterialFactoryNew())
        material.set_editor_property('blend_mode', unreal.BlendMode.BLEND_ADDITIVE)
        material.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_UNLIT)
        material.set_editor_property('two_sided', True)
        editing = unreal.MaterialEditingLibrary

        def node(kind, x, y, **values):
            expression = editing.create_material_expression(material, kind, x, y)
            for key, value in values.items():
                expression.set_editor_property(key, value)
            return expression

        def scalar(name, value, y):
            return node(unreal.MaterialExpressionScalarParameter, -1600, y, parameter_name=name, default_value=value)

        color = node(unreal.MaterialExpressionVectorParameter, -1600, -400, parameter_name='BeamColor',
                     default_value=unreal.LinearColor(1.0, 0.93, 0.8, 1.0))
        intensity = scalar('BeamIntensity', 0.15, -250)
        length_falloff = scalar('LengthFalloff', 1.5, -100)
        edge_fade = scalar('EdgeFade', 1.5, 50)
        soft_intersection = scalar('SoftIntersection', 150.0, 200)
        near_fade = scalar('NearFade', 150.0, 350)

        # Along the cone: the engine cone's local Z runs from +50 at the light to -50 at the far end.
        local = node(unreal.MaterialExpressionLocalPosition, -1300, -100)
        axis = node(unreal.MaterialExpressionComponentMask, -1150, -100, r=False, g=False, b=True, a=False)
        connect(local, axis, ['', 'Input'])
        shifted = node(unreal.MaterialExpressionAdd, -1000, -100, const_b=50.0)
        connect(axis, shifted, ['A'])
        fraction = node(unreal.MaterialExpressionMultiply, -850, -100, const_b=0.01)
        connect(shifted, fraction, ['A'])
        clamped = node(unreal.MaterialExpressionSaturate, -700, -100)
        connect(fraction, clamped, ['', 'Input'])
        along = node(unreal.MaterialExpressionPower, -550, -100)
        connect(clamped, along, ['Base'])
        connect(length_falloff, along, ['Exp', 'Exponent'])

        # Silhouette: faces seen edge-on fade out, so the cone reads as a soft volume.
        normal = node(unreal.MaterialExpressionVertexNormalWS, -1300, 50)
        camera = node(unreal.MaterialExpressionCameraVectorWS, -1300, 150)
        facing = node(unreal.MaterialExpressionDotProduct, -1150, 100)
        connect(normal, facing, ['A'])
        connect(camera, facing, ['B'])
        facing_abs = node(unreal.MaterialExpressionAbs, -1000, 100)
        connect(facing, facing_abs, ['', 'Input'])
        edge = node(unreal.MaterialExpressionPower, -850, 100)
        connect(facing_abs, edge, ['Base'])
        connect(edge_fade, edge, ['Exp', 'Exponent'])

        # Where the beam meets walls and floor, and when the camera is inside the beam.
        depth = node(unreal.MaterialExpressionDepthFade, -850, 250)
        connect(soft_intersection, depth, ['FadeDistance', 'Fade Distance'])
        pixel_depth = node(unreal.MaterialExpressionPixelDepth, -1300, 400)
        near_offset = node(unreal.MaterialExpressionSubtract, -1150, 400, const_b=30.0)
        connect(pixel_depth, near_offset, ['A'])
        near_ratio = node(unreal.MaterialExpressionDivide, -1000, 400)
        connect(near_offset, near_ratio, ['A'])
        connect(near_fade, near_ratio, ['B'])
        near = node(unreal.MaterialExpressionSaturate, -850, 400)
        connect(near_ratio, near, ['', 'Input'])

        result = color
        for index, factor in enumerate([intensity, along, edge, depth, near]):
            product = node(unreal.MaterialExpressionMultiply, -350 + index * 150, -300)
            connect(result, product, ['A'])
            connect(factor, product, ['B'])
            result = product
        editing.connect_material_property(result, '', unreal.MaterialProperty.MP_EMISSIVE_COLOR)
        editing.recompile_material(material)
        save(material)
    report.append({'asset': BEAM_MATERIAL, 'created': created})

    instance_created = not unreal.EditorAssetLibrary.does_asset_exist(BEAM_INSTANCE)
    if instance_created:
        folder, name = BEAM_INSTANCE.rsplit('/', 1)
        instance = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
            name, folder, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
        if instance is None:
            raise RuntimeError('Could not create ' + BEAM_INSTANCE)
        unreal.MaterialEditingLibrary.set_material_instance_parent(instance, load(BEAM_MATERIAL))
        save(instance)
    report.append({'asset': BEAM_INSTANCE, 'created': instance_created})
    return load(BEAM_INSTANCE)


def use_beam(beam_material):
    """Give BP_PDDrone's search beam the engine cone and the beam material while it has no mesh (editor choices are kept)."""
    blueprint = load(BP)
    cdo = unreal.get_default_object(blueprint.generated_class())
    beam = cdo.get_editor_property('search_beam')
    changed = beam.get_editor_property('static_mesh') is None
    if changed:
        beam.set_editor_property('static_mesh', load(BEAM_MESH))
        beam.set_editor_property('override_materials', [beam_material])
        unreal.BlueprintEditorLibrary.compile_blueprint(blueprint)
        save(blueprint)
    beam = unreal.get_default_object(load(BP).generated_class()).get_editor_property('search_beam')
    report.append({'asset': BP, 'search_beam_changed': changed,
                   'mesh': str(beam.get_editor_property('static_mesh')),
                   'materials': [str(m) for m in beam.get_editor_property('override_materials')]})


def use_child_classes(controller_class, attack_class):
    """Point BP_PDDrone at the two Blueprints only while it still uses the C++ classes (editor choices are kept)."""
    blueprint = load(BP)
    cdo = unreal.get_default_object(blueprint.generated_class())
    changed = []
    if cdo.get_editor_property('ai_controller_class') == unreal.PDDroneController.static_class():
        cdo.set_editor_property('ai_controller_class', controller_class)
        changed.append('ai_controller_class')
    if cdo.get_editor_property('attack_ability_class') == unreal.PDDroneAttackAbility.static_class():
        cdo.set_editor_property('attack_ability_class', attack_class)
        changed.append('attack_ability_class')
    # The drone's hand is its gun arm. The default HandItem socket does not exist on the pack mesh, so held items
    # warned at BeginPlay although the gun attaches through its own arm_03 override.
    held_item = cdo.get_editor_property('held_item_component')
    if str(held_item.get_editor_property('hand_socket_name')) == 'HandItem':
        held_item.set_editor_property('hand_socket_name', 'arm_03')
        changed.append('hand_socket_name')
    if changed:
        unreal.BlueprintEditorLibrary.compile_blueprint(blueprint)
        save(blueprint)
    report.append({'asset': BP, 'changed': changed,
                   'controller': str(cdo.get_editor_property('ai_controller_class')),
                   'attack': str(cdo.get_editor_property('attack_ability_class'))})


create_cues()
drone_gun = create_gun()
drone_preset = create_preset(drone_gun)
create_anim_blueprint()
create_blueprint(drone_preset)
use_child_classes(create_child_blueprint(CONTROLLER_BP, unreal.PDDroneController),
                  create_child_blueprint(ATTACK_BP, unreal.PDDroneAttackAbility))
use_beam(create_beam_material())
print('DRONE_ASSETS=' + json.dumps(report, ensure_ascii=False))
