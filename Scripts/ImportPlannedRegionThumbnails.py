"""Import planned-region thumbnails; leave the existing RuinedCity thumbnail intact.

Run with UnrealEditor-Cmd PADO.uproject -run=pythonscript -script=<this file>.
"""
from pathlib import Path
import unreal

root = Path(unreal.Paths.project_dir())
destination = '/Game/PADO/UI/Station/Textures'
for name in ('T_Region_Zombie', 'T_Region_Fantasy'):
    source = root / 'SourceArt' / 'Regions' / (name + '.png')
    if not source.is_file():
        raise RuntimeError('Missing thumbnail source: ' + str(source))
    task = unreal.AssetImportTask()
    task.set_editor_property('filename', str(source))
    task.set_editor_property('destination_path', destination)
    task.set_editor_property('destination_name', name)
    task.set_editor_property('automated', True)
    task.set_editor_property('replace_existing', True)
    task.set_editor_property('save', False)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    texture = unreal.load_asset(destination + '/' + name)
    if not isinstance(texture, unreal.Texture2D):
        raise RuntimeError('Thumbnail import failed: ' + name)
    texture.set_editor_property('lod_group', unreal.TextureGroup.TEXTUREGROUP_UI)
    texture.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_EDITOR_ICON)
    texture.set_editor_property('mip_gen_settings', unreal.TextureMipGenSettings.TMGS_NO_MIPMAPS)
    texture.set_editor_property('never_stream', True)
    if not unreal.EditorAssetLibrary.save_loaded_asset(texture, only_if_is_dirty=False):
        raise RuntimeError('Thumbnail save failed: ' + name)
    unreal.log('PLANNED_REGION_THUMBNAIL_OK: ' + texture.get_path_name())

settings_class = unreal.load_class(None, '/Script/PADO.PDGameFlowSettings')
if not settings_class:
    raise RuntimeError('PADO game flow settings class could not be loaded')
settings = unreal.get_default_object(settings_class)
assert str(settings.get_editor_property('DefaultRegionId')) == 'RuinedCity'
regions = settings.get_editor_property('Regions')
assert len(regions) == 3
expected = {'RuinedCity': ('바스타티아 거주구역', True),
            'Region_Next': ('카르카스', False), 'FantasyWorld': ('익시디아', False)}
for region in regions:
    key = str(region.get_editor_property('RegionId'))
    label, available = expected[key]
    assert str(region.get_editor_property('DisplayName')) == label
    assert region.get_editor_property('bIsAvailable') == available
    assert region.get_editor_property('bDefaultUnlocked') == available
    unreal.log('REGION_CONFIG_OK: ' + key + ' / ' + label)
assert unreal.EditorAssetLibrary.does_asset_exist(destination + '/T_Region_RuinedCity')
unreal.SystemLibrary.execute_console_command(None, 'PD.Cook.Check')
unreal.log('PLANNED_REGIONS_OK')
