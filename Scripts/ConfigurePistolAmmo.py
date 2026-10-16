"""Author pistol ammunition and align the pistol DA with the combat specification.

Run in the NEW_PADO editor with runpy.run_path(..., run_name='__main__').
Gameplay tags must already be present in Config/DefaultGameplayTags.ini.
Existing presentation, recoil, cues, targeting and noise settings are preserved.
"""
from pathlib import Path
import json
import shutil

import unreal


DEFINITIONS = '/Game/PADO/Item/Definition'
CALIBER = 'Item.Caliber.Pistol'
AMMUNITION = (
    ('Basic', '권총 일반탄', 1.0, 0),
    ('Advanced', '권총 고급탄', 2.0, 1),
)


def tag(name):
    value = unreal.GameplayTag()
    value.import_text('(TagName="' + name + '")')
    if str(value.get_editor_property('tag_name')) != name:
        raise RuntimeError('Gameplay tag is not registered: ' + name)
    return value


def trait_of(asset, trait_class):
    matches = [t for t in asset.get_editor_property('traits') if isinstance(t, trait_class)]
    if len(matches) != 1:
        raise RuntimeError(asset.get_path_name() + ': expected exactly one ' + trait_class.__name__)
    return matches[0]


def configure():
    root = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())).resolve()
    if root.name.lower() != 'new_pado' or not (root / 'PADO.uproject').is_file():
        raise RuntimeError('This script must run in NEW_PADO.')
    # Validate tags and existing authoring before creating or saving anything.
    for name in [CALIBER] + ['Item.Id.Ammo.Pistol.' + kind for kind, *_ in AMMUNITION]:
        tag(name)
    pistol = unreal.load_asset(DEFINITIONS + '/DA_Item_Pistol')
    magazine = trait_of(pistol, unreal.PDItemMagazineTrait)
    action = pistol.get_editor_property('use_action')
    assert isinstance(action, unreal.PDFireActionDefinition)
    montage = magazine.get_editor_property('reload_montage')
    assert montage and abs(montage.get_play_length() - 2.0) < 0.001
    damage_values = []
    for hook in action.get_editor_property('action_hooks'):
        for fragment in hook.get_editor_property('fragments'):
            if isinstance(fragment, unreal.PDApplyGameplayEffectFragment):
                recipe = fragment.get_editor_property('effect_recipe')
                for value in recipe.get_editor_property('set_by_callers'):
                    if str(value.get_editor_property('data_tag').get_editor_property('tag_name')) == 'Data.Damage':
                        damage_values.append(value.get_editor_property('magnitude'))
    assert len(damage_values) == 1 and abs(damage_values[0] - 20.0) < 0.001, damage_values

    report_dir = root / 'Saved' / 'PistolAmmo'
    report_dir.mkdir(parents=True, exist_ok=True)
    before = report_dir / 'Before'
    before.mkdir(exist_ok=True)
    for relative in ['Content/PADO/Item/Definition/DA_Item_Pistol.uasset'] + [
        'Content/PADO/Item/Definition/Ammo/DA_Item_Ammo_Pistol_' + kind + '.uasset'
        for kind, *_ in AMMUNITION
    ]:
        source = root / relative
        backup = before / source.name
        if source.exists() and not backup.exists():
            shutil.copy2(source, backup)

    assets = []
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    for kind, label, multiplier, order in AMMUNITION:
        name = 'DA_Item_Ammo_Pistol_' + kind
        folder = DEFINITIONS + '/Ammo'
        path = folder + '/' + name
        asset = unreal.load_asset(path) if unreal.EditorAssetLibrary.does_asset_exist(path) else None
        if asset is None:
            factory = unreal.DataAssetFactory()
            factory.set_editor_property('data_asset_class', unreal.PDItemDefinition)
            asset = tools.create_asset(name, folder, unreal.PDItemDefinition, factory)
            assert asset, path
            # Match the project's existing prototype ammo pickup presentation.
            presentation = asset.get_editor_property('presentation')
            presentation.set_editor_property('static_mesh', unreal.load_asset('/Engine/BasicShapes/Cube'))
            presentation.set_editor_property('mesh_relative_transform', unreal.Transform(scale=unreal.Vector(0.12, 0.08, 0.06)))
            presentation.set_editor_property('collision_radius', 10.0)
            asset.set_editor_property('presentation', presentation)
            ammo = unreal.new_object(unreal.PDItemAmmoTrait, outer=asset)
            asset.set_editor_property('traits', [ammo])
        else:
            ammo = trait_of(asset, unreal.PDItemAmmoTrait)
        asset.modify()
        asset.set_editor_property('item_id', tag('Item.Id.Ammo.Pistol.' + kind))
        asset.set_editor_property('display_name', label)
        asset.set_editor_property('max_stack_size', 60)
        asset.set_editor_property('weight', 0.01)
        ammo.set_editor_property('caliber', tag(CALIBER))
        ammo.set_editor_property('damage_multiplier', multiplier)
        ammo.set_editor_property('selection_order', order)
        assets.append(asset)

    pistol.modify()
    pistol.set_editor_property('display_name', '권총')
    pistol.set_editor_property('max_stack_size', 1)
    pistol.set_editor_property('weight', 1.0)
    magazine.set_editor_property('capacity', 12)
    magazine.set_editor_property('caliber', tag(CALIBER))
    magazine.set_editor_property('starting_ammo_item_id', tag('Item.Id.Ammo.Pistol.Basic'))
    magazine.set_editor_property('reload_speed', 1.0)
    action.set_editor_property('fire_mode', unreal.PDFireMode.SEMI_AUTOMATIC)
    action.set_editor_property('shot_interval', 0.2)
    action.set_editor_property('headshot_damage_multiplier', 2.5)
    assets.append(pistol)

    for asset in assets:
        # A bool return with an out string becomes None on failure, a string on success.
        error = unreal.PDItemAuthoringLibrary.validate_item_definition(asset)
        if error is None:
            raise RuntimeError('Definition validation failed: ' + asset.get_path_name())
    for asset in assets:
        assert unreal.EditorAssetLibrary.save_loaded_asset(asset, only_if_is_dirty=False), asset.get_path_name()
    report = {
        'assets': [asset.get_path_name() for asset in assets],
        'caliber': CALIBER, 'capacity': 12, 'reload_seconds': 2.0,
        'shot_interval': 0.2, 'body_damage': [20, 40], 'head_damage': [50, 100],
        'ammo_stack': 60, 'ammo_weight_kg': 0.01, 'definitions_valid': True,
    }
    (report_dir / 'Authoring.json').write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding='utf-8')
    print('PISTOL_AMMO_AUTHORED=' + json.dumps(report, ensure_ascii=False))


if __name__ == '__main__':
    configure()
