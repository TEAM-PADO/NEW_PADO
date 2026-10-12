"""Merge gameplay-menu text into ST_Settings, preserving unrelated entries and metadata."""
from pathlib import Path
import csv
import unreal

table = unreal.load_asset('/Game/PADO/UI/Localization/ST_Settings')
table_id = unreal.StringTableLibrary.get_table_id(table)
export_path = Path(unreal.Paths.project_saved_dir()) / 'Localization' / 'ST_Settings_game_menu.csv'
export_path.parent.mkdir(parents=True, exist_ok=True)
if not unreal.StringTableLibrary.export_table_to_csv_file(table_id, str(export_path)):
    raise RuntimeError('Could not export ST_Settings')
export_encoding = 'utf-16' if export_path.read_bytes().startswith((b'\xff\xfe', b'\xfe\xff')) else 'utf-8-sig'
with export_path.open(encoding=export_encoding, newline='') as source:
    reader = csv.DictReader(source)
    fields = reader.fieldnames
    rows = {row['Key']: row for row in reader}
with (Path(__file__).parent / 'Localization' / 'ST_GameMenu.csv').open(encoding='utf-8-sig', newline='') as source:
    for row in csv.DictReader(source):
        rows.setdefault(row['Key'], {field: '' for field in fields}).update(row)
with export_path.open('w', encoding='utf-8', newline='') as output:
    writer = csv.DictWriter(output, fieldnames=fields)
    writer.writeheader()
    writer.writerows(rows.values())
if not unreal.StringTableLibrary.import_table_from_csv_file(table_id, str(export_path)):
    raise RuntimeError('Could not import updated ST_Settings')
unreal.EditorAssetLibrary.save_loaded_asset(table, only_if_is_dirty=False)
