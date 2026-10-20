"""Import Plan/데이터/NPCs.csv into /Game/PADO/NPC/DT_NPCs (row struct FPDNPCData). Creates the table if missing.

The CSV is the PM's source of truth and is only read. Its list columns use ';' (e.g. "Buy;Sell") and are converted
to Unreal's array format. Run again after the CSV changes:
    UnrealEditor-Cmd PADO.uproject -run=pythonscript -script="<project>/Scripts/ImportNPCData.py"
"""
import csv
import io
from pathlib import Path

import unreal

FOLDER = '/Game/PADO/NPC'
TABLE_NAME = 'DT_NPCs'
ROW_STRUCT = '/Script/PADO.PDNPCData'
CSV_PATH = Path(__file__).resolve().parent.parent / 'Plan' / '데이터' / 'NPCs.csv'
COLUMNS = ['Name', 'Role', 'DisplayName', 'Services', 'Quests', 'Notes']
LIST_COLUMNS = ('Services', 'Quests')


def to_array(value):
    items = [item.strip() for item in value.split(';') if item.strip()]
    return '(' + ','.join(items) + ')'


def build_csv():
    with open(CSV_PATH, encoding='utf-8-sig', newline='') as source:
        reader = csv.DictReader(source)
        missing = [column for column in COLUMNS if column not in (reader.fieldnames or [])]
        if missing:
            raise RuntimeError('NPCs.csv is missing columns: %s (has %s)' % (missing, reader.fieldnames))
        rows = list(reader)
    output = io.StringIO()
    writer = csv.writer(output, lineterminator='\n')
    writer.writerow(COLUMNS)
    for row in rows:
        writer.writerow([to_array(row[column]) if column in LIST_COLUMNS else row[column] for column in COLUMNS])
    return output.getvalue(), [row['Name'] for row in rows]


def load_or_create_table():
    path = FOLDER + '/' + TABLE_NAME
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        return unreal.load_asset(path)
    factory = unreal.DataTableFactory()
    factory.set_editor_property('struct', unreal.load_object(None, ROW_STRUCT))
    return unreal.AssetToolsHelpers.get_asset_tools().create_asset(TABLE_NAME, FOLDER, unreal.DataTable, factory)


csv_text, names = build_csv()
table = load_or_create_table()
if not table:
    raise RuntimeError('Could not create %s' % TABLE_NAME)
if not unreal.DataTableFunctionLibrary.fill_data_table_from_csv_string(table, csv_text):
    raise RuntimeError('NPC data import failed. Check NPCs.csv values (Role and Services must match the enums).')
unreal.EditorAssetLibrary.save_loaded_asset(table, only_if_is_dirty=False)
imported = [str(name) for name in unreal.DataTableFunctionLibrary.get_data_table_row_names(table)]
if sorted(imported) != sorted(names):
    raise RuntimeError('Imported rows %s do not match the CSV rows %s' % (imported, names))
unreal.log('ImportNPCData: %d rows -> %s/%s (%s)' % (len(imported), FOLDER, TABLE_NAME, ', '.join(imported)))
