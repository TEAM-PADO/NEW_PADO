"""Project PM quest/research CSVs into NPC-owned tables; preserve unresolved item IDs as names.
Updates only DT_ServiceQuests, DT_ServiceResearch and ST_Service source/asset. No tags or PM edits.
"""
import csv
import io
import json
from pathlib import Path
import unreal

ROOT = Path(__file__).resolve().parent.parent
PM = ROOT / 'Plan' / '데이터'
STRINGS = ROOT / 'Scripts' / 'Localization' / 'ST_Service.csv'


def read(path):
    with path.open(encoding='utf-8-sig', newline='') as stream:
        return list(csv.DictReader(stream))


def save_table(name, struct_name, rows):
    folder = '/Game/PADO/NPC'
    path = folder + '/' + name
    table = unreal.load_asset(path) if unreal.EditorAssetLibrary.does_asset_exist(path) else None
    if not table:
        factory = unreal.DataTableFactory()
        factory.set_editor_property('struct', unreal.load_object(None, '/Script/PADO.' + struct_name))
        table = unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, folder, unreal.DataTable, factory)
    if not table or not unreal.DataTableFunctionLibrary.fill_data_table_from_json_string(table, json.dumps(rows, ensure_ascii=False)):
        raise RuntimeError('Failed importing ' + name)
    unreal.EditorAssetLibrary.save_loaded_asset(table, only_if_is_dirty=False)


item_rows = read(PM / 'Items.csv')
items = {row['Name']: row['ItemId'] for row in item_rows}
quests = read(PM / 'Quests.csv')
# The current runtime row has no event objectives or money rewards. Reject the
# expanded PM data before importing strings or tables, so empty Materials never
# turns an exploration/boss quest into an immediately claimable submission.
unsupported_quests = [row['Name'] for row in quests if
                      row.get('ObjectiveType', 'Submit') != 'Submit'
                      or int(row.get('RewardMoney') or 0) != 0
                      or row.get('GoalUnlockRegions')
                      or ':GoalCompleted' in row['Prerequisite']]
if unsupported_quests:
    raise RuntimeError(
        'Quest data requires event-objective, GoalCompleted, money-reward and goal-region-unlock '
        'runtime integration before import. No strings or tables were changed. Affected quests: '
        + ', '.join(unsupported_quests))
research = read(PM / 'Research.csv')
cost_rows = sorted(read(PM / 'ResearchCost.csv'), key=lambda row: int(row['Level']))
if [int(row['Level']) for row in cost_rows] != list(range(1, len(cost_rows) + 1)):
    raise RuntimeError('Research costs must cover consecutive levels')
costs = [int(row['CoreCost']) for row in cost_rows]
if not costs or any(cost <= 0 for cost in costs):
    raise RuntimeError('Research costs must be positive')
strings = {row['Key']: row['SourceString'] for row in read(STRINGS)}
for row in item_rows:
    strings['Item.' + row['ItemId']] = row['DisplayName']
titles = dict(zip(
    ['Quest_FirstAmmo', 'Quest_FirstCore', 'Quest_Shotgun', 'Quest_Rifle', 'Quest_Sniper',
     'Quest_ArmorT2', 'Quest_BackpackT2', 'Quest_ArmorT3', 'Quest_BackpackT3', 'Quest_Boss_CityHall'],
    ['첫 탄약', '첫 코어', '샷건', '라이플', '스나이퍼', '2단계 방어구', '2단계 가방', '3단계 방어구', '3단계 가방', '시청 보스']))


def item_list(value):
    result = []
    for token in filter(None, value.split(';')):
        name, count = token.rsplit(':', 1)
        count = int(count)
        if count <= 0:
            raise RuntimeError('Invalid item count: ' + token)
        result.append({'ItemId': items[name], 'Count': count})
    return result


