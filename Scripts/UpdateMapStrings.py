"""Refresh only the map String Table from its source CSV."""
from pathlib import Path
import unreal

folder = '/Game/PADO/UI/Localization'
table = unreal.load_asset(folder + '/ST_Map')
if not table:
    table = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
        'ST_Map', folder, unreal.StringTable, unreal.StringTableFactory())
if not table or not unreal.StringTableLibrary.import_table_from_csv_file(
        unreal.StringTableLibrary.get_table_id(table), str(Path(unreal.Paths.project_dir()) / 'Scripts/Localization/ST_Map.csv')):
    raise RuntimeError('Map String Table import failed')
unreal.EditorAssetLibrary.save_loaded_asset(table, only_if_is_dirty=False)
