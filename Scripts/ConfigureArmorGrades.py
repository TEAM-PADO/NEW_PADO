"""Move the basic helmet/vest from the removed Defense attribute to armor grades and set ammo penetration.

Values follow Plan/데이터/Gear.csv (ArmorGrade) and Ammo.csv (Penetration); both are test values.
Only these fields change. Other stat modifiers, traits and ammo multipliers are kept.
Run through Unreal's PythonScript commandlet after building PADOEditor.
"""
import json

import unreal

EQUIPMENT = '/Game/PADO/Item/Definition/Equipment/'
AMMO = '/Game/PADO/Item/Definition/Ammo/'
# Removed attribute -> (new attribute, grade) per definition.
ARMOR = {
    'DA_Item_Helmet_Basic': ('HeadArmorGrade', 1.0),
    'DA_Item_Vest_Basic': ('BodyArmorGrade', 1.0),
}
PENETRATION = {
    'DA_Item_Ammo_Pistol_Basic': 0,
    'DA_Item_Ammo_Pistol_Advanced': 1,
    'DA_Item_Ammo_Rifle_Basic': 0,
    'DA_Item_Ammo_Rifle_Advanced': 1,
    'DA_Item_Ammo_Sniper_Basic': 1,
}


def trait_of(asset, trait_class):
    matches = [t for t in asset.get_editor_property('traits') if isinstance(t, trait_class)]
    if len(matches) != 1:
        raise RuntimeError(asset.get_path_name() + ': expected exactly one ' + trait_class.__name__)
    return matches[0]


def describe(modifier):
    attribute = modifier.get_editor_property('attribute')
    return {'attribute': attribute.get_editor_property('attribute_name'),
            'operation': str(modifier.get_editor_property('operation')),
            'magnitude': modifier.get_editor_property('magnitude')}


def validate(asset):
    # A bool return with out parameters comes back as the out string on success and None on failure.
    if unreal.PDItemAuthoringLibrary.validate_item_definition(asset) is None:
        raise RuntimeError(asset.get_path_name() + ': item definition validation failed')


def configure():
    report = []
    for name, (attribute_name, grade) in ARMOR.items():
        asset = unreal.load_asset(EQUIPMENT + name)
        equipment = trait_of(asset, unreal.PDItemEquipmentTrait)
        before = [describe(m) for m in equipment.get_editor_property('stat_modifiers')]
        grade_attribute = unreal.PDItemAuthoringLibrary.make_gameplay_attribute(unreal.PDCombatAttributeSet, attribute_name)
        modifiers = [m for m in equipment.get_editor_property('stat_modifiers')
                     if m.get_editor_property('attribute').get_editor_property('attribute_name') not in ('Defense', attribute_name)]
        modifiers.append(unreal.PDEquipmentStatModifier(attribute=grade_attribute, magnitude=grade))
        asset.modify()
        equipment.set_editor_property('stat_modifiers', modifiers)
        validate(asset)
        if not unreal.EditorAssetLibrary.save_loaded_asset(asset, only_if_is_dirty=False):
            raise RuntimeError('Could not save ' + name)
        after = [describe(m) for m in equipment.get_editor_property('stat_modifiers')]
        report.append({'asset': name, 'before': before, 'after': after})

    for name, penetration in PENETRATION.items():
        asset = unreal.load_asset(AMMO + name)
        ammo = trait_of(asset, unreal.PDItemAmmoTrait)
        before = {'damage_multiplier': ammo.get_editor_property('damage_multiplier'),
                  'penetration': ammo.get_editor_property('penetration')}
        asset.modify()
        ammo.set_editor_property('penetration', penetration)
        validate(asset)
        if not unreal.EditorAssetLibrary.save_loaded_asset(asset, only_if_is_dirty=False):
            raise RuntimeError('Could not save ' + name)
        after = {'damage_multiplier': ammo.get_editor_property('damage_multiplier'),
                 'penetration': ammo.get_editor_property('penetration')}
        report.append({'asset': name, 'before': before, 'after': after})
    print('ARMOR_GRADES=' + json.dumps(report, ensure_ascii=False))


configure()
