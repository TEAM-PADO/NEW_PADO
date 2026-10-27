"""Author the player's common body compositor through Narsha's Editor API.

Run prepare(backup_dir), then apply(backup_dir) in the Editor through MCP.
Requires a live AnimGraph snapshot and package backups in backup_dir.
Animation selection/state machines remain authored in the original AnimBP.
"""

import json
import re
import uuid
from pathlib import Path

import unreal

ASSET = '/Game/PADO/Player/ABP_PADOPlayer'
GRAPH = 'AnimGraph'
PREFIX = 'PDLayer_'
ARMS = 'LayerSetup=((BranchFilters=((BoneName="clavicle_r",BlendDepth=3),(BoneName="clavicle_l",BlendDepth=3))))'
UPPER = 'LayerSetup=((BranchFilters=((BoneName="spine_03",BlendDepth=3))))'
# Aim spreads the stand-up over the whole spine with a skeleton blend mask (created by ConfigureUpperBlendCompare.py,
# tuned in the Skeleton Editor). An empty LayerSetup entry keeps one layer for the single blend pose.
AIM = ('BlendMode=BlendMask,BlendMasks=("/Script/Engine.BlendProfile\'/Game/PADO/GASP/Characters/UEFN_Mannequin/'
       'Meshes/SK_UEFN_Mannequin.SK_UEFN_Mannequin:PD_AimUpperSpread\'"),LayerSetup=(())')
AIM_COMMENT = '02 Aim: PD_AimUpperSpread mask (spine ramp), head and arms in mesh space'


def layer_node(scope, base_curves=False):
    extra = ',CurveBlendOption=UseBasePose' if base_curves else ''
    return '(' + scope + ',bMeshSpaceRotationBlend=True,bBlendRootMotionBasedOnRootBone=True' + extra + ')'


def checked(result):
    data = json.loads(result)
    if not data.get('success'):
        raise RuntimeError(json.dumps(data, ensure_ascii=False))
    return data


def blocks(text):
    text = text.replace('\r', '')
    return {m.group(1): m.group(0) for m in re.finditer(
        r'(?ms)^Begin Object Class=\S+ Name="([^"]+)"[^\n]*\n.*?^End Object\n?', text)}


def property_line(text, name, value):
    line = '   ' + name + '=' + value
    pattern = r'(?m)^   ' + re.escape(name) + r'=.*$'
    if re.search(pattern, text):
        return re.sub(pattern, lambda _: line, text)
    # UObject's custom pin importer can consume later lines. Standard properties
    # must precede CustomProperties, even when the template omitted a default.
    insertion = re.search(r'(?m)^   CustomProperties Pin ', text)
    offset = insertion.start() if insertion else text.rfind('\nEnd Object') + 1
    return text[:offset] + line + '\n' + text[offset:]


def pins(text):
    result = {}
    for line in re.findall(r'(?m)^   CustomProperties Pin .*$', text):
        name = re.search(r'PinName="([^"]+)"', line).group(1)
        result[name] = re.search(r'PinId=([A-Fa-f0-9]+)', line).group(1)
    return result


