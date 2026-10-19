"""Create ST_Service if missing, then refresh its source text from CSV. Touches no other asset."""
from pathlib import Path
import unreal

folder = '/Game/PADO/UI/Localization'
path = folder + '/ST_Service'
table = unreal.load_asset(path)
if not table:
    table = unreal.AssetToolsHelpers.get_asset_tools().create_asset('ST_Service', folder, unreal.StringTable, unreal.StringTableFactory())
if not table:
    raise RuntimeError('Could not create ST_Service')
csv_path = Path(__file__).parent / 'Localization' / 'ST_Service.csv'
if not unreal.StringTableLibrary.import_table_from_csv_file(unreal.StringTableLibrary.get_table_id(table), str(csv_path)):
    raise RuntimeError('Could not import ST_Service source text')
unreal.EditorAssetLibrary.save_loaded_asset(table, only_if_is_dirty=False)
