"""Read back the saved scrap assets in a fresh Unreal process."""
import unreal
import json
from pathlib import Path

ROOT = Path('D:/Unreal/Projects/NEW_PADO')
assert Path(unreal.Paths.project_dir()).resolve() == ROOT.resolve()
FOLDER = '/Game/PADO/Item/Mesh/Material/ScrapMetal'
PATH = '/Game/PADO/Item/Definition/Material/DA_Item_Material_ScrapMetal'
item = unreal.load_asset(PATH)
assert isinstance(item, unreal.PDItemDefinition)
assert unreal.PDItemAuthoringLibrary.validate_item_definition(item) is not None
assert str(item.get_editor_property('display_name')) == '금속 조각'
assert item.get_editor_property('max_stack_size') == 20
assert abs(item.get_editor_property('weight') - 0.3) < 1e-6
tag = item.get_editor_property('item_id')
assert str(tag.get_editor_property('tag_name')) == 'Item.Id.Material.ScrapMetal'
assert unreal.GameplayTagLibrary.is_gameplay_tag_valid(tag)
mesh = item.get_editor_property('presentation').get_editor_property('static_mesh')
assert mesh.get_path_name() == FOLDER + '/SM_Material_ScrapMetal.SM_Material_ScrapMetal'
assert mesh.get_num_triangles(0) == 510
assert mesh.get_material(0).get_path_name() == FOLDER + '/M_ScrapMetal.M_ScrapMetal'
assert item.get_editor_property('icon') is not None
assert item.get_editor_property('use_action') is None
assert len(item.get_editor_property('traits')) == 0
assert item.supports_stacking()
assert not item.is_weapon()
assert not item.is_usable()
normal = unreal.load_asset(FOLDER + '/T_ScrapMetal_Normal')
assert not normal.get_editor_property('srgb')
assert normal.get_editor_property('flip_green_channel')
assert normal.get_editor_property('compression_settings') == unreal.TextureCompressionSettings.TC_NORMALMAP
registered = unreal.SystemLibrary.get_primary_asset_id_list(unreal.PrimaryAssetType('Item'))
registered_ids = [unreal.SystemLibrary.conv_primary_asset_id_to_string(a) for a in registered]
assert 'Item:DA_Item_Material_ScrapMetal' in registered_ids, registered_ids
seen = {}
errors = []
definitions = []
for path in unreal.EditorAssetLibrary.list_assets('/Game/PADO/Item/Definition', recursive=True, include_folder=False):
    definition = unreal.load_asset(path)
    if not isinstance(definition, unreal.PDItemDefinition):
        continue
    name = str(definition.get_editor_property('item_id').get_editor_property('tag_name'))
    if name in seen:
        errors.append('Duplicate ItemId: ' + name)
    seen[name] = path
    if unreal.PDItemAuthoringLibrary.validate_item_definition(definition) is None:
        errors.append('Invalid definition: ' + path)
    definitions.append(path)
assert not errors, errors
bounds = mesh.get_bounds()
report = {'reload_valid': True, 'mesh': mesh.get_path_name(), 'triangles': mesh.get_num_triangles(0), 'size_cm': [bounds.box_extent.x*2, bounds.box_extent.y*2, bounds.box_extent.z*2], 'lod_count': mesh.get_num_lods(), 'material_slots': len(mesh.get_editor_property('static_materials')), 'nanite': mesh.get_editor_property('nanite_settings').enabled, 'definition': item.get_path_name(), 'item_id': str(tag.get_editor_property('tag_name')), 'display_name': str(item.get_editor_property('display_name')), 'max_stack_size': item.get_editor_property('max_stack_size'), 'weight_kg': item.get_editor_property('weight'), 'primary_asset_registered': True, 'primary_asset_id': 'Item:DA_Item_Material_ScrapMetal', 'item_id_unique': True, 'definition_count': len(definitions), 'all_definition_validation_errors': errors, 'material_and_icon_references_valid': True, 'normal_settings_valid': True}
(ROOT / 'Saved/ArtTests/MetalScrap/unreal_verification.json').write_text(json.dumps(report, indent=2), encoding='utf-8')
print('SCRAP_VERIFIED=' + json.dumps(report))
