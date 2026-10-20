"""Create the shotgun items and apply Plan/데이터/Weapons.csv to the weapon definitions.

Shotgun: weapon definition, basic/advanced ammo and its own fire/tracer cues. Missing assets are
duplicated from the assault rifle ones; existing assets keep their authored values except the fields
listed here, so the script can be re-run when the plan data changes. Values come from Weapons.csv,
Ammo.csv and Items.csv. The shotgun spread follows the Weapons.csv note and is a test value.
The shotgun holds on Socket_Shotgun (SKM_UEFN_Mannequin hand_r) and fires from the Muzzle socket of
SKM_Shotgun_87. Both are placed in the editor; the report says whether they exist yet.
Run through Unreal's PythonScript commandlet after building PADOEditor.
"""
import csv
import json
import os

import unreal

DATA = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()), 'Plan', '데이터')
DEFINITIONS = '/Game/PADO/Item/Definition/'
AMMO = DEFINITIONS + 'Ammo/'
FX = '/Game/PADO/Item/FX/'
MANNEQUIN = '/Game/PADO/GASP/Characters/UEFN_Mannequin/Meshes/SKM_UEFN_Mannequin'
SHOTGUN_MESH = '/Game/Shotgun_87/Meshes/SKM_Shotgun_87'

# Weapons.csv Name -> definition asset.
WEAPONS = {
    'Weapon_Pistol': 'DA_Item_Pistol',
    'Weapon_Shotgun': 'DA_Item_Shotgun',
    'Weapon_Rifle': 'DA_Item_AssaultRifle',
    'Weapon_Sniper': 'DA_Item_SniperRifle',
}
# Ammo.csv Name -> (new definition, rifle definition it starts from).
SHOTGUN_AMMO = {
    'Ammo_Shotgun_Basic': ('DA_Item_Ammo_Shotgun_Basic', 'DA_Item_Ammo_Rifle_Basic'),
    'Ammo_Shotgun_Advanced': ('DA_Item_Ammo_Shotgun_Advanced', 'DA_Item_Ammo_Rifle_Advanced'),
}
# New cue -> (rifle cue it starts from, cue tag).
SHOTGUN_CUES = {
    'Shotgun/GCN_ShotgunFire': ('AssaultRifle/GCN_AssaultRifleFire', 'GameplayCue.Weapon.Shotgun.Fire'),
    'Shotgun/GCN_ShotgunTracer': ('AssaultRifle/GCN_AssaultRifleTracer', 'GameplayCue.Weapon.Shotgun.Tracer'),
}
# Weapons.csv Weapon_Shotgun note: 퍼짐 견착 반각 5도·조준 3.5도 (test values).
SHOTGUN_SPREAD = {'shouldered_spread_half_angle': 5.0, 'aiming_spread_half_angle': 3.5}
FIRE_MODES = {'Semi': unreal.PDFireMode.SEMI_AUTOMATIC, 'Auto': unreal.PDFireMode.AUTOMATIC}

report = []


def rows(file_name):
    with open(os.path.join(DATA, file_name), encoding='utf-8-sig', newline='') as stream:
        return {row['Name']: row for row in csv.DictReader(stream)}


def tag(name):
    result = unreal.GameplayTag()
    result.import_text('(TagName="' + name + '")')
    if str(result.get_editor_property('tag_name')) != name:
        raise RuntimeError('Gameplay tag is not registered: ' + name)
    return result


def tag_name(value):
    return str(value.get_editor_property('tag_name'))


def duplicate(source, target):
    """Returns the target asset and whether it was created now."""
    if unreal.EditorAssetLibrary.does_asset_exist(target):
        return unreal.load_asset(target), False
    asset = unreal.EditorAssetLibrary.duplicate_asset(source, target)
    if asset is None:
        raise RuntimeError('Could not duplicate ' + source + ' to ' + target)
    return asset, True


