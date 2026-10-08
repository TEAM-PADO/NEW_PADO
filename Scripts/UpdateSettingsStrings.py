"""Update existing settings String Table only; preserve all widget layouts."""
from pathlib import Path
import unreal
table = unreal.load_asset('/Game/PADO/UI/Localization/ST_Settings')
if table is None:
    raise RuntimeError('Existing ST_Settings missing')
if not unreal.StringTableLibrary.import_table_from_csv_file(unreal.StringTableLibrary.get_table_id(table), str(Path(__file__).parent / 'Localization' / 'ST_Settings.csv')):
    raise RuntimeError('Settings text import failed')
assert unreal.EditorAssetLibrary.save_loaded_asset(table, only_if_is_dirty=False)
unreal.log('Settings String Table updated; no widget layouts rebuilt')
