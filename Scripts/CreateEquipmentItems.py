"""Create the first three equipment definitions, validate them, and update inventory text.

Existing definitions are validated without overwriting their authored values.
Meshes and numeric values below are explicitly prototype content, not final balance/art.
Run through Unreal's PythonScript commandlet after building PADOEditor.
"""
from pathlib import Path
import json
import runpy
import unreal

folder = '/Game/PADO/Item/Definition/Equipment'
tools = unreal.AssetToolsHelpers.get_asset_tools()
items = [
    ('DA_Item_Helmet_Basic', 'Item.Id.Equipment.Helmet.Basic', '헬멧', unreal.PDEquipmentType.HEADWEAR, 1.0, 5.0, '/Engine/BasicShapes/Sphere', (0.2, 0.2, 0.12)),
    ('DA_Item_Vest_Basic', 'Item.Id.Equipment.Vest.Basic', '조끼', unreal.PDEquipmentType.BODY_ARMOR, 3.0, 10.0, '/Engine/BasicShapes/Cube', (0.3, 0.15, 0.4)),
    ('DA_Item_Backpack_Basic', 'Item.Id.Equipment.Backpack.Basic', '배낭', unreal.PDEquipmentType.BACKPACK, 1.5, 0.0, '/Engine/BasicShapes/Cube', (0.25, 0.15, 0.35)),
]
report = []
for name, tag, label, category, weight, defense, mesh_path, scale in items:
    path = folder + '/' + name
    asset = unreal.load_asset(path) if unreal.EditorAssetLibrary.does_asset_exist(path) else None
    created = asset is None
    if created:
        asset = tools.create_asset(name, folder, unreal.PDItemDefinition, unreal.DataAssetFactory())
        if asset is None:
            raise RuntimeError('Could not create ' + name)
        item_id = unreal.GameplayTag()
        item_id.import_text('(TagName="' + tag + '")')
        asset.set_editor_property('item_id', item_id)
        asset.set_editor_property('display_name', label)
        asset.set_editor_property('max_stack_size', 1)
        asset.set_editor_property('weight', weight)
        presentation = asset.get_editor_property('presentation')
        presentation.set_editor_property('static_mesh', unreal.load_asset(mesh_path))
        presentation.set_editor_property('mesh_relative_transform', unreal.Transform(scale=unreal.Vector(*scale)))
        asset.set_editor_property('presentation', presentation)
        equipment = unreal.new_object(unreal.PDItemEquipmentTrait, outer=asset)
        equipment.set_editor_property('slot_type', category)
        if defense:
            attribute = unreal.PDItemAuthoringLibrary.make_gameplay_attribute(unreal.PDCombatAttributeSet, 'Defense')
            equipment.set_editor_property('stat_modifiers', [unreal.PDEquipmentStatModifier(attribute=attribute, magnitude=defense)])
        traits = [equipment]
        if category == unreal.PDEquipmentType.BACKPACK:
            container = unreal.new_object(unreal.PDItemContainerTrait, outer=asset)
            container.set_editor_property('slot_capacity', 12)
            container.set_editor_property('additional_max_weight', 10.0)
            traits.append(container)
        asset.set_editor_property('traits', traits)
    # Unreal Python treats a bool return with out parameters as a success flag:
    # success yields the out string, failure yields None.
    error = unreal.PDItemAuthoringLibrary.validate_item_definition(asset)
    valid = error is not None
    if not valid:
        raise RuntimeError(name + ': item definition validation failed')
    if created and not unreal.EditorAssetLibrary.save_loaded_asset(asset, only_if_is_dirty=False):
        raise RuntimeError('Could not save ' + name)
    report.append({'asset': asset.get_path_name(), 'created': created, 'valid': valid})

runpy.run_path(str(Path(__file__).with_name('UpdateInventoryStrings.py')))
output = Path(unreal.Paths.project_saved_dir()) / 'EquipmentRestore' / 'Assets.json'
output.parent.mkdir(parents=True, exist_ok=True)
output.write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding='utf-8')
print('EQUIPMENT_ASSETS=' + json.dumps(report, ensure_ascii=False))