def prepare(backup_dir):
    folder = Path(backup_dir)
    before = json.loads((folder / 'AnimGraph.json').read_text(encoding='utf-8'))
    old = blocks(before['t3d_text'])
    assert not any(n.startswith(PREFIX) for n in old), 'Body compositor already exists.'
    assert before['node_count'] == 48, 'Review the current graph before authoring.'
    assert 'clavicle_r' in old['AnimGraphNode_LayeredBoneBlend_1']
    created = {}

    def clone(template, name, x, y, comment):
        source = old[template]
        text = source.replace(template, name)
        text = re.sub(r'LinkedTo=\([^)]*\),?', '', text)
        text = re.sub(r'(?m)^      PropertyBindings=.*$', '      PropertyBindings=()', text)
        text = re.sub(r'(?m)^   (?:ErrorMsg|ErrorType|bHasCompilerMessage)=.*\n?', '', text)
        text = re.sub(r'PinId=[A-Fa-f0-9]+', lambda _: 'PinId=' + uuid.uuid4().hex.upper(), text)
        text = property_line(text, 'NodeGuid', uuid.uuid4().hex.upper())
        text = property_line(text, 'NodePosX', str(x))
        text = property_line(text, 'NodePosY', str(y))
        text = property_line(text, 'NodeComment', json.dumps(comment))
        text = property_line(text, 'bCommentBubbleVisible', 'True')
        created[name] = text
        return name

    def cache(name, label, x, y):
        clone('AnimGraphNode_SaveCachedPose_0', name, x, y, label)
        created[name] = property_line(created[name], 'Node', '(CachePoseName=' + json.dumps(label) + ')')
        created[name] = property_line(created[name], 'CacheName', json.dumps(label))
        return name

    def use(name, saved, x, y):
        clone('AnimGraphNode_UseCachedPose_0', name, x, y, '')
        ref = '"/Script/AnimGraph.AnimGraphNode_SaveCachedPose\'' + saved + '\'"'
        # Existing caches require a fully qualified reference across the paste boundary.
        if not saved.startswith(PREFIX):
            ref = '"/Script/AnimGraph.AnimGraphNode_SaveCachedPose\'' + ASSET + '.ABP_PADOPlayer:AnimGraph.' + saved + '\'"'
        created[name] = property_line(created[name], 'SaveCachedPoseNode', ref)
        return name

    def blend(name, scope, x, y, comment, base_curves=False):
        clone('AnimGraphNode_LayeredBoneBlend_1', name, x, y, comment)
        created[name] = property_line(created[name], 'Node', layer_node(scope, base_curves))
        return name

    # Each stage caches its result before the base/slot branches share it.
    cache('PDLayer_CacheHold', 'PD Arms Hold', 650, -2800)
    use('PDLayer_UseHoldBase', 'PDLayer_CacheHold', 900, -2800)
    use('PDLayer_UseHoldAim', 'PDLayer_CacheHold', 900, -2530)
    use('PDLayer_UseWeaponAim', 'AnimGraphNode_SaveCachedPose_2', 900, -2330)
    blend('PDLayer_AimUpper', AIM, 1200, -2530, AIM_COMMENT, True)
    clone('AnimGraphNode_TwoWayBlend_2', 'PDLayer_AimBlend', 1550, -2800,
          'TPSAimWeight: profile strength; full-body suppression; smooth in/out')
    created['PDLayer_AimBlend'] = property_line(created['PDLayer_AimBlend'], 'BlendNode',
        '(AlphaInputType=Float,bAlwaysUpdateChildren=True,AlphaScaleBiasClamp=(bClampResult=True,'
        'bInterpResult=True,ClampMin=0.0,ClampMax=1.0,InterpSpeedIncreasing=10.0,InterpSpeedDecreasing=10.0))')
    aim_guid, aim_pin = uuid.uuid4().hex.upper(), uuid.uuid4().hex.upper()
    created['PDLayer_AimWeight'] = (
        'Begin Object Class=/Script/BlueprintGraph.K2Node_VariableGet Name="PDLayer_AimWeight"\n'
        '   VariableReference=(MemberName="TPSAimWeight",bSelfContext=True)\n'
        '   NodePosX=1200\n   NodePosY=-2100\n   NodeGuid=' + aim_guid + '\n'
        '   CustomProperties Pin (PinId=' + aim_pin + ',PinName="TPSAimWeight",Direction="EGPD_Output",'
        'PinType.PinCategory="real",PinType.PinSubCategory="float",'
        'PersistentGuid=00000000000000000000000000000000,bHidden=False,)\nEnd Object\n')
    cache('PDLayer_CacheAim', 'PD Weapon With Aim', 1900, -2800)
    use('PDLayer_UseAimBase', 'PDLayer_CacheAim', 2150, -2800)
    use('PDLayer_UseAimArms', 'PDLayer_CacheAim', 2150, -2500)
    clone('AnimGraphNode_Slot_1', 'PDLayer_ArmsSlot', 2450, -2500, '03 Arms: arm-only action montages')
    created['PDLayer_ArmsSlot'] = property_line(created['PDLayer_ArmsSlot'], 'Node',
        '(SlotName="Arms",bAlwaysUpdateSourcePose=True)')
    blend('PDLayer_ArmsAction', ARMS, 2750, -2800, '03 Arms action; retain aimed torso')
    cache('PDLayer_CacheArms', 'PD Arms Action Result', 3100, -2800)
    use('PDLayer_UseArmsBase', 'PDLayer_CacheArms', 3350, -2800)
    use('PDLayer_UseArmsUpper', 'PDLayer_CacheArms', 3350, -2500)
    blend('PDLayer_UpperAction', UPPER, 3950, -2800, '04 TPSUpperBody: reload / throw; spine, head and arms')
    cache('PDLayer_CacheUpper', 'PD Upper Action Result', 4300, -2800)
    use('PDLayer_UseUpperBase', 'PDLayer_CacheUpper', 4550, -2800)
    use('PDLayer_UseUpperPulse', 'PDLayer_CacheUpper', 4550, -2500)
    blend('PDLayer_PulseAction', ARMS, 5150, -2800, '05 TPSPulse: arm-only pulse; full-body overrides follow')

    edges = [
        ('PDLayer_UseHoldBase', 'Pose', 'PDLayer_AimBlend', 'A'),
        ('PDLayer_UseHoldAim', 'Pose', 'PDLayer_AimUpper', 'BasePose'),
        ('PDLayer_UseWeaponAim', 'Pose', 'PDLayer_AimUpper', 'BlendPoses_0'),
        ('PDLayer_AimUpper', 'Pose', 'PDLayer_AimBlend', 'B'),
        ('PDLayer_AimWeight', 'TPSAimWeight', 'PDLayer_AimBlend', 'Alpha'),
        ('PDLayer_AimBlend', 'Pose', 'PDLayer_CacheAim', 'Pose'),
        ('PDLayer_UseAimBase', 'Pose', 'PDLayer_ArmsAction', 'BasePose'),
        ('PDLayer_UseAimArms', 'Pose', 'PDLayer_ArmsSlot', 'Source'),
        ('PDLayer_ArmsSlot', 'Pose', 'PDLayer_ArmsAction', 'BlendPoses_0'),
        ('PDLayer_ArmsAction', 'Pose', 'PDLayer_CacheArms', 'Pose'),
        ('PDLayer_UseArmsBase', 'Pose', 'PDLayer_UpperAction', 'BasePose'),
        ('PDLayer_UpperAction', 'Pose', 'PDLayer_CacheUpper', 'Pose'),
        ('PDLayer_UseUpperBase', 'Pose', 'PDLayer_PulseAction', 'BasePose'),
    ]
    links = {}
    for source, out_pin, target, in_pin in edges:
        source_id, target_id = pins(created[source])[out_pin], pins(created[target])[in_pin]
        links.setdefault((source, out_pin), []).append((target, target_id))
        links.setdefault((target, in_pin), []).append((source, source_id))
    for name, text in list(created.items()):
        def wire(match):
            line = match.group(0)
            pin_name = re.search(r'PinName="([^"]+)"', line).group(1)
            connected = links.get((name, pin_name), [])
            if connected:
                link_text = 'LinkedTo=(' + ''.join(n + ' ' + p + ',' for n, p in connected) + '),'
                line = line.replace('PersistentGuid=', link_text + 'PersistentGuid=')
            return line
        created[name] = re.sub(r'(?m)^   CustomProperties Pin .*$', wire, text)
    draft = ''.join(created.values())
    assert len(blocks(draft)) == 20
    (folder / 'NewBodyLayers.t3d').write_text(draft, encoding='utf-8')
    (folder / 'LayerPlan.json').write_text(json.dumps({
        'new_nodes': list(created), 'internal_edges': edges,
        'scopes': {'Arms': ['clavicle_l', 'clavicle_r'], 'Aim': 'PD_AimUpperSpread', 'UpperBody': ['spine_03']},
        'aim_input': 'TPSAimWeight', 'interpolation_speed': 10.0,
        'slots': {'Arms': 'arms', 'TPSUpperBody': 'upper_body', 'TPSPulse': 'arms', 'TPSFullBody': 'full_body'},
    }, indent=2), encoding='utf-8')
    print(json.dumps({'prepared': True, 'new_nodes': len(created), 'folder': str(folder)}))


