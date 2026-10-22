"""Import the authored 510-triangle scrap and its PD item definition.

Run with UnrealEditor-Cmd PADO.uproject -run=pythonscript -script=<this file>.
Only creates this item's assets; existing unrelated content is never saved.
"""
from pathlib import Path
import json
import unreal

ROOT = Path('D:/Unreal/Projects/NEW_PADO')
assert Path(unreal.Paths.project_dir()).resolve() == ROOT.resolve()
SOURCE = ROOT / 'SourceArt/Items/ScrapMetal'
FOLDER = '/Game/PADO/Item/Mesh/Material/ScrapMetal'
DEFINITION = '/Game/PADO/Item/Definition/Material/DA_Item_Material_ScrapMetal'
TAG = 'Item.Id.Material.ScrapMetal'
tools = unreal.AssetToolsHelpers.get_asset_tools()
library = unreal.EditorAssetLibrary
owned = []

def imported(filename, name, options=None, factory=None):
    path = FOLDER + '/' + name
    if library.does_asset_exist(path):
        raise RuntimeError('Refusing to overwrite existing asset: ' + path)
    task = unreal.AssetImportTask()
    task.set_editor_property('filename', str(filename))
    task.set_editor_property('destination_path', FOLDER)
    task.set_editor_property('destination_name', name)
    task.set_editor_property('automated', True)
    task.set_editor_property('replace_existing', False)
    task.set_editor_property('save', False)
    if options:
        task.set_editor_property('options', options)
    if factory:
        task.set_editor_property('factory', factory)
    tools.import_asset_tasks([task])
    result = unreal.load_asset(path)
    if result is None:
        raise RuntimeError('Import failed: ' + path + ' results=' + str(task.get_editor_property('imported_object_paths')))
    owned.append(result)
    return result

assert not library.does_asset_exist(DEFINITION), 'Item already exists; review before replacing'
unreal.SystemLibrary.execute_console_command(None, 'Interchange.FeatureFlags.Import.FBX 0')
options = unreal.FbxImportUI()
options.set_editor_property('automated_import_should_detect_type', False)
options.set_editor_property('mesh_type_to_import', unreal.FBXImportType.FBXIT_STATIC_MESH)
options.set_editor_property('import_mesh', True)
options.set_editor_property('import_as_skeletal', False)
options.set_editor_property('import_materials', False)
options.set_editor_property('import_textures', False)
data = options.get_editor_property('static_mesh_import_data')
data.set_editor_property('combine_meshes', True)
data.set_editor_property('auto_generate_collision', False)
data.set_editor_property('generate_lightmap_u_vs', True)
data.set_editor_property('convert_scene', True)
data.set_editor_property('convert_scene_unit', True)
data.set_editor_property('import_uniform_scale', 1.0)
data.set_editor_property('normal_import_method', unreal.FBXNormalImportMethod.FBXNIM_IMPORT_NORMALS)
mesh = imported(SOURCE / 'SM_Material_ScrapMetal_600.fbx', 'SM_Material_ScrapMetal', options, unreal.FbxFactory())
nanite = mesh.get_editor_property('nanite_settings')
nanite.set_editor_property('enabled', False)
mesh.set_editor_property('nanite_settings', nanite)
triangles = mesh.get_num_triangles(0)
bounds = mesh.get_bounds()
size = [bounds.box_extent.x * 2, bounds.box_extent.y * 2, bounds.box_extent.z * 2]
assert triangles == 510, f'Expected 510 triangles, got {triangles}'
assert all(abs(a-b) < 0.15 for a,b in zip(sorted(size), [3.15, 11.1, 18.8])), size

textures = {}
for suffix in ['BaseColor', 'Metallic', 'Roughness', 'Normal']:
    texture = imported(SOURCE / 'Textures' / ('T_ScrapMetal_' + suffix + '.png'), 'T_ScrapMetal_' + suffix, factory=unreal.TextureFactory())
    texture.set_editor_property('srgb', suffix == 'BaseColor')
    if suffix == 'Normal':
        texture.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_NORMALMAP)
        texture.set_editor_property('flip_green_channel', True)
    elif suffix in ['Metallic', 'Roughness']:
        texture.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_MASKS)
    textures[suffix] = texture