def save(asset):
    if not unreal.EditorAssetLibrary.save_loaded_asset(asset, only_if_is_dirty=False):
        raise RuntimeError('Could not save ' + asset.get_path_name())


def validate(asset):
    # A bool return with out parameters comes back as the out string on success and None on failure.
    if unreal.PDItemAuthoringLibrary.validate_item_definition(asset) is None:
        raise RuntimeError(asset.get_path_name() + ': item definition validation failed')


def trait_of(asset, trait_class):
    matches = [t for t in asset.get_editor_property('traits') if isinstance(t, trait_class)]
    if len(matches) != 1:
        raise RuntimeError(asset.get_path_name() + ': expected exactly one ' + trait_class.__name__)
    return matches[0]


def find_hook(hooks, name):
    for hook in hooks:
        if tag_name(hook.get_editor_property('hook_tag')) == name:
            return hook
    return None


def damage_fragment(action):
    hook = find_hook(action.get_editor_property('action_hooks'), 'ActionHook.OnExecute')
    fragments = [f for f in (hook.get_editor_property('fragments') if hook else [])
                 if isinstance(f, unreal.PDApplyGameplayEffectFragment)
                 and f.get_editor_property('effect_recipe').get_editor_property('effect_class') == unreal.PDGE_Damage.static_class()]
    if len(fragments) != 1:
        raise RuntimeError(action.get_path_name() + ': expected exactly one damage fragment in OnExecute')
    return fragments[0]


def get_damage(action):
    recipe = damage_fragment(action).get_editor_property('effect_recipe')
    for value in recipe.get_editor_property('set_by_callers'):
        if tag_name(value.get_editor_property('data_tag')) == 'Data.Damage':
            return value.get_editor_property('magnitude')
    raise RuntimeError(action.get_path_name() + ': damage fragment has no Data.Damage value')


def set_damage(action, damage):
    # Python cannot edit fields of structs inside arrays. Rebuilding them keeps the other values.
    fragment = damage_fragment(action)
    recipe = fragment.get_editor_property('effect_recipe')
    values = []
    for value in recipe.get_editor_property('set_by_callers'):
        data_tag = value.get_editor_property('data_tag')
        magnitude = damage if tag_name(data_tag) == 'Data.Damage' else value.get_editor_property('magnitude')
        values.append(unreal.PDSetByCallerValueStruct(data_tag=data_tag, magnitude=magnitude))
    recipe.set_editor_property('set_by_callers', values)
    fragment.set_editor_property('effect_recipe', recipe)


def weapon_values(asset):
    action = asset.get_editor_property('use_action')
    magazine = trait_of(asset, unreal.PDItemMagazineTrait)
    return {
        'damage': round(get_damage(action), 4),
        'pellets': action.get_editor_property('pellets_per_shot'),
        'fire_mode': str(action.get_editor_property('fire_mode')),
        'shot_interval': round(action.get_editor_property('shot_interval'), 4),
        'capacity': magazine.get_editor_property('capacity'),
        'caliber': tag_name(magazine.get_editor_property('caliber')),
        'head_multiplier': round(action.get_editor_property('headshot_damage_multiplier'), 4),
        'reload_speed': round(magazine.get_editor_property('reload_speed'), 4),
        'reload_time': round(unreal.PDItemAuthoringLibrary.get_reload_complete_time(asset)
                             / magazine.get_editor_property('reload_speed'), 4),
    }


def ensure_cues():
    for target, (source, cue_tag) in SHOTGUN_CUES.items():
        blueprint, created = duplicate(FX + source, FX + target)
        cdo = unreal.get_default_object(blueprint.generated_class())
        before = tag_name(cdo.get_editor_property('gameplay_cue_tag'))
        if before != cue_tag:
            cdo.set_editor_property('gameplay_cue_tag', tag(cue_tag))
            unreal.BlueprintEditorLibrary.compile_blueprint(blueprint)
            save(blueprint)
        report.append({'asset': target, 'created': created, 'cue_tag': {'before': before, 'after': cue_tag}})