def apply(backup_dir):
    folder = Path(backup_dir)
    current = checked(unreal.CURemoteLibrary.export_blueprint_nodes_to_text(ASSET, GRAPH))
    baseline = json.loads((folder / 'AnimGraph.json').read_text(encoding='utf-8'))
    assert current['t3d_text'] == baseline['t3d_text'], 'Graph changed since backup; preserve new user edits.'
    draft = (folder / 'NewBodyLayers.t3d').read_text(encoding='utf-8')
    result = checked(unreal.CURemoteLibrary.import_blueprint_nodes_from_text(ASSET, GRAPH, draft))
    assert result['imported_node_count'] == 20, result
    nodes = {n['node_name']: n['node_guid'] for n in result['imported_nodes']}
    old = json.loads((folder / 'GraphData.json').read_text(encoding='utf-8'))
    nodes.update({n['node_name']: n['node_guid'] for n in old['nodes']})
    external = [
        ('AnimGraphNode_UseCachedPose_2', 'Pose', 'AnimGraphNode_LayeredBoneBlend_1', 'BlendPoses_0'),
        ('AnimGraphNode_LayeredBoneBlend_1', 'Pose', 'PDLayer_CacheHold', 'Pose'),
        ('PDLayer_UseArmsUpper', 'Pose', 'AnimGraphNode_Slot_1', 'Source'),
        ('AnimGraphNode_Slot_1', 'Pose', 'PDLayer_UpperAction', 'BlendPoses_0'),
        ('PDLayer_UseUpperPulse', 'Pose', 'AnimGraphNode_Slot_2', 'Source'),
        ('AnimGraphNode_Slot_2', 'Pose', 'PDLayer_PulseAction', 'BlendPoses_0'),
        ('PDLayer_PulseAction', 'Pose', 'AnimGraphNode_SaveCachedPose_4', 'Pose'),
    ]
    for source, out_pin, target, in_pin in external:
        checked(unreal.CURemoteLibrary.connect_pins_by_name(ASSET, nodes[source], out_pin, nodes[target], in_pin))
    presentation = {
        'AnimGraphNode_UseCachedPose_0': (0, -2800),
        'AnimGraphNode_UseCachedPose_2': (0, -2500),
        'AnimGraphNode_LayeredBoneBlend_1': (300, -2800),
        'AnimGraphNode_Slot_1': (3650, -2500),
        'AnimGraphNode_Slot_2': (4850, -2500),
        'AnimGraphNode_SaveCachedPose_4': (5500, -2800),
    }
    for name, (x, y) in presentation.items():
        for prop, value in [('NodePosX', str(x)), ('NodePosY', str(y))]:
            checked(unreal.CURemoteLibrary.set_blueprint_node_property(ASSET, nodes[name], prop, value))
    checked(unreal.CURemoteLibrary.set_blueprint_node_property(ASSET, nodes['AnimGraphNode_LayeredBoneBlend_1'],
        'NodeComment', '01 Hold: arms only; locomotion owns the spine and head'))
    checked(unreal.CURemoteLibrary.set_blueprint_node_property(ASSET, nodes['AnimGraphNode_LayeredBoneBlend_1'],
        'bCommentBubbleVisible', 'True'))
    # Clipboard templates can predate UE's binding subobjects or retain a binding on a wired pin.
    unreal.TPSPortAnimationLibrary.repair_animation_node_bindings(unreal.load_asset(ASSET))
    # This is the only explicit compile; the Narsha import helper also compiles once internally.
    compile_result = checked(unreal.CURemoteLibrary.compile_blueprint(ASSET))
    bp = unreal.load_asset(ASSET)
    assert unreal.EditorAssetLibrary.save_loaded_asset(bp, only_if_is_dirty=False)
    assert unreal.EditorAssetLibrary.save_loaded_asset(bp.get_editor_property('target_skeleton'), only_if_is_dirty=True)
    (folder / 'CompileResult.json').write_text(json.dumps(compile_result, indent=2), encoding='utf-8')
    (folder / 'ExternalEdges.json').write_text(json.dumps(external, indent=2), encoding='utf-8')
    print(json.dumps({'applied': True, 'new_nodes': 20, 'external_connections': len(external), 'compile': compile_result}))


