"""Pure service quest conversion/validation. Never writes assets or saved player progress."""
import copy


def flag(value, default=False):
    if value in (None, ''):
        return default
    if isinstance(value, bool):
        return value
    if str(value).lower() not in ('true', 'false'):
        raise ValueError('Expected True/False: %r' % value)
    return str(value).lower() == 'true'


def parse_prerequisites(owner, value, known):
    if not value:
        return []
    if any(c.isspace() or c in '()' for c in value):
        raise ValueError('%s: invalid prerequisite %r' % (owner, value))
    groups = []
    for group in value.split('|'):
        requirements = []
        for token in group.split('&'):
            name, sep, state = token.partition(':')
            state = state if sep else 'Completed'
            if name not in known or name == owner or state not in ('Completed', 'Accepted', 'GoalCompleted'):
                raise ValueError('%s: invalid prerequisite %r' % (owner, token))
            requirements.append(dict(QuestId=name, State=state))
        groups.append(dict(AllOf=requirements))
    return groups


def check_cycles(edges, label):
    visiting, done = set(), set()
    def visit(node, path):
        if node in visiting:
            raise ValueError('%s cycle: %s' % (label, ' -> '.join(path + [node])))
        if node in done:
            return
        visiting.add(node)
        for other in edges.get(node, []):
            visit(other, path + [node])
        visiting.remove(node)
        done.add(node)
    for node in edges:
        visit(node, [])


def check_prerequisite_cycles(groups):
    check_cycles({q: [r['QuestId'] for g in gs for r in g['AllOf']] for q, gs in groups.items()}, 'Quest prerequisite')


def plan_rows(source, items, existing):
    """Opt-in planning projection; retains missing legacy IDs and existing content references."""
    known = set(existing) | {r['Name'] for r in source}
    output = copy.deepcopy(existing)
    def item_list(value):
        result = []
        for token in filter(None, value.split(';')):
            name, count = token.rsplit(':', 1)
            result.append(dict(ItemId=items[name], Count=int(count)))
        return result
    for raw in source:
        name = raw['Name']
        row = copy.deepcopy(output.get(name, {}))
        row.update(Name=name, NpcId='NPC_' + raw['NPC'], Title=raw.get('Title') or name,
                   AcceptLine=raw['AcceptLine'], CompleteLine=raw['CompleteLine'],
                   Prerequisites=parse_prerequisites(name, raw['Prerequisite'], known),
                   Materials=item_list(raw['Materials']), Rewards=item_list(raw['Rewards']),
                   RegionId=raw.get('RegionId', ''), DisplayOrder=int(raw.get('DisplayOrder') or 0),
                   bAutoAccept=flag(raw['AutoAccept']), RewardMoney=int(raw.get('RewardMoney') or 0),
                   GoalUnlockRegions=list(filter(None, raw.get('GoalUnlockRegions', '').split(';'))))
        row['UnlockItems'], row['UnlockServices'], row['UnlockRegions'] = [], [], []
        for value in filter(None, raw['Unlocks'].split(';')):
            if value in items:
                row['UnlockItems'].append(items[value])
            elif value == 'Research':
                row['UnlockServices'].append(value)
            elif value.startswith('Region_') or value == 'FantasyWorld':
                row['UnlockRegions'].append(value)
            else:
                raise ValueError('%s: unknown unlock %s' % (name, value))
        kind = raw.get('ObjectiveType') or 'Submit'
        if kind not in ('Submit', 'Visit', 'Kill', 'KillBoss', 'Extract', 'VisitAndExtract'):
            raise ValueError('%s: unsupported objective %s' % (name, kind))
        goals = []
        if kind != 'Submit':
            for group in filter(None, raw.get('ObjectiveTargets', '').split(';')):
                targets = sorted(group.split('|'))
                goal_type = 'Visit' if kind == 'VisitAndExtract' else 'Kill' if kind == 'KillBoss' else kind
                goals.append(dict(Id=goal_type + '__' + '__or__'.join(targets), Type=goal_type, Targets=targets,
                                  Count=int(raw.get('ObjectiveCount') or 1), RequiresObjectives=[],
                                  bSameRaid=flag(raw.get('SameRaid')), bPersistOnFailure=flag(raw.get('PersistOnFailure'), True),
                                  bAllowPriorCompletion=flag(raw.get('AllowPriorCompletion'))))
            if kind == 'VisitAndExtract':
                goals.append(dict(Id='Extract__' + row['RegionId'], Type='Extract', Targets=[row['RegionId']], Count=1,
                                  RequiresObjectives=[g['Id'] for g in goals], bSameRaid=flag(raw.get('SameRaid')),
                                  bPersistOnFailure=flag(raw.get('PersistOnFailure'), True), bAllowPriorCompletion=False))
            if not goals:
                raise ValueError('%s: event quest has no objective' % name)
        row['Objectives'] = goals
        output[name] = row
    return list(output.values())