def ensure_shotgun_ammo(ammo_rows, item_rows):
    for name, (asset_name, source) in SHOTGUN_AMMO.items():
        ammo_row, item_row = ammo_rows[name], item_rows[name]
        asset, created = duplicate(AMMO + source, AMMO + asset_name)
        trait = trait_of(asset, unreal.PDItemAmmoTrait)

        def values():
            return {'item_id': tag_name(asset.get_editor_property('item_id')),
                    'display_name': str(asset.get_editor_property('display_name')),
                    'stack': asset.get_editor_property('max_stack_size'),
                    'weight': round(asset.get_editor_property('weight'), 4),
                    'caliber': tag_name(trait.get_editor_property('caliber')),
                    'damage_multiplier': round(trait.get_editor_property('damage_multiplier'), 4),
                    'penetration': trait.get_editor_property('penetration')}

        before = values()
        asset.modify()
        asset.set_editor_property('item_id', tag(ammo_row['ItemId']))
        asset.set_editor_property('display_name', item_row['DisplayName'])
        asset.set_editor_property('max_stack_size', int(item_row['MaxStackSize']))
        asset.set_editor_property('weight', float(item_row['Weight']))
        trait.set_editor_property('caliber', tag(ammo_row['Caliber']))
        trait.set_editor_property('damage_multiplier', float(ammo_row['DamageMultiplier']))
        trait.set_editor_property('penetration', int(ammo_row['Penetration']))
        validate(asset)
        after = values()
        if created or after != before:
            save(asset)
        report.append({'asset': asset_name, 'created': created, 'before': before, 'after': after})


def report_editor_sockets():
    """Sockets are placed in the editor. Report the ones the shotgun needs and does not have yet."""
    hand = unreal.load_asset(MANNEQUIN)
    shotgun = unreal.load_asset(SHOTGUN_MESH)
    report.append({'editor_sockets': {
        'SKM_UEFN_Mannequin hand_r Socket_Shotgun': bool(hand.find_socket('Socket_Shotgun')),
        'SKM_Shotgun_87 Muzzle': bool(shotgun.find_socket('Muzzle')),
    }})


def ensure_shotgun(weapon_row, item_row):
    asset, created = duplicate(DEFINITIONS + 'DA_Item_AssaultRifle', DEFINITIONS + 'DA_Item_Shotgun')
    asset.modify()
    asset.set_editor_property('item_id', tag(weapon_row['ItemId']))
    asset.set_editor_property('display_name', item_row['DisplayName'])
    asset.set_editor_property('weight', float(item_row['Weight']))
    # The rifle's placeholder icon would show the shotgun as something it is not.
    asset.set_editor_property('icon', None)

    presentation = asset.get_editor_property('presentation')
    presentation.set_editor_property('skeletal_mesh', unreal.load_asset(SHOTGUN_MESH))
    presentation.set_editor_property('holder_socket_name_override', 'Socket_Shotgun')
    asset.set_editor_property('presentation', presentation)

    action = asset.get_editor_property('use_action')
    targeting = action.get_editor_property('action_targeting')
    for field, value in SHOTGUN_SPREAD.items():
        targeting.set_editor_property(field, value)

    # Shot start: ammo, fire cue, noise once per shot. Each pellet trace: tracer and impact.
    # Python cannot edit fields of structs inside arrays, so the hook list is rebuilt.
    layout = [(tag_name(h.get_editor_property('hook_tag')), list(h.get_editor_property('fragments')))
              for h in action.get_editor_property('action_hooks')]
    start_index = next(i for i, (name, _) in enumerate(layout) if name == 'ActionHook.OnExecuteStart')
    tracers = [f for f in layout[start_index][1]
               if isinstance(f, unreal.PDExecuteGameplayCueFragment) and f.get_editor_property('play_at_shot_end')]
    if tracers:
        layout[start_index] = ('ActionHook.OnExecuteStart', [f for f in layout[start_index][1] if f not in tracers])
        trace_index = next((i for i, (name, _) in enumerate(layout) if name == 'ActionHook.OnTrace'), None)
        if trace_index is None:
            layout.insert(start_index + 1, ('ActionHook.OnTrace', tracers))
        else:
            layout[trace_index] = ('ActionHook.OnTrace', layout[trace_index][1] + tracers)
    for _, fragments in layout:
        for fragment in fragments:
            if isinstance(fragment, unreal.PDExecuteGameplayCueFragment):
                fire = not fragment.get_editor_property('play_at_shot_end')
                fragment.set_editor_property('cue_tag', tag(
                    'GameplayCue.Weapon.Shotgun.Fire' if fire else 'GameplayCue.Weapon.Shotgun.Tracer'))
    action.set_editor_property('action_hooks', [
        unreal.PDActionHookStruct(hook_tag=tag(name), fragments=fragments) for name, fragments in layout])

    magazine = trait_of(asset, unreal.PDItemMagazineTrait)
    magazine.set_editor_property('caliber', tag(weapon_row['Caliber']))
    magazine.set_editor_property('starting_ammo_item_id', tag('Item.Id.Ammo.Shotgun.Basic'))
    report.append({'asset': 'DA_Item_Shotgun', 'created': created, 'mesh': SHOTGUN_MESH,
                   'holder_socket': 'Socket_Shotgun', 'spread': SHOTGUN_SPREAD,
                   'reload_montage': str(magazine.get_editor_property('reload_montage').get_path_name())})
    return asset


