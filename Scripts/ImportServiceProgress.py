"""Full preflight before writing service tables/strings. Saved player progress is never imported.
Default source: Plan/데이터/ServiceQuests.json. Explicit planning projection: main(source='plan').
"""
import csv
import io
import json
import sys
from pathlib import Path
import unreal

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / 'Scripts'))
from ServiceQuestData import parse_prerequisites, check_prerequisite_cycles, plan_rows, validate
PM = ROOT / 'Plan' / '데이터'
STRINGS = ROOT / 'Scripts' / 'Localization' / 'ST_Service.csv'


def read(path):
    with path.open(encoding='utf-8-sig', newline='') as stream:
        return list(csv.DictReader(stream))


def export(name):
    table = unreal.load_asset('/Game/PADO/NPC/' + name)
    return json.loads(unreal.DataTableFunctionLibrary.export_data_table_to_json_string(table)) if table else []


def save_table(name, struct_name, rows):
    folder = '/Game/PADO/NPC'
    table = unreal.load_asset(folder + '/' + name)
    if table and export(name) == rows:
        return
    if not table:
        factory = unreal.DataTableFactory()
        factory.set_editor_property('struct', unreal.load_object(None, '/Script/PADO.' + struct_name))
        table = unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, folder, unreal.DataTable, factory)
    if not table or not unreal.DataTableFunctionLibrary.fill_data_table_from_json_string(table, json.dumps(rows, ensure_ascii=False)):
        raise RuntimeError('Failed importing ' + name)
    unreal.EditorAssetLibrary.save_loaded_asset(table, only_if_is_dirty=False)


