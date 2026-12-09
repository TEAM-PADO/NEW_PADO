"""Read PM Items.csv, import only existing item definitions into the temporary NPC service table.
Never changes PM CSV, gameplay tags or item definitions. Incomplete recipes are disabled, not truncated.
Run with UnrealEditor-Cmd -run=pythonscript -script=<this file>.
"""
import csv
import json
from pathlib import Path
import unreal

ROOT = Path(__file__).resolve().parent.parent
SOURCE = ROOT / 'Plan' / '데이터' / 'Items.csv'
FOLDER, NAME = '/Game/PADO/NPC', 'DT_ServiceItems'


def import_items():
    definitions = set()
    for path in unreal.EditorAssetLibrary.list_assets('/Game/PADO/Item', recursive=True, include_folder=False):
        if not unreal.EditorAssetLibrary.find_asset_data(path).asset_class_path.asset_name == 'PDItemDefinition':
            continue
        asset = unreal.load_asset(path)
        tag = asset.get_editor_property('item_id').get_editor_property('tag_name')
        definitions.add(str(tag))
    with SOURCE.open(encoding='utf-8-sig', newline='') as stream:
        rows = list(csv.DictReader(stream))
    by_name = {row['Name']: row for row in rows}
    imported, missing, disabled = [], [], []
    for row in rows:
        if row['ItemId'] not in definitions:
            missing.append({'Name': row['Name'], 'ItemId': row['ItemId']})
            continue
        materials, unresolved = [], []
        for token in filter(None, row['CraftRecipe'].split(';')):
            name, count = token.rsplit(':', 1)
            material = by_name.get(name)
            if not material or material['ItemId'] not in definitions:
                unresolved.append(name)
            else:
                materials.append({'ItemId': {'TagName': material['ItemId']}, 'Count': int(count)})
        if unresolved:
            disabled.append({'Name': row['Name'], 'MissingMaterials': unresolved})
        npc = {'Blacksmith': 'NPC_Blacksmith', 'CoreSpecialist': 'NPC_CoreSpecialist'}.get(row['ServiceNPC'], 'None')
        # Shop tabs (UI doc 5): Weapon, Ammo, Armor/Helmet/Backpack -> Gear, Consumable. Anything else is not sold.
        shop_tab = {'Weapon': 'Weapon', 'Ammo': 'Ammo', 'Armor': 'Gear', 'Helmet': 'Gear', 'Backpack': 'Gear',
                    'Consumable': 'Consumable'}.get(row['Category'], 'Other')
        unlock = row['Unlock']
        shared_unlock = unlock.removeprefix('SharedItem:') if unlock.startswith('SharedItem:') else ''
        if shared_unlock and shared_unlock not in definitions:
            raise ValueError(f"{row['Name']}: unknown shared unlock {shared_unlock}")
        # Advanced/AP ammo also needs its caliber opened first: one quest grants every caliber's tier, and that
        # grant alone must not open a caliber the player lacks. A caliber whose basic ammo is open from the start
        # adds no condition (initially unlocked items are never written to the unlocked set).
        required_unlock = ''
        tier = next((s for s in ('_ArmorPiercing', '_Advanced') if row['Name'].endswith(s)), '')
        if row['Category'] == 'Ammo' and tier:
            basic = by_name.get(row['Name'].removesuffix(tier) + '_Basic')
            if not basic or basic['ItemId'] not in definitions:
                raise ValueError(f"{row['Name']}: missing basic ammo row for its caliber unlock")
            if basic['Unlock'] != '처음부터':
                required_unlock = basic['ItemId']
        imported.append({
            'Name': row['Name'], 'ItemId': {'TagName': row['ItemId']},
            'bBuyable': row['Buyable'].lower() == 'true', 'BuyPrice': int(row['BuyPrice']),
            'SellPrice': int(row['SellPrice']), 'SupplySellPrice': int(row['SupplySellPrice']),
            'bInitiallyUnlocked': unlock == '처음부터', 'CraftNPC': npc,
            'SharedUnlockItemId': {'TagName': shared_unlock or 'None'},
            'RequiredUnlockItemId': {'TagName': required_unlock or 'None'},
            'RequiredActiveQuest': unlock.removeprefix('ActiveQuest:') if unlock.startswith('ActiveQuest:') else 'None',
            'CraftYield': 0 if unresolved else int(row['CraftYield']), 'Materials': [] if unresolved else materials,
            'ShopTab': shop_tab,
        })
    path = FOLDER + '/' + NAME
    table = unreal.load_asset(path) if unreal.EditorAssetLibrary.does_asset_exist(path) else None
    if not table:
        factory = unreal.DataTableFactory()
        factory.set_editor_property('struct', unreal.load_object(None, '/Script/PADO.PDServiceItemData'))
        table = unreal.AssetToolsHelpers.get_asset_tools().create_asset(NAME, FOLDER, unreal.DataTable, factory)
    if not table or not unreal.DataTableFunctionLibrary.fill_data_table_from_json_string(table, json.dumps(imported, ensure_ascii=False)):
        raise RuntimeError('Service item import failed')
    unreal.EditorAssetLibrary.save_loaded_asset(table, only_if_is_dirty=False)
    report = {'Imported': [row['Name'] for row in imported], 'MissingDefinitions': missing, 'DisabledRecipes': disabled}
    output = ROOT / 'Saved' / 'Diagnostics' / 'ServiceItemImport.json'
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding='utf-8')
    unreal.log('ImportServiceItems: %d rows, %d missing items, %d incomplete recipes. Report: %s' % (len(imported), len(missing), len(disabled), output))


import_items()