def parse_prerequisites(owner, value, known_quests):
    """`A&B|C:Accepted` -> OR of AND groups. `A` = A:Completed; `&` binds before `|`.
    No parentheses, spaces or empty tokens. Unknown quest, bad state or self reference fails."""
    if not value:
        return []
    if any(char.isspace() or char in '()' for char in value):
        raise RuntimeError('%s: spaces/parentheses are not allowed in prerequisite "%s"' % (owner, value))
    groups = []
    for group in value.split('|'):
        requirements = []
        for token in group.split('&'):
            name, separator, state = token.partition(':')
            if not separator:
                state = 'Completed'
            if not name or state not in ('Completed', 'Accepted'):
                raise RuntimeError('%s: invalid prerequisite token "%s" in "%s"' % (owner, token, value))
            if name not in known_quests:
                raise RuntimeError('%s: unknown prerequisite quest "%s"' % (owner, name))
            if name == owner:
                raise RuntimeError('%s: quest cannot require itself' % owner)
            requirements.append({'QuestId': name, 'State': state})
        groups.append({'AllOf': requirements})
    return groups


def check_prerequisite_cycles(groups_by_quest):
    """Any reference (completed or accepted) counts as an edge; a cycle can never open."""
    visiting, done = set(), set()

    def visit(quest, path):
        if quest in done:
            return
        if quest in visiting:
            raise RuntimeError('Prerequisite cycle: ' + ' -> '.join(path[path.index(quest):] + [quest]))
        visiting.add(quest)
        for group in groups_by_quest.get(quest, []):
            for requirement in group['AllOf']:
                visit(requirement['QuestId'], path + [quest])
        visiting.discard(quest)
        done.add(quest)

    for quest in groups_by_quest:
        visit(quest, [])


quest_rows = []
known_quests = {row['Name'] for row in quests}
prerequisites_by_quest = {row['Name']: parse_prerequisites(row['Name'], row['Prerequisite'], known_quests) for row in quests}
check_prerequisite_cycles(prerequisites_by_quest)
for row in quests:
    key = 'Quest.' + row['Name']
    strings[key + '.Title'] = titles.get(row['Name'], row['Name'])
    strings[key + '.Accept'] = row['AcceptLine']
    strings[key + '.Complete'] = row['CompleteLine']
    unlock_items, services, regions = [], [], []
    for name in filter(None, row['Unlocks'].split(';')):
        if name in items:
            unlock_items.append(items[name])
        elif name == 'Research':
            services.append(name)
        elif name.startswith('Region_'):
            regions.append(name)
        else:
            raise RuntimeError('Unknown unlock: ' + name)
    quest_rows.append({
        'Name': row['Name'], 'NpcId': 'NPC_' + row['NPC'], 'TitleKey': key + '.Title',
        'AcceptLineKey': key + '.Accept', 'CompleteLineKey': key + '.Complete',
        'Prerequisites': prerequisites_by_quest[row['Name']], 'Materials': item_list(row['Materials']), 'Rewards': item_list(row['Rewards']),
        'UnlockItems': unlock_items, 'UnlockServices': services, 'UnlockRegions': regions,
        'bAutoAccept': row['AutoAccept'].lower() == 'true',
    })
research_rows = []
for row in research:
    key = 'Research.' + row['Name']
    strings[key + '.Title'] = row['DisplayName']
    strings[key + '.Unit'] = row['Unit']
    research_rows.append({'Name': row['Name'], 'TitleKey': key + '.Title', 'UnitKey': key + '.Unit',
                          'bPercent': row['Mode'] == 'Percent', 'Values': [float(row['Value' + str(level)]) for level in range(1, len(costs) + 1)],
                          'Costs': costs, 'CostItemId': items['Core_Lesser']})

output = io.StringIO(newline='')
writer = csv.writer(output, lineterminator='\r\n')
writer.writerow(['Key', 'SourceString'])
writer.writerows(strings.items())
STRINGS.write_bytes(output.getvalue().encode('utf-8'))
table = unreal.load_asset('/Game/PADO/UI/Localization/ST_Service')
if not table or not unreal.StringTableLibrary.import_table_from_csv_file(unreal.StringTableLibrary.get_table_id(table), str(STRINGS)):
    raise RuntimeError('Failed importing ST_Service')
unreal.EditorAssetLibrary.save_loaded_asset(table, only_if_is_dirty=False)
save_table('DT_ServiceQuests', 'PDServiceQuestData', quest_rows)
save_table('DT_ServiceResearch', 'PDServiceResearchData', research_rows)
unreal.log('ImportServiceProgress: %d quests, %d research definitions; PM/item definitions unchanged' % (len(quest_rows), len(research_rows)))
