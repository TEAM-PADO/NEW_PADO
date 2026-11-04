"""Create the gun impact cues and put them on every gun.

A hit that gets through plays GCN_ImpactDefault, a hit the armor reduces plays GCN_ImpactBlocked.
To change an effect, change the Niagara system inside that GCN; nothing else needs to change.
Re-running keeps a Niagara system already set in the editor and an impact hook already on a gun.
Run through Unreal's PythonScript commandlet after building PADOEditor.
"""
import json

import unreal

FX = '/Game/PADO/Item/FX/Impact'
DEFAULT_CUE = 'GameplayCue.Weapon.Impact.Default'
BLOCKED_CUE = 'GameplayCue.Weapon.Impact.Blocked'
# GCN name -> (cue tag, Niagara system it starts with).
CUES = {
    'GCN_ImpactDefault': (DEFAULT_CUE, '/Game/Realistic_Starter_VFX_Pack_Vol2/Particles/Blood/NS_Blood_Splat_Cone_Converted'),
    'GCN_ImpactBlocked': (BLOCKED_CUE, '/Game/KIC/Trap/LaserTrap/NS_LaserSpark1'),
}
GUNS = ['DA_Item_AssaultRifle', 'DA_Item_Pistol', 'DA_Item_Shotgun', 'DA_Item_SniperRifle']
DEFINITIONS = '/Game/PADO/Item/Definition/'
FIRST_HIT = 'ActionHook.OnFirstHit'

report = []


def tag(name):
    result = unreal.GameplayTag()
    result.import_text('(TagName="' + name + '")')
    if str(result.get_editor_property('tag_name')) != name:
        raise RuntimeError('Gameplay tag is not registered: ' + name)
    return result


def tag_name(value):
    return str(value.get_editor_property('tag_name'))


def save(asset):
    if not unreal.EditorAssetLibrary.save_loaded_asset(asset, only_if_is_dirty=False):
        raise RuntimeError('Could not save ' + asset.get_path_name())


def particle_paths(cdo):
    particles = cdo.get_editor_property('burst_effects').get_editor_property('burst_particles')
    systems = [p.get_editor_property('niagara_system') for p in particles]
    return [s.get_path_name() if s else None for s in systems]


def ensure_cue(name, cue_tag, system_path):
    path = FX + '/' + name
    created = not unreal.EditorAssetLibrary.does_asset_exist(path)
    if created:
        factory = unreal.BlueprintFactory()
        factory.set_editor_property('parent_class', unreal.GameplayCueNotify_Burst)
        blueprint = unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, FX, unreal.Blueprint, factory)
        if blueprint is None:
            raise RuntimeError('Could not create ' + path)
    else:
        blueprint = unreal.load_asset(path)
    cdo = unreal.get_default_object(blueprint.generated_class())
    before = {'tag': tag_name(cdo.get_editor_property('gameplay_cue_tag')), 'systems': particle_paths(cdo)}
    if before['tag'] != cue_tag or not before['systems']:
        cdo.set_editor_property('gameplay_cue_tag', tag(cue_tag))
        if not before['systems']:
            system = unreal.load_asset(system_path)
            if system is None:
                raise RuntimeError('Could not load ' + system_path)
            # These fields are defaults-only, so they can only be given when the struct is built.
            particle = unreal.GameplayCueNotify_ParticleInfo(niagara_system=system)
            cdo.set_editor_property('burst_effects', unreal.GameplayCueNotify_BurstEffects(burst_particles=[particle]))
        unreal.BlueprintEditorLibrary.compile_blueprint(blueprint)
        save(blueprint)
    cdo = unreal.get_default_object(blueprint.generated_class())
    report.append({'asset': name, 'created': created, 'before': before,
                   'after': {'tag': tag_name(cdo.get_editor_property('gameplay_cue_tag')), 'systems': particle_paths(cdo)}})


def ensure_gun_hook(name):
    asset = unreal.load_asset(DEFINITIONS + name)
    action = asset.get_editor_property('use_action')
    # Python cannot edit fields of structs inside arrays, so the hook list is rebuilt.
    layout = [(tag_name(h.get_editor_property('hook_tag')), list(h.get_editor_property('fragments')))
              for h in action.get_editor_property('action_hooks')]
    hooks_before = [hook for hook, _ in layout]
    if FIRST_HIT in hooks_before:
        report.append({'asset': name, 'changed': False, 'hooks': hooks_before})
        return
    cue = unreal.new_object(unreal.PDExecuteGameplayCueFragment, outer=action)
    cue.set_editor_property('application_scope', unreal.PDActionScope.TARGET)
    cue.set_editor_property('cue_tag', tag(DEFAULT_CUE))
    cue.set_editor_property('blocked_cue_tag', tag(BLOCKED_CUE))
    layout.append((FIRST_HIT, [cue]))
    action.set_editor_property('action_hooks', [
        unreal.PDActionHookStruct(hook_tag=tag(hook), fragments=fragments) for hook, fragments in layout])
    # A bool return with out parameters comes back as the out string on success and None on failure.
    if unreal.PDItemAuthoringLibrary.validate_item_definition(asset) is None:
        raise RuntimeError(name + ': item definition validation failed')
    save(asset)
    report.append({'asset': name, 'changed': True, 'hooks_before': hooks_before,
                   'hooks_after': [tag_name(h.get_editor_property('hook_tag'))
                                   for h in action.get_editor_property('action_hooks')]})


for cue_name, (cue_tag_name, niagara_path) in CUES.items():
    ensure_cue(cue_name, cue_tag_name, niagara_path)
for gun in GUNS:
    ensure_gun_hook(gun)
print('IMPACT_CUES=' + json.dumps(report, ensure_ascii=False))
