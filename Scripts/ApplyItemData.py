"""Apply Plan/데이터/Weapons.csv, Ammo.csv, Gear.csv and Items.csv to the item definitions.

- Weapons.csv / Ammo.csv: weapon and ammo function values. Creates the weapon/ammo definitions those
  tables need and do not exist yet (shotgun, shotgun ammo, sniper advanced ammo, the shotgun's own
  fire/tracer cues) by duplicating the closest existing asset.
- Gear.csv: armor grade of vests and helmets, and the slots/weight a backpack or vest adds. Creates the
  tier 2/3 definitions from the tier 1 one of the same kind (same worn meshes; each tier wears its own
  mesh copies, see ConfigureEquipmentVisuals.py). Both use the same Worn Container trait. Gear.csv gives a
  backpack's totals that replace the base inventory (InventorySlots, CarryWeight), so its trait stores
  total − base; a vest's InventorySlots/CarryWeight are already what it adds and go in as they are.
- Consumables.csv: the grenade's explosion (fuse, center/edge damage, full-damage and maximum radius).
  Creates DA_Item_Grenade (a quickslot consumable laid out like DA_Item_Heal) and its explosion cue
  the first time. UseTime is not used: the throw happens at the throw montage's execute event.
- Items.csv: DisplayName, MaxStackSize and Weight of every definition under /Game/PADO/Item/Definition,
  matched by ItemId. Items.csv rows without a definition and definitions without a row are reported,
  not created. Prices, unlocks and recipes are not item definition fields and are not touched.

A created asset is set up once; later runs only re-apply the table values, so values fitted in the
editor (presentation, sockets) are kept. Assets whose values did not change are not re-saved, so the
whole script can be re-run whenever the plan data changes.
The shotgun spread follows the Weapons.csv note and is a test value.
The shotgun holds on Socket_Shotgun (SKM_UEFN_Mannequin hand_r) and fires from the Muzzle socket of
SKM_Shotgun_87. Both are placed in the editor; the report says whether they exist.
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
WEAPON_HELD_POSES = {
    'Weapon_Pistol': unreal.PDHeldPose.PISTOL,
    'Weapon_Shotgun': unreal.PDHeldPose.SHOTGUN,
    'Weapon_Rifle': unreal.PDHeldPose.ASSAULT_RIFLE,
    'Weapon_Sniper': unreal.PDHeldPose.SNIPER_RIFLE,
}
# Ammo definitions are named DA_Item_<Ammo.csv Name>. Missing ones start from the listed row's asset.
NEW_AMMO_SOURCES = {
    'Ammo_Pistol_ArmorPiercing': 'Ammo_Pistol_Advanced',
    'Ammo_Rifle_ArmorPiercing': 'Ammo_Rifle_Advanced',
    'Ammo_Shotgun_Basic': 'Ammo_Rifle_Basic',
    'Ammo_Shotgun_Advanced': 'Ammo_Rifle_Advanced',
    'Ammo_Shotgun_ArmorPiercing': 'Ammo_Shotgun_Advanced',
    'Ammo_Sniper_Advanced': 'Ammo_Sniper_Basic',
    'Ammo_Sniper_ArmorPiercing': 'Ammo_Sniper_Advanced',
}
# Automatic reload uses common rounds before the scarcer specialty rounds.
SELECTION_ORDER = {'Basic': 0, 'Advanced': 1, 'ArmorPiercing': 2}
# New cue -> (rifle cue it starts from, cue tag).
SHOTGUN_CUES = {
    'Shotgun/GCN_ShotgunFire': ('AssaultRifle/GCN_AssaultRifleFire', 'GameplayCue.Weapon.Shotgun.Fire'),
    'Shotgun/GCN_ShotgunTracer': ('AssaultRifle/GCN_AssaultRifleTracer', 'GameplayCue.Weapon.Shotgun.Tracer'),
}
# Weapons.csv Weapon_Shotgun note: 퍼짐 견착 반각 5도·조준 3.5도 (test values).
SHOTGUN_SPREAD = {'shouldered_spread_half_angle': 5.0, 'aiming_spread_half_angle': 3.5}
FIRE_MODES = {'Semi': unreal.PDFireMode.SEMI_AUTOMATIC, 'Auto': unreal.PDFireMode.AUTOMATIC}
CONSUMABLES = DEFINITIONS + 'Consumable/'
GRENADE = CONSUMABLES + 'DA_Item_Grenade'
GRENADE_MESH = '/Game/MF_Military_MegaBundle/Mesh/Weapon/Hand_Granate/SM_Hand_Granate'
# Explosion cue: created empty; its VFX/SFX are set in the editor when the assets exist.
GRENADE_CUE = ('Grenade', 'GCN_GrenadeExplosion', 'GameplayCue.Weapon.Grenade.Explosion')
# AI hears the explosion like a gunshot (test values) under its own tag so it can score it separately.
EXPLOSION_NOISE = {'loudness': 1.0, 'max_range': 1000.0, 'noise_tag': 'Explosion'}
# Test values: rolls as it moves instead of facing its flight; low bounce and high friction so it lands
# near the aimed spot. Set once at creation; tuning done later in the editor is kept.
GRENADE_LAUNCH = {'spin_mesh': True, 'bounciness': 0.3, 'friction': 0.6}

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
        'held_pose': str(asset.get_editor_property('presentation').get_editor_property('held_pose')),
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


def ammo_values(asset):
    trait = trait_of(asset, unreal.PDItemAmmoTrait)
    return {
        'item_id': tag_name(asset.get_editor_property('item_id')),
        'caliber': tag_name(trait.get_editor_property('caliber')),
        'damage_multiplier': round(trait.get_editor_property('damage_multiplier'), 4),
        'penetration': trait.get_editor_property('penetration'),
        'selection_order': trait.get_editor_property('selection_order'),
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


def apply_ammo(ammo_rows):
    for name, row in ammo_rows.items():
        path = AMMO + 'DA_Item_' + name
        if name in NEW_AMMO_SOURCES:
            asset, created = duplicate(AMMO + 'DA_Item_' + NEW_AMMO_SOURCES[name], path)
        elif unreal.EditorAssetLibrary.does_asset_exist(path):
            asset, created = unreal.load_asset(path), False
        else:
            raise RuntimeError(path + ' does not exist for Ammo.csv row ' + name)
        trait = trait_of(asset, unreal.PDItemAmmoTrait)
        before = ammo_values(asset)
        asset.modify()
        if created:
            asset.set_editor_property('item_id', tag(row['ItemId']))
            trait.set_editor_property('selection_order', SELECTION_ORDER[row['Grade']])
        elif before['item_id'] != row['ItemId']:
            raise RuntimeError(path + ': ItemId does not match Ammo.csv ' + row['ItemId'])
        trait.set_editor_property('caliber', tag(row['Caliber']))
        trait.set_editor_property('damage_multiplier', float(row['DamageMultiplier']))
        trait.set_editor_property('penetration', int(row['Penetration']))
        validate(asset)
        after = ammo_values(asset)
        if created or after != before:
            save(asset)
        report.append({'asset': 'DA_Item_' + name, 'created': created, 'before': before, 'after': after,
                       'saved': created or after != before})


def report_editor_sockets():
    """Sockets are placed in the editor. Report whether the ones the shotgun needs exist."""
    hand = unreal.load_asset(MANNEQUIN)
    shotgun = unreal.load_asset(SHOTGUN_MESH)
    report.append({'editor_sockets': {
        'SKM_UEFN_Mannequin Socket_Shotgun': bool(hand.find_socket('Socket_Shotgun')),
        'SKM_Shotgun_87 Muzzle': bool(shotgun.find_socket('Muzzle')),
    }})


def setup_new_shotgun(asset, weapon_row):
    """One-time setup of a shotgun duplicated from the assault rifle."""
    asset.set_editor_property('item_id', tag(weapon_row['ItemId']))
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
        layout.insert(start_index + 1, ('ActionHook.OnTrace', tracers))
    for name, fragments in layout:
        # The impact cue on OnFirstHit is shared by every gun and keeps its own tags.
        if name == 'ActionHook.OnFirstHit':
            continue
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


def apply_weapon_row(asset, row):
    action = asset.get_editor_property('use_action')
    magazine = trait_of(asset, unreal.PDItemMagazineTrait)
    if tag_name(asset.get_editor_property('item_id')) != row['ItemId']:
        raise RuntimeError(asset.get_path_name() + ': ItemId does not match Weapons.csv ' + row['ItemId'])
    if tag_name(magazine.get_editor_property('caliber')) != row['Caliber']:
        raise RuntimeError(asset.get_path_name() + ': caliber does not match Weapons.csv ' + row['Caliber'])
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


def apply_weapons(weapon_rows):
    for name, asset_name in WEAPONS.items():
        if asset_name == 'DA_Item_Shotgun':
            asset, created = duplicate(DEFINITIONS + 'DA_Item_AssaultRifle', DEFINITIONS + asset_name)
        else:
            asset, created = unreal.load_asset(DEFINITIONS + asset_name), False
        asset.modify()
        if created:
            setup_new_shotgun(asset, weapon_rows[name])
        before = weapon_values(asset)
        presentation = asset.get_editor_property('presentation')
        presentation.set_editor_property('held_pose', WEAPON_HELD_POSES[name])
        asset.set_editor_property('presentation', presentation)
        apply_weapon_row(asset, weapon_rows[name])
        validate(asset)
        after = weapon_values(asset)
        # Re-saving an unchanged binary asset only adds a diff nobody made.
        if created or after != before:
            save(asset)
        report.append({'asset': asset_name, 'row': name, 'created': created, 'before': before, 'after': after,
                       'saved': created or after != before})


EQUIPMENT = DEFINITIONS + 'Equipment/'
# Gear.csv SlotType -> combat attribute its ArmorGrade goes to. Backpacks protect nothing.
ARMOR_ATTRIBUTES = {'Armor': 'BodyArmorGrade', 'Helmet': 'HeadArmorGrade', 'Backpack': None}


def gear_asset_name(item_id):
    """Item.Id.Equipment.Vest.Advanced -> DA_Item_Vest_Advanced, as the tier 1 definitions are named."""
    parts = item_id.split('.')
    return 'DA_Item_' + parts[-2] + '_' + parts[-1]


def gear_values(asset):
    equipment = trait_of(asset, unreal.PDItemEquipmentTrait)
    values = {'item_id': tag_name(asset.get_editor_property('item_id')),
              'stats': sorted((str(m.get_editor_property('attribute').get_editor_property('attribute_name')),
                               round(m.get_editor_property('magnitude'), 4))
                              for m in equipment.get_editor_property('stat_modifiers'))}
    containers = [t for t in asset.get_editor_property('traits') if isinstance(t, unreal.PDItemContainerTrait)]
    if containers:
        values['added_slots'] = containers[0].get_editor_property('slot_capacity')
        values['added_weight'] = round(containers[0].get_editor_property('additional_max_weight'), 4)
    return values


def set_container(asset, slots, weight):
    """Gives the definition one Worn Container trait with these added slots/weight, or none for 0 slots."""
    traits = [t for t in asset.get_editor_property('traits') if not isinstance(t, unreal.PDItemContainerTrait)]
    containers = [t for t in asset.get_editor_property('traits') if isinstance(t, unreal.PDItemContainerTrait)]
    if slots > 0:
        container = containers[0] if containers else unreal.new_object(unreal.PDItemContainerTrait, outer=asset)
        container.set_editor_property('slot_capacity', slots)
        container.set_editor_property('additional_max_weight', weight)
        traits.append(container)
    asset.set_editor_property('traits', traits)


def apply_gear(gear_rows):
    inventory = unreal.get_default_object(unreal.PDInventoryComponent)
    base_slots = inventory.get_editor_property('slot_capacity')
    base_weight = inventory.get_editor_property('max_weight')
    for name, row in gear_rows.items():
        asset_name = gear_asset_name(row['ItemId'])
        tier1_name = gear_asset_name(row['ItemId'].rsplit('.', 1)[0] + '.Basic')
        if asset_name == tier1_name:
            asset, created = unreal.load_asset(EQUIPMENT + asset_name), False
        else:
            asset, created = duplicate(EQUIPMENT + tier1_name, EQUIPMENT + asset_name)
        before = gear_values(asset)
        asset.modify()
        if created:
            asset.set_editor_property('item_id', tag(row['ItemId']))
        elif before['item_id'] != row['ItemId']:
            raise RuntimeError(asset.get_path_name() + ': ItemId does not match Gear.csv ' + row['ItemId'])

        # Armor grade replaces the grade modifiers; other stats are kept. Python cannot edit structs
        # inside arrays, so the list is rebuilt.
        equipment = trait_of(asset, unreal.PDItemEquipmentTrait)
        modifiers = [unreal.PDEquipmentStatModifier(attribute=m.get_editor_property('attribute'),
                                                    operation=m.get_editor_property('operation'),
                                                    magnitude=m.get_editor_property('magnitude'))
                     for m in equipment.get_editor_property('stat_modifiers')
                     if str(m.get_editor_property('attribute').get_editor_property('attribute_name'))
                     not in ('HeadArmorGrade', 'BodyArmorGrade')]
        attribute_name, grade = ARMOR_ATTRIBUTES[row['SlotType']], float(row['ArmorGrade'])
        if attribute_name and grade > 0.0:
            modifiers.append(unreal.PDEquipmentStatModifier(
                attribute=unreal.PDItemAuthoringLibrary.make_gameplay_attribute(unreal.PDCombatAttributeSet, attribute_name),
                magnitude=grade))
        equipment.set_editor_property('stat_modifiers', modifiers)

        if row['SlotType'] == 'Backpack':
            set_container(asset, int(row['InventorySlots']) - base_slots, float(row['CarryWeight']) - base_weight)
        elif row['SlotType'] == 'Armor':
            set_container(asset, int(row['InventorySlots']), float(row['CarryWeight']))

        validate(asset)
        after = gear_values(asset)
        if created or after != before:
            save(asset)
        report.append({'asset': asset_name, 'row': name, 'created': created, 'before': before, 'after': after,
                       'saved': created or after != before})


def common_values(asset):
    return {
        'display_name': str(asset.get_editor_property('display_name')),
        'max_stack_size': asset.get_editor_property('max_stack_size'),
        'weight': round(asset.get_editor_property('weight'), 4),
    }


def definitions_by_item_id():
    registry = unreal.AssetRegistryHelpers.get_asset_registry()
    result = {}
    for data in registry.get_assets_by_path(DEFINITIONS.rstrip('/'), recursive=True):
        asset = data.get_asset()
        if isinstance(asset, unreal.PDItemDefinition):
            item_id = tag_name(asset.get_editor_property('item_id'))
            if item_id in result:
                raise RuntimeError('Two definitions share ' + item_id)
            result[item_id] = asset
    return result


def ensure_explosion_cue():
    folder, name, cue_tag = GRENADE_CUE
    path = FX + folder + '/' + name
    created = not unreal.EditorAssetLibrary.does_asset_exist(path)
    if created:
        factory = unreal.BlueprintFactory()
        factory.set_editor_property('parent_class', unreal.GameplayCueNotify_Burst)
        blueprint = unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, FX + folder, unreal.Blueprint, factory)
        if blueprint is None:
            raise RuntimeError('Could not create ' + path)
    else:
        blueprint = unreal.load_asset(path)
    cdo = unreal.get_default_object(blueprint.generated_class())
    before = tag_name(cdo.get_editor_property('gameplay_cue_tag'))
    if created or before != cue_tag:
        cdo.set_editor_property('gameplay_cue_tag', tag(cue_tag))
        unreal.BlueprintEditorLibrary.compile_blueprint(blueprint)
        save(blueprint)
    report.append({'asset': folder + '/' + name, 'created': created, 'cue_tag': {'before': before, 'after': cue_tag}})


def make_throw_action(asset, mesh):
    """Single Action: at the throw montage's execute event, take one grenade, then throw it."""
    action = unreal.new_object(unreal.PDSingleActionDefinition, outer=asset)
    action.set_editor_property('action_targeting', unreal.new_object(unreal.PDSelfTargeting, outer=action))
    # Thrown like a gun is fired: right-click shoulder/aim, then left-click (the body faces the aim).
    action.set_editor_property('require_aim', True)
    consume = unreal.new_object(unreal.PDConsumeInventoryItemFragment, outer=action)
    throw = unreal.new_object(unreal.PDThrowProjectileFragment, outer=action)
    launch = throw.get_editor_property('launch_config')
    launch.set_editor_property('projectile_mesh', mesh)
    # Fixed throw speed (work doc 6-1); forward/upward speed keep the class defaults as test values.
    launch.set_editor_property('enable_charge', False)
    for key, value in GRENADE_LAUNCH.items():
        launch.set_editor_property(key, value)
    extent = mesh.get_bounds().box_extent
    launch.set_editor_property('collision_radius', max(1.0, round(max(extent.x, extent.y, extent.z), 1)))
    throw.set_editor_property('launch_config', launch)
    explosion = throw.get_editor_property('explosion_config')
    explosion.set_editor_property('detonation_mode', unreal.PDProjectileDetonationMode.ON_FUSE)
    # Work doc 6-1: the thrower too, every target, blocked by walls.
    explosion.set_editor_property('affect_instigator', True)
    explosion.set_editor_property('maximum_targets', 0)
    explosion.set_editor_property('require_line_of_sight', True)
    throw.set_editor_property('explosion_config', explosion)
    damage = unreal.new_object(unreal.PDApplyGameplayEffectFragment, outer=throw)
    damage.set_editor_property('application_scope', unreal.PDActionScope.TARGET)
    recipe = damage.get_editor_property('effect_recipe')
    recipe.set_editor_property('effect_class', unreal.PDGE_Damage)
    damage.set_editor_property('effect_recipe', recipe)
    throw.set_editor_property('explosion_target_fragments', [damage])
    cue = unreal.new_object(unreal.PDExecuteGameplayCueFragment, outer=throw)
    cue.set_editor_property('application_scope', unreal.PDActionScope.SOURCE)
    cue.set_editor_property('cue_tag', tag(GRENADE_CUE[2]))
    noise = unreal.new_object(unreal.PDReportNoiseFragment, outer=throw)
    noise.set_editor_property('application_scope', unreal.PDActionScope.SOURCE)
    noise.set_editor_property('location_mode', unreal.PDNoiseLocationMode.ACTOR)
    for key, value in EXPLOSION_NOISE.items():
        noise.set_editor_property(key, value)
    throw.set_editor_property('explosion_presentation_fragments', [cue, noise])
    action.set_editor_property('action_hooks', [
        unreal.PDActionHookStruct(hook_tag=tag('ActionHook.OnExecute'), fragments=[consume, throw])])
    return action


