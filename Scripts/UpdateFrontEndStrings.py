"""Refresh frontend source text only; does not modify theme or map assets."""
from pathlib import Path
import unreal

table = unreal.load_asset('/Game/PADO/UI/Localization/ST_FrontEnd')
if not table:
    raise RuntimeError('ST_FrontEnd is missing')
csv_path = Path(__file__).parent / 'Localization' / 'ST_FrontEnd.csv'
if not unreal.StringTableLibrary.import_table_from_csv_file(unreal.StringTableLibrary.get_table_id(table), str(csv_path)):
    raise RuntimeError('Could not import ST_FrontEnd source text')
unreal.EditorAssetLibrary.save_loaded_asset(table, only_if_is_dirty=False)
