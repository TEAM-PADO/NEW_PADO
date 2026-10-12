"""Create ST_Station if missing, then refresh its source text from CSV. Touches no other asset."""
from pathlib import Path
import unreal

folder = '/Game/PADO/UI/Localization'
path = folder + '/ST_Station'
table = unreal.load_asset(path)
if not table:
    table = unreal.AssetToolsHelpers.get_asset_tools().create_asset('ST_Station', folder, unreal.StringTable, unreal.StringTableFactory())
if not table:
    raise RuntimeError('Could not create ST_Station')
csv_path = Path(__file__).parent / 'Localization' / 'ST_Station.csv'
if not unreal.StringTableLibrary.import_table_from_csv_file(unreal.StringTableLibrary.get_table_id(table), str(csv_path)):
    raise RuntimeError('Could not import ST_Station source text')
unreal.EditorAssetLibrary.save_loaded_asset(table, only_if_is_dirty=False)