def grenade_throw(asset):
    action = asset.get_editor_property('use_action')
    hook = find_hook(action.get_editor_property('action_hooks'), 'ActionHook.OnExecute')
    for fragment in hook.get_editor_property('fragments'):
        if isinstance(fragment, unreal.PDThrowProjectileFragment):
            return fragment
    raise RuntimeError(asset.get_path_name() + ': no Throw Projectile fragment in OnExecute')


def grenade_values(asset):
    throw = grenade_throw(asset)
    explosion = throw.get_editor_property('explosion_config')
    recipe = throw.get_editor_property('explosion_target_fragments')[0].get_editor_property('effect_recipe')
    damage = [v.get_editor_property('magnitude') for v in recipe.get_editor_property('set_by_callers')
              if tag_name(v.get_editor_property('data_tag')) == 'Data.Damage']
    return {
        'damage': round(damage[0], 4) if damage else None,
        'fuse': round(explosion.get_editor_property('fuse_duration'), 4),
        'full_damage_radius': round(explosion.get_editor_property('full_damage_radius'), 4),
        'explosion_radius': round(explosion.get_editor_property('explosion_radius'), 4),
        'edge_damage_scale': round(explosion.get_editor_property('edge_damage_scale'), 4),
    }


def apply_consumables(consumable_rows):
    row = consumable_rows['Consumable_Grenade']
    asset, created = duplicate(CONSUMABLES + 'DA_Item_Heal', GRENADE)
    if created:
        mesh = unreal.load_asset(GRENADE_MESH)
        if mesh is None:
            raise RuntimeError('Missing grenade mesh ' + GRENADE_MESH)
        asset.modify()
        asset.set_editor_property('item_id', tag(row['ItemId']))
        presentation = asset.get_editor_property('presentation')
        presentation.set_editor_property('static_mesh', mesh)
        presentation.set_editor_property('skeletal_mesh', None)
        presentation.set_editor_property('mesh_relative_transform', unreal.Transform())
        asset.set_editor_property('presentation', presentation)
        asset.set_editor_property('use_action', make_throw_action(asset, mesh))
    elif tag_name(asset.get_editor_property('item_id')) != row['ItemId']:
        raise RuntimeError(asset.get_path_name() + ': ItemId does not match Consumables.csv ' + row['ItemId'])
    before = None if created else grenade_values(asset)
    asset.modify()
    throw = grenade_throw(asset)
    explosion = throw.get_editor_property('explosion_config')
    # Consumables.csv radii are meters. The edge damage is a share of the center damage.
    center, edge = float(row['CenterDamage']), float(row['EdgeDamage'])
    explosion.set_editor_property('fuse_duration', float(row['FuseTime']))
    explosion.set_editor_property('explosion_radius', float(row['MaxRadius']) * 100.0)
    explosion.set_editor_property('full_damage_radius', float(row['FullDamageRadius']) * 100.0)
    explosion.set_editor_property('edge_damage_scale', edge / center)
    throw.set_editor_property('explosion_config', explosion)
    damage = throw.get_editor_property('explosion_target_fragments')[0]
    recipe = damage.get_editor_property('effect_recipe')
    # Python cannot edit structs inside arrays, so the SetByCaller list is rebuilt.
    values = [unreal.PDSetByCallerValueStruct(data_tag=v.get_editor_property('data_tag'),
                                              magnitude=v.get_editor_property('magnitude'))
              for v in recipe.get_editor_property('set_by_callers')
              if tag_name(v.get_editor_property('data_tag')) != 'Data.Damage']
    values.append(unreal.PDSetByCallerValueStruct(data_tag=tag('Data.Damage'), magnitude=center))
    recipe.set_editor_property('set_by_callers', values)
    damage.set_editor_property('effect_recipe', recipe)
    validate(asset)
    after = grenade_values(asset)
    if created or after != before:
        save(asset)
    report.append({'asset': 'DA_Item_Grenade', 'row': 'Consumable_Grenade', 'created': created,
                   'before': before, 'after': after, 'saved': created or after != before})


def apply_items(item_rows):
    definitions = definitions_by_item_id()
    for name, row in item_rows.items():
        asset = definitions.pop(row['ItemId'], None)
        if asset is None:
            report.append({'items_row_without_definition': name})
            continue
        before = common_values(asset)
        asset.modify()
        asset.set_editor_property('display_name', row['DisplayName'])
        asset.set_editor_property('max_stack_size', int(row['MaxStackSize']))
        asset.set_editor_property('weight', float(row['Weight']))
        validate(asset)
        after = common_values(asset)
        if after != before:
            save(asset)
        report.append({'asset': asset.get_name(), 'row': name, 'before': before, 'after': after,
                       'saved': after != before})
    for asset in definitions.values():
        report.append({'definition_without_items_row': asset.get_name()})


ensure_cues()
ensure_explosion_cue()
apply_ammo(rows('Ammo.csv'))
apply_weapons(rows('Weapons.csv'))
apply_gear(rows('Gear.csv'))
apply_consumables(rows('Consumables.csv'))
apply_items(rows('Items.csv'))
report_editor_sockets()
print('ITEM_DATA=' + json.dumps(report, ensure_ascii=False))