def verify(backup_dir):
    """Read authored topology and defaults without recompiling or starting PIE."""
    folder = Path(backup_dir)
    before = blocks(json.loads((folder / 'AnimGraph.json').read_text(encoding='utf-8'))['t3d_text'])
    exported = checked(unreal.CURemoteLibrary.export_blueprint_nodes_to_text(ASSET, GRAPH))
    after = blocks(exported['t3d_text'])
    plan = json.loads((folder / 'LayerPlan.json').read_text(encoding='utf-8'))
    assert exported['node_count'] == 68, exported['node_count']
    assert set(after) == set(before) | set(plan['new_nodes'])

    def pin_links(name, pin):
        for line in re.findall(r'(?m)^   CustomProperties Pin .*$', after[name]):
            if re.search(r'PinName="' + re.escape(pin) + r'"', line):
                match = re.search(r'LinkedTo=\(([^)]*)\)', line)
                return re.findall(r'(\w+) [A-Fa-f0-9]+', match.group(1)) if match else []
        raise AssertionError((name, pin, 'missing pin'))

    edges = plan['internal_edges'] + json.loads((folder / 'ExternalEdges.json').read_text(encoding='utf-8'))
    for source, out_pin, target, in_pin in edges:
        assert target in pin_links(source, out_pin), (source, out_pin, target)
        assert source in pin_links(target, in_pin), (target, in_pin, source)
    assert pin_links('AnimGraphNode_LayeredBoneBlend_1', 'BlendPoses_0') == ['AnimGraphNode_UseCachedPose_2']
    assert pin_links('AnimGraphNode_Slot_1', 'Source') == ['PDLayer_UseArmsUpper']
    assert pin_links('AnimGraphNode_Slot_2', 'Source') == ['PDLayer_UseUpperPulse']
    assert pin_links('AnimGraphNode_SaveCachedPose_4', 'Pose') == ['PDLayer_PulseAction']
    assert 'BoneName="spine_03"' in after['PDLayer_UpperAction']
    assert 'BoneName="clavicle' not in after['PDLayer_UpperAction']
    aim = ''.join(re.findall(r'(?m)^   Node=.*$', after['PDLayer_AimUpper']))
    assert 'BlendMode=BlendMask' in aim and ':PD_AimUpperSpread' in aim and 'bMeshSpaceRotationBlend=True' in aim
    for name in ['AnimGraphNode_LayeredBoneBlend_1', 'PDLayer_ArmsAction', 'PDLayer_PulseAction']:
        assert all('BoneName="' + b + '"' in after[name] for b in ['clavicle_l', 'clavicle_r'])
        assert 'BoneName="spine_03"' not in after[name]
    assert 'bInterpResult=True' in after['PDLayer_AimBlend']
    blend_node = unreal.load_object(None, ASSET + '.ABP_PADOPlayer:AnimGraph.PDLayer_AimBlend')
    clamp = blend_node.get_editor_property('blend_node').get_editor_property('alpha_scale_bias_clamp')
    assert clamp.get_editor_property('interp_result')
    assert clamp.get_editor_property('interp_speed_increasing') == 10.0
    assert clamp.get_editor_property('interp_speed_decreasing') == 10.0
    assert 'MemberName="TPSAimWeight"' in after['PDLayer_AimWeight']
    assert 'SlotName="Arms"' in after['PDLayer_ArmsSlot']
    assert 'SlotName="TPSUpperBody"' in after['AnimGraphNode_Slot_1']
    assert 'SlotName="TPSPulse"' in after['AnimGraphNode_Slot_2']
    assert 'SlotName="TPSFullBody"' in after['AnimGraphNode_Slot_3']
    caches = {
        'PDLayer_UseHoldBase': 'PDLayer_CacheHold', 'PDLayer_UseHoldAim': 'PDLayer_CacheHold',
        'PDLayer_UseWeaponAim': 'AnimGraphNode_SaveCachedPose_2',
        'PDLayer_UseAimBase': 'PDLayer_CacheAim', 'PDLayer_UseAimArms': 'PDLayer_CacheAim',
        'PDLayer_UseArmsBase': 'PDLayer_CacheArms', 'PDLayer_UseArmsUpper': 'PDLayer_CacheArms',
        'PDLayer_UseUpperBase': 'PDLayer_CacheUpper', 'PDLayer_UseUpperPulse': 'PDLayer_CacheUpper',
    }
    for name, target in caches.items():
        reference = re.search(r'(?m)^   SaveCachedPoseNode=(.*)$', after[name]).group(1)
        assert target in reference, (name, target, reference)
    # Preserve animation selection and transition logic, including nested state graphs.
    preserved = [name for name in before if name.startswith('AnimGraphNode_StateMachine_')]
    semantic = r'(?m)^\s*(?:Node=|VariableReference=|FunctionReference=|BoundGraph=|bAutomaticRuleBasedOnSequencePlayerInState=|CrossfadeDuration=|PriorityOrder=|CustomProperties Pin ).*$'

    def normalized_semantics(text):
        result = []
        for line in re.findall(semantic, text):
            # ReconstructNode refreshes localized labels and unconnected pin GUIDs.
            # Preserve actual pin types, defaults, directions and every link in the comparison.
            line = re.sub(r'PinId=[A-Fa-f0-9]+,', '', line)
            line = re.sub(r'PinFriendlyName=(?:NSLOCTEXT\([^)]*\)|INVTEXT\([^)]*\)),', '', line)
            result.append(line.strip())
        return result

    for name in preserved:
        assert normalized_semantics(before[name]) == normalized_semantics(after[name]), ('State graph changed', name)
    for name in ['AnimGraphNode_Slot_0', 'AnimGraphNode_Slot_3', 'AnimGraphNode_FootPlacement_0', 'AnimGraphNode_LegIK_1']:
        assert normalized_semantics(before[name]) == normalized_semantics(after[name]), ('Final stage changed', name)
    report = {'success': True, 'node_count': exported['node_count'], 'new_nodes': len(plan['new_nodes']),
              'connections_verified': len(edges), 'state_machines_preserved': len(preserved),
              'cache_references_verified': len(caches), 'aim_input': 'TPSAimWeight',
              'compile': json.loads((folder / 'CompileResult.json').read_text(encoding='utf-8')),
              'verification': 'Editor topology, masks, native property binding, cache references and preserved state logic; no PIE'}
    (folder / 'AfterAnimGraph.json').write_text(json.dumps(exported, ensure_ascii=False, indent=2), encoding='utf-8')
    (folder / 'Validation.json').write_text(json.dumps(report, indent=2), encoding='utf-8')
    print(json.dumps(report))
    return report
