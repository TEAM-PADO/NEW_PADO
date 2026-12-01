"""Create the stationary sentry turret's assets. Its look is a placeholder: the drone mesh and ABP_PDDrone.

- DA_Item_SentryGun: sentry-only gun duplicated from DA_Item_DroneGun (same pack gun on arm_03, drone gun cues),
  tag Item.Id.Weapon.Sentry.Gun (Config/Tags/SentryTags.ini). Function values are still the rifle's placeholders.
- DA_Sentry_Equipment: AI equipment preset with the sentry gun (from DA_Drone_Equipment).
- BP_PDSentryController / GA_SentryAttack: empty Blueprint children of PDSentryController / PDAIVolleyAttackAbility, so scan,
  alert, detection and volley values are edited in their Class Defaults. GA_SentryAttack starts with a tight facing limit
  because the sentry's bullets follow the turret.
- BP_PDSentry: PDSentry with the drone mesh (BP_PDDrone's mesh transform), ABP_PDDrone, the laser eye socket, the drone's
  death sound/effect, the search beam (engine cone + MI_DroneSearchBeam), the preset and the two Blueprints.

It also moves BP_PDDrone onto the shared gun AI body: the death sound attenuation now lives on the shared body, so it is set
to the drone's engine attenuation while empty. The report lists the drone values that must have survived the split.
A created asset is set up once; later runs only report, so values tuned in the editor are kept.
Run through Unreal's PythonScript commandlet after building PADOEditor. ST_Sentry is authored separately (NarshaMCP).
"""
import json

import unreal

DRONE_BP = '/Game/PADO/AI/BluePrints/Drone/BP_PDDrone'
DRONE_GUN = '/Game/PADO/Item/Definition/AI/Drone/DA_Item_DroneGun'
DRONE_PRESET = '/Game/PADO/AI/BluePrints/DA/DA_Drone_Equipment'
DRONE_ATTACK = '/Game/PADO/AI/BluePrints/Drone/GA_DroneAttack'
ABP = '/Game/PADO/AI/BluePrints/Drone/ABP_PDDrone'
BEAM_MESH = '/Engine/BasicShapes/Cone'
BEAM_INSTANCE = '/Game/PADO/AI/BluePrints/Drone/MI_DroneSearchBeam'

GUN = '/Game/PADO/Item/Definition/AI/Sentry/DA_Item_SentryGun'
PRESET = '/Game/PADO/AI/BluePrints/DA/DA_Sentry_Equipment'
BP = '/Game/PADO/AI/BluePrints/Sentry/BP_PDSentry'
CONTROLLER_BP = '/Game/PADO/AI/BluePrints/Sentry/BP_PDSentryController'
ATTACK_BP = '/Game/PADO/AI/BluePrints/Sentry/GA_SentryAttack'
SENTRY_FACING_ERROR = 5.0

report = []


def tag(name):
    result = unreal.GameplayTag()
    result.import_text('(TagName="' + name + '")')
    return result


def tag_name(value):
    return str(value.get_editor_property('tag_name'))


def load(path):
    asset = unreal.load_asset(path)
    if asset is None:
        raise RuntimeError('Missing asset ' + path)
    return asset


def save(asset):
    if not unreal.EditorAssetLibrary.save_loaded_asset(asset, only_if_is_dirty=False):
        raise RuntimeError('Could not save ' + asset.get_path_name())


def duplicate(source, target):
    if unreal.EditorAssetLibrary.does_asset_exist(target):
        return unreal.load_asset(target), False
    asset = unreal.EditorAssetLibrary.duplicate_asset(source, target)
    if asset is None:
        raise RuntimeError('Could not duplicate ' + source + ' to ' + target)
    return asset, True


def cdo_of(path):
    return unreal.get_default_object(load(path).generated_class())


def create_gun():
    asset, created = duplicate(DRONE_GUN, GUN)
    if created:
        asset.set_editor_property('item_id', tag('Item.Id.Weapon.Sentry.Gun'))
        asset.set_editor_property('display_name', unreal.Text('센트리 총기'))
        if unreal.PDItemAuthoringLibrary.validate_item_definition(asset) is None:
            raise RuntimeError(GUN + ': item definition validation failed')
        save(asset)
    report.append({'asset': GUN, 'created': created, 'item_id': tag_name(asset.get_editor_property('item_id'))})
    return asset


def create_preset(gun):
    asset, created = duplicate(DRONE_PRESET, PRESET)
    if created:
        asset.set_editor_property('primary_weapon', gun)
        save(asset)
    report.append({'asset': PRESET, 'created': created,
                   'primary_weapon': asset.get_editor_property('primary_weapon').get_path_name()})
    return asset


def create_blueprint_asset(path, parent_class):
    folder, name = path.rsplit('/', 1)
    factory = unreal.BlueprintFactory()
    factory.set_editor_property('parent_class', parent_class)
    blueprint = unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, folder, unreal.Blueprint, factory)
    if blueprint is None:
        raise RuntimeError('Could not create ' + path)
    unreal.BlueprintEditorLibrary.compile_blueprint(blueprint)
    return blueprint