def apply_weapon_row(asset, row):
    action = asset.get_editor_property('use_action')
    magazine = trait_of(asset, unreal.PDItemMagazineTrait)
    if tag_name(asset.get_editor_property('item_id')) != row['ItemId']:
        raise RuntimeError(asset.get_path_name() + ': ItemId does not match Weapons.csv ' + row['ItemId'])
    if tag_name(magazine.get_editor_property('caliber')) != row['Caliber']:
        raise RuntimeError(asset.get_path_name() + ': caliber does not match Weapons.csv ' + row['Caliber'])
    asset.modify()
    set_damage(action, float(row['BaseDamage']))
    action.set_editor_property('pellets_per_shot', int(row['Pellets']))
    action.set_editor_property('fire_mode', FIRE_MODES[row['FireMode']])
    action.set_editor_property('shot_interval', float(row['MinFireInterval']))
    action.set_editor_property('headshot_damage_multiplier', float(row['HeadMultiplier']))
    magazine.set_editor_property('capacity', int(row['MagazineSize']))
    # Reload time is the montage's Reload Complete time; only the play rate is authored.
    complete_time = unreal.PDItemAuthoringLibrary.get_reload_complete_time(asset)
    if complete_time <= 0.0:
        raise RuntimeError(asset.get_path_name() + ': no reload montage to time the reload with')
    magazine.set_editor_property('reload_speed', complete_time / float(row['ReloadTime']))


def apply_weapons(weapon_rows, item_rows):
    ensure_cues()
    ensure_shotgun_ammo(rows('Ammo.csv'), item_rows)
    shotgun = ensure_shotgun(weapon_rows['Weapon_Shotgun'], item_rows['Weapon_Shotgun'])
    for name, asset_name in WEAPONS.items():
        asset = shotgun if asset_name == 'DA_Item_Shotgun' else unreal.load_asset(DEFINITIONS + asset_name)
        before = weapon_values(asset)
        apply_weapon_row(asset, weapon_rows[name])
        validate(asset)
        after = weapon_values(asset)
        # Re-saving an unchanged binary asset only adds a diff nobody made.
        if asset_name == 'DA_Item_Shotgun' or after != before:
            save(asset)
        report.append({'asset': asset_name, 'row': name, 'before': before, 'after': after, 'saved': after != before})
    report_editor_sockets()


apply_weapons(rows('Weapons.csv'), rows('Items.csv'))
print('WEAPON_DATA=' + json.dumps(report, ensure_ascii=False))