def validate(rows, targets, npc_ids, region_ids, item_ids):
    def unique(values, context):
        if any(not v or len(v) > 128 for v in values) or len(values) != len(set(values)):
            raise ValueError('%s: empty/duplicate/oversized ID' % context)
    ids = [r['Name'] for r in rows]
    unique(ids, 'Quests')
    prerequisites = {}
    for row in rows:
        name = row['Name']
        allowed = {'Name', 'NpcId', 'Title', 'AcceptLine', 'CompleteLine', 'Briefing', 'RecordText',
                   'TitleKey', 'AcceptLineKey', 'CompleteLineKey', 'BriefingKey', 'RecordTextKey', 'Artwork',
                   'RegionId', 'DisplayOrder', 'Objectives', 'RewardMoney', 'GoalUnlockRegions', 'Prerequisites',
                   'Materials', 'AcceptItems', 'Rewards', 'UnlockItems', 'UnlockServices', 'UnlockRegions', 'bAutoAccept'}
        if set(row) - allowed:
            raise ValueError('%s: unsupported fields %s' % (name, sorted(set(row) - allowed)))
        if type(row.get('bAutoAccept', False)) is not bool or type(row.get('DisplayOrder', 0)) is not int:
            raise ValueError('%s: auto-accept/order have invalid types' % name)
        if row['NpcId'] not in npc_ids or (row.get('RegionId') and row['RegionId'] not in region_ids):
            raise ValueError('%s: unknown NPC/region' % name)
        money = row.get('RewardMoney', 0)
        if type(money) is not int or not 0 <= money <= 2**63 - 1:
            raise ValueError('%s: invalid money reward' % name)
        if row.get('AcceptItems') and row.get('bAutoAccept'):
            raise ValueError('%s: acceptance items require manual acceptance' % name)
        for field in ('Materials', 'AcceptItems', 'Rewards'):
            values = row.get(field, [])
            if any(set(v) - {'ItemId', 'Count'} for v in values):
                raise ValueError('%s: unsupported %s fields' % (name, field))
            unique([v['ItemId'] for v in values], name + '/' + field)
            if any(v['ItemId'] not in item_ids or type(v['Count']) is not int or not 1 <= v['Count'] <= 1000000 for v in values):
                raise ValueError('%s: invalid %s' % (name, field))
        if any(i not in item_ids for i in row.get('UnlockItems', [])):
            raise ValueError('%s: unknown item unlock' % name)
        if any(r not in region_ids for r in row.get('UnlockRegions', []) + row.get('GoalUnlockRegions', [])):
            raise ValueError('%s: unknown region unlock' % name)
        if any(s != 'Research' for s in row.get('UnlockServices', [])):
            raise ValueError('%s: unsupported service unlock' % name)
        groups = row.get('Prerequisites', [])
        for group in groups:
            if set(group) - {'AllOf'}:
                raise ValueError('%s: unsupported prerequisite group fields' % name)
            if not group.get('AllOf'):
                raise ValueError('%s: empty prerequisite group' % name)
            for req in group['AllOf']:
                if set(req) - {'QuestId', 'State'}:
                    raise ValueError('%s: unsupported prerequisite fields' % name)
                if req['QuestId'] not in ids or req['QuestId'] == name or req['State'] not in ('Accepted', 'Completed', 'GoalCompleted'):
                    raise ValueError('%s: invalid prerequisite %s' % (name, req))
        prerequisites[name] = groups
        goals = row.get('Objectives', [])
        unique([g['Id'] for g in goals], name + '/Objectives')
        by_id = {g['Id']: g for g in goals}
        for goal in goals:
            context = name + '/' + goal['Id']
            if set(goal) - {'Id', 'Type', 'Targets', 'Count', 'Description', 'RequiresObjectives',
                            'bSameRaid', 'bPersistOnFailure', 'bAllowPriorCompletion'}:
                raise ValueError('%s: unsupported objective fields' % context)
            if goal['Type'] not in ('Visit', 'Kill', 'Extract', 'Interact') or type(goal['Count']) is not int or not 1 <= goal['Count'] <= 1000000:
                raise ValueError('%s: unsupported type/count' % context)
            if any(type(goal.get(f, False if f != 'bPersistOnFailure' else True)) is not bool for f in ('bSameRaid', 'bPersistOnFailure', 'bAllowPriorCompletion')):
                raise ValueError('%s: policy fields must be boolean' % context)
            values = goal.get('Targets', [])
            unique(values, context + '/Targets')
            if not values or any(v not in targets or targets[v]['Type'] != goal['Type'] for v in values):
                raise ValueError('%s: unknown/mismatched target %s' % (context, values))
            if goal['Type'] in ('Visit', 'Interact') and goal['Count'] > len(values):
                raise ValueError('%s: distinct count exceeds target IDs' % context)
            if goal['Type'] == 'Extract' and goal.get('bSameRaid') and goal['Count'] != 1:
                raise ValueError('%s: one raid has one extraction' % context)
            required = goal.get('RequiresObjectives', [])
            unique(required, context + '/RequiresObjectives')
            if any(g not in by_id or g == goal['Id'] for g in required):
                raise ValueError('%s: unknown/self objective dependency' % context)
            if goal.get('bAllowPriorCompletion') and (goal.get('bSameRaid') or required or not goal.get('bPersistOnFailure', True)):
                raise ValueError('%s: prior history conflicts with order/raid/failure policy' % context)
            if goal.get('bSameRaid') and any(not by_id[g].get('bSameRaid') for g in required):
                raise ValueError('%s: dependency must also use the same raid' % context)
        check_cycles({g['Id']: g.get('RequiresObjectives', []) for g in goals}, name + '/Objectives')
    check_prerequisite_cycles(prerequisites)