def create_child_blueprint(path, parent_class, defaults=None):
    """Blueprint child whose Class Defaults expose the parent's tuning values. Defaults are set only on creation."""
    created = not unreal.EditorAssetLibrary.does_asset_exist(path)
    if created:
        blueprint = create_blueprint_asset(path, parent_class)
        if defaults:
            cdo = unreal.get_default_object(blueprint.generated_class())
            for key, value in defaults.items():
                cdo.set_editor_property(key, value)
            unreal.BlueprintEditorLibrary.compile_blueprint(blueprint)
        save(blueprint)
    entry = {'asset': path, 'created': created}
    if defaults:
        cdo = cdo_of(path)
        entry.update({key: cdo.get_editor_property(key) for key in defaults})
    report.append(entry)
    return load(path).generated_class()


def create_sentry(preset, controller_class, attack_class):
    created = not unreal.EditorAssetLibrary.does_asset_exist(BP)
    if created:
        blueprint = create_blueprint_asset(BP, unreal.PDSentry)
        cdo = unreal.get_default_object(blueprint.generated_class())
        drone = cdo_of(DRONE_BP)
        drone_body = drone.get_editor_property('mesh')
        body = cdo.get_editor_property('mesh')
        body.set_editor_property('skeletal_mesh_asset', drone_body.get_editor_property('skeletal_mesh_asset'))
        for key in ('relative_location', 'relative_rotation', 'relative_scale3d'):
            body.set_editor_property(key, drone_body.get_editor_property(key))
        body.set_editor_property('animation_mode', unreal.AnimationMode.ANIMATION_BLUEPRINT)
        body.set_editor_property('anim_class', load(ABP).generated_class())
        cdo.set_editor_property('eye_socket_name', 'laser')
        cdo.set_editor_property('death_sound', drone.get_editor_property('death_sound'))
        cdo.set_editor_property('death_sound_attenuation', drone.get_editor_property('engine_attenuation'))
        cdo.set_editor_property('death_effect', drone.get_editor_property('death_effect'))
        cdo.get_editor_property('ai_equipment').set_editor_property('equipment_preset', preset)
        # The placeholder's hand is the drone gun arm (the default HandItem socket does not exist on the pack mesh).
        cdo.get_editor_property('held_item_component').set_editor_property('hand_socket_name', 'arm_03')
        beam = cdo.get_editor_property('search_beam')
        beam.set_editor_property('static_mesh', load(BEAM_MESH))
        beam.set_editor_property('override_materials', [load(BEAM_INSTANCE)])
        cdo.set_editor_property('ai_controller_class', controller_class)
        cdo.set_editor_property('attack_ability_class', attack_class)
        unreal.BlueprintEditorLibrary.compile_blueprint(blueprint)
        save(blueprint)
    cdo = cdo_of(BP)
    body = cdo.get_editor_property('mesh')
    beam = cdo.get_editor_property('search_beam')
    report.append({
        'asset': BP, 'created': created,
        'mesh': str(body.get_editor_property('skeletal_mesh_asset')),
        'mesh_scale': str(body.get_editor_property('relative_scale3d')),
        'anim_class': str(body.get_editor_property('anim_class')),
        'eye_socket': str(cdo.get_editor_property('eye_socket_name')),
        'preset': str(cdo.get_editor_property('ai_equipment').get_editor_property('equipment_preset')),
        'controller': str(cdo.get_editor_property('ai_controller_class')),
        'attack': str(cdo.get_editor_property('attack_ability_class')),
        'beam': [str(beam.get_editor_property('static_mesh')), [str(m) for m in beam.get_editor_property('override_materials')]],
    })


def migrate_drone():
    """BP_PDDrone after the shared gun AI split: fill the moved death sound attenuation, report what must have survived."""
    blueprint = load(DRONE_BP)
    cdo = unreal.get_default_object(blueprint.generated_class())
    changed = []
    if cdo.get_editor_property('death_sound_attenuation') is None:
        cdo.set_editor_property('death_sound_attenuation', cdo.get_editor_property('engine_attenuation'))
        changed.append('death_sound_attenuation')
    if changed:
        unreal.BlueprintEditorLibrary.compile_blueprint(blueprint)
        save(blueprint)
    cdo = cdo_of(DRONE_BP)
    light = cdo.get_editor_property('search_light')
    beam = cdo.get_editor_property('search_beam')
    attack = cdo_of(DRONE_ATTACK)
    report.append({
        'asset': DRONE_BP, 'changed': changed,
        'light_class': light.get_class().get_name(),
        'beam': [str(beam.get_editor_property('static_mesh')), [str(m) for m in beam.get_editor_property('override_materials')]],
        'mesh_scale': str(cdo.get_editor_property('mesh').get_editor_property('relative_scale3d')),
        'death': [str(cdo.get_editor_property('death_sound')), str(cdo.get_editor_property('death_effect')),
                  str(cdo.get_editor_property('death_sound_attenuation'))],
        'controller': str(cdo.get_editor_property('ai_controller_class')),
        'attack': str(cdo.get_editor_property('attack_ability_class')),
        'attack_values': {key: attack.get_editor_property(key) for key in (
            'min_shots_per_volley', 'max_shots_per_volley', 'min_volley_rest_seconds', 'max_volley_rest_seconds')},
    })


migrate_drone()
sentry_gun = create_gun()
sentry_preset = create_preset(sentry_gun)
create_sentry(sentry_preset,
              create_child_blueprint(CONTROLLER_BP, unreal.PDSentryController),
              create_child_blueprint(ATTACK_BP, unreal.PDAIVolleyAttackAbility,
                                     {'max_facing_error_degrees': SENTRY_FACING_ERROR}))
unreal.log_warning('SENTRY_ASSETS=' + json.dumps(report, ensure_ascii=False, default=str))
