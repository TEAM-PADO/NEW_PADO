"""Update only the raid HUD String Table from its tracked CSV source."""
from pathlib import Path
import unreal

folder = '/Game/PADO/UI/Localization'
table = unreal.load_asset(folder + '/ST_RaidHUD')
if not table:
    table = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
        'ST_RaidHUD', folder, unreal.StringTable, unreal.StringTableFactory())
if not table:
    raise RuntimeError('Could not create ST_RaidHUD')
csv_path = Path(__file__).parent / 'Localization' / 'ST_RaidHUD.csv'
if not unreal.StringTableLibrary.import_table_from_csv_file(
        unreal.StringTableLibrary.get_table_id(table), str(csv_path)):
    raise RuntimeError('Could not import ST_RaidHUD source text')
unreal.EditorAssetLibrary.save_loaded_asset(table, only_if_is_dirty=False)