def main(source='runtime', dry_run=False):
    if source not in ('runtime', 'plan'):
        raise ValueError('source must be runtime or plan')
    item_source = read(PM / 'Items.csv')
    items = {r['Name']: r['ItemId'] for r in item_source}
    previous = {r['Name']: r for r in export('DT_ServiceQuests')}
    npcs = export('DT_NPCs')
    flow_settings = unreal.get_default_object(unreal.load_class(None, '/Script/PADO.PDGameFlowSettings'))
    regions = {str(r.get_editor_property('RegionId')) for r in flow_settings.get_editor_property('Regions')}
    targets = {}
    for raw in read(PM / 'QuestTargets.csv'):
        name = raw['Name']
        if not name or name in targets:
            raise ValueError('Empty/duplicate target: ' + name)
        row = {k: raw[k] for k in ('Type', 'RegionId', 'DisplayName', 'ActorClass', 'ExtractionId')}
        if row['Type'] not in ('Visit', 'Kill', 'Extract', 'Interact') or (row['RegionId'] and row['RegionId'] not in regions):
            raise ValueError('Unknown target type/region: ' + name)
        if row['Type'] == 'Kill':
            cls = unreal.load_class(None, row['ActorClass']) if row['ActorClass'] else None
            if not cls or not isinstance(unreal.get_default_object(cls), unreal.PDAICharacterBase):
                raise ValueError('Kill target needs a real AI class: ' + name)
            # ActorPath narrows a shared class to one placed enemy that reports this row as its QuestTargetId.
            row['bPlacedActorOnly'] = bool(raw.get('ActorPath'))
            if row['bPlacedActorOnly']:
                actor = unreal.load_object(None, raw['ActorPath'])
                if not actor or not unreal.MathLibrary.class_is_child_of(actor.get_class(), cls) or str(actor.get_editor_property('QuestTargetId')) != name:
                    raise ValueError('Placed kill target QuestTargetId/class mismatch: ' + name)
        elif row['Type'] == 'Visit':
            actor = unreal.load_object(None, raw['ActorPath']) if raw.get('ActorPath') else None
            if not actor:
                raise ValueError('Visit target has no actual placed actor: ' + name)
            if row['ExtractionId']:
                if not isinstance(actor, unreal.PDRaidExtractionPoint) or str(actor.get_editor_property('ExitId')) != row['ExtractionId']:
                    raise ValueError('Placed extraction ID mismatch: ' + name)
            elif not isinstance(actor, unreal.PDQuestVisitPoint) or str(actor.get_editor_property('TargetId')) != name:
                raise ValueError('Placed visit TargetId mismatch: ' + name)
        elif row['Type'] == 'Interact':
            actor = unreal.load_object(None, raw['ActorPath']) if raw.get('ActorPath') else None
            if not isinstance(actor, unreal.PDCaveChargePoint) or str(actor.get_editor_property('TargetId')) != name:
                raise ValueError('Placed charge point TargetId mismatch: ' + name)
        targets[name] = row
    rows = json.loads((PM / 'ServiceQuests.json').read_text(encoding='utf-8-sig'))
    if source == 'plan':
        rows = plan_rows(read(PM / 'Quests.csv'), items, previous)
    if not set(previous).issubset({r['Name'] for r in rows}):
        raise ValueError('Quest ID removal needs an explicit save migration; no assets changed')
    definitions = unreal.AssetRegistryHelpers.get_asset_registry().get_assets_by_class(
        unreal.TopLevelAssetPath('/Script/PADO', 'PDItemDefinition'), True)
    runtime_items = {str(a.get_asset().get_editor_property('ItemId').get_editor_property('TagName')) for a in definitions}
    validate(rows, targets, {r['Name'] for r in npcs}, regions, runtime_items)
    for row in rows:
        old_goals = {g['Id'] for g in previous.get(row['Name'], {}).get('Objectives', [])}
        if not old_goals.issubset({g['Id'] for g in row.get('Objectives', [])}):
            raise ValueError('Objective ID removal needs an explicit save migration: ' + row['Name'])
    # NPC services, portraits and other authored fields stay on their existing rows.
    # The explicit quest assignment/order comes from the same authoring source as the rollout.
    npc_source = read(PM / 'NPCs.csv')
    if len({r['Name'] for r in npc_source}) != len(npc_source):
        raise ValueError('Duplicate NPC source ID')
    assignments = {r['Name']: [q for q in r['Quests'].split(';') if q] for r in npc_source}
    if set(assignments) != {r['Name'] for r in npcs}:
        raise ValueError('NPC source IDs differ from the existing runtime NPCs')
    for npc in npcs:
        ids = assignments[npc['Name']]
        owned = {r['Name'] for r in rows if r['NpcId'] == npc['Name']}
        if len(ids) != len(set(ids)) or set(ids) != owned:
            raise ValueError('NPC quest assignment mismatch: ' + npc['Name'])
        npc['Quests'] = ids
    strings = {r['Key']: r['SourceString'] for r in read(STRINGS)}
    allowed = {'Name', 'NpcId', 'TitleKey', 'AcceptLineKey', 'CompleteLineKey', 'Artwork', 'BriefingKey', 'RecordTextKey',
               'RegionId', 'DisplayOrder', 'Objectives', 'RewardMoney', 'GoalUnlockRegions', 'Prerequisites',
               'Materials', 'AcceptItems', 'Rewards', 'UnlockItems', 'UnlockServices', 'UnlockRegions', 'bAutoAccept'}
    compiled = []
    for raw in rows:
        row = dict(raw)
        old = previous.get(row['Name'], {})
        key = 'Quest.' + row['Name']
        for content, field, suffix in [('Title', 'TitleKey', '.Title'), ('AcceptLine', 'AcceptLineKey', '.Accept'),
                                       ('CompleteLine', 'CompleteLineKey', '.Complete'), ('Briefing', 'BriefingKey', '.Briefing'),
                                       ('RecordText', 'RecordTextKey', '.Record')]:
            if content in row:
                row[field] = key + suffix if row[content] else ''
                if row[content]:
                    strings[key + suffix] = row[content]
            elif field not in row:
                # An empty FName key exports as "None"; keep it empty instead of treating it as a string key.
                row[field] = '' if old.get(field) in (None, 'None') else old[field]
            if row.get(field) and row[field] not in strings:
                raise ValueError('%s: missing text key %s' % (row['Name'], row[field]))
        row.setdefault('Artwork', old.get('Artwork', ''))
        if row['Artwork'] and row['Artwork'] != 'None' and not unreal.EditorAssetLibrary.does_asset_exist(row['Artwork']):
            raise ValueError('%s: artwork does not exist' % row['Name'])
        if row['Artwork'] and row['Artwork'] != 'None':
            artwork = unreal.load_asset(row['Artwork'])
            if not isinstance(artwork, unreal.Texture2D):
                raise ValueError('%s: artwork must be a Texture2D' % row['Name'])
            row['Artwork'] = artwork.get_path_name()
        compiled.append({k: v for k, v in row.items() if k in allowed})
    cost_rows = sorted(read(PM / 'ResearchCost.csv'), key=lambda r: int(r['Level']))
    if [int(r['Level']) for r in cost_rows] != list(range(1, len(cost_rows) + 1)):
        raise ValueError('Research costs must cover consecutive levels')
    costs = [int(r['CoreCost']) for r in cost_rows]
    if not costs or any(c <= 0 for c in costs):
        raise ValueError('Research costs must be positive')
    research_rows = []
    for row in read(PM / 'Research.csv'):
        key = 'Research.' + row['Name']
        strings[key + '.Title'], strings[key + '.Unit'] = row['DisplayName'], row['Unit']
        research_rows.append(dict(Name=row['Name'], TitleKey=key + '.Title', UnitKey=key + '.Unit',
                                  bPercent=row['Mode'] == 'Percent', Values=[float(row['Value' + str(n)]) for n in range(1, len(costs) + 1)],
                                  Costs=costs, CostItemId=items['Core_Lesser']))
    for row in item_source:
        strings.setdefault('Item.' + row['ItemId'], row['DisplayName'])
    for struct, values in [('PDServiceQuestData', compiled), ('PDQuestTargetData', [dict(Name=k, **v) for k, v in targets.items()]),
                           ('PDServiceResearchData', research_rows), ('PDNPCData', npcs)]:
        transient = unreal.new_object(unreal.DataTable, outer=unreal.find_object(None, '/Engine/Transient'))
        row_struct = unreal.load_object(None, '/Script/PADO.' + struct)
        if not unreal.DataTableFunctionLibrary.fill_data_table_from_json_string(transient, json.dumps(values, ensure_ascii=False), row_struct):
            raise ValueError('Data preflight failed: ' + struct)
    if dry_run:
        return compiled
    output = io.StringIO(newline='')
    writer = csv.writer(output, lineterminator='\r\n')
    writer.writerow(['Key', 'SourceString'])
    writer.writerows(strings.items())
    STRINGS.write_bytes(output.getvalue().encode('utf-8'))
    table = unreal.load_asset('/Game/PADO/UI/Localization/ST_Service')
    if not table or not unreal.StringTableLibrary.import_table_from_csv_file(unreal.StringTableLibrary.get_table_id(table), str(STRINGS)):
        raise RuntimeError('Failed importing ST_Service')
    unreal.EditorAssetLibrary.save_loaded_asset(table, only_if_is_dirty=False)
    save_table('DT_ServiceQuests', 'PDServiceQuestData', compiled)
    save_table('DT_QuestTargets', 'PDQuestTargetData', [dict(Name=k, **v) for k, v in targets.items()])
    save_table('DT_ServiceResearch', 'PDServiceResearchData', research_rows)
    save_table('DT_NPCs', 'PDNPCData', npcs)
    unreal.log('ImportServiceProgress: %d quests, %d targets; saved progress unchanged' % (len(compiled), len(targets)))
    return compiled


if __name__ == '__main__':
    main()