material_path = FOLDER + '/M_ScrapMetal'
assert not library.does_asset_exist(material_path), material_path
material = tools.create_asset('M_ScrapMetal', FOLDER, unreal.Material, unreal.MaterialFactoryNew())
assert material
owned.append(material)
editing = unreal.MaterialEditingLibrary
properties = {'BaseColor': unreal.MaterialProperty.MP_BASE_COLOR, 'Metallic': unreal.MaterialProperty.MP_METALLIC, 'Roughness': unreal.MaterialProperty.MP_ROUGHNESS, 'Normal': unreal.MaterialProperty.MP_NORMAL}
for index, (suffix, texture) in enumerate(textures.items()):
    node = editing.create_material_expression(material, unreal.MaterialExpressionTextureSample, -450, index * 210)
    node.set_editor_property('texture', texture)
    sampler = unreal.MaterialSamplerType.SAMPLERTYPE_COLOR
    if suffix == 'Normal':
        sampler = unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL
    elif suffix in ['Metallic', 'Roughness']:
        sampler = unreal.MaterialSamplerType.SAMPLERTYPE_MASKS
    node.set_editor_property('sampler_type', sampler)
    assert editing.connect_material_property(node, 'R' if suffix in ['Metallic', 'Roughness'] else 'RGB', properties[suffix])
editing.recompile_material(material)
mesh.set_material(0, material)

icon = imported(SOURCE / 'T_ScrapMetal_Icon.png', 'T_ScrapMetal_Icon', factory=unreal.TextureFactory())
icon.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_EDITOR_ICON)
icon.set_editor_property('lod_group', unreal.TextureGroup.TEXTUREGROUP_UI)
icon.set_editor_property('srgb', True)
icon.set_editor_property('mip_gen_settings', unreal.TextureMipGenSettings.TMGS_NO_MIPMAPS)

tag = unreal.GameplayTag()
tag.import_text('(TagName="' + TAG + '")')
assert unreal.GameplayTagLibrary.is_gameplay_tag_valid(tag), 'Tag not registered'
item = tools.create_asset('DA_Item_Material_ScrapMetal', '/Game/PADO/Item/Definition/Material', unreal.PDItemDefinition, unreal.DataAssetFactory())
assert item
owned.append(item)
item.set_editor_property('item_id', tag)
item.set_editor_property('display_name', '금속 조각')
item.set_editor_property('max_stack_size', 20)
item.set_editor_property('weight', 0.3)
item.set_editor_property('icon', icon)
presentation = item.get_editor_property('presentation')
presentation.set_editor_property('static_mesh', mesh)
presentation.set_editor_property('collision_radius', 12.0)
item.set_editor_property('presentation', presentation)
assert unreal.PDItemAuthoringLibrary.validate_item_definition(item) is not None
for asset in owned:
    assert library.save_loaded_asset(asset, only_if_is_dirty=False), asset.get_path_name()

report = {
    'mesh': mesh.get_path_name(), 'triangles': triangles, 'vertices': mesh.get_num_vertices(0),
    'size_cm': size, 'lod_count': mesh.get_num_lods(), 'material_slots': len(mesh.get_editor_property('static_materials')),
    'nanite': mesh.get_editor_property('nanite_settings').enabled,
    'material': material.get_path_name(), 'normal_green_flipped_for_unreal': True,
    'definition': item.get_path_name(), 'item_id': TAG, 'display_name': str(item.get_editor_property('display_name')),
    'max_stack_size': item.get_editor_property('max_stack_size'), 'weight_kg': item.get_editor_property('weight'),
    'icon': icon.get_path_name(), 'definition_valid': True, 'saved_assets': [a.get_path_name() for a in owned],
}
output = ROOT / 'Saved/ArtTests/MetalScrap/unreal_import_report.json'
output.write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding='utf-8')
print('SCRAP_IMPORT_SUCCESS=' + json.dumps(report, ensure_ascii=False))
