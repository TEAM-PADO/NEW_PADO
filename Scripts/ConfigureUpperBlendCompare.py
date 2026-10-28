"""Author an aim upper-body comparison in ABP_PADOPlayer through Narsha's Editor API.

PDCompareUpperMode picks what feeds PDLayer_AimBlend.B while aiming. Set it in PIE with
`ke * PDCompare_SetUpperMode <n>`:
  0 = PDLayer_AimUpper as authored
  1 = mesh-space override spread over the spine (blend mask PD_AimUpperSpread)
  2 = mesh-space additive of the aim pose over the GASP stand idle, applied to the locomotion cache before the
      arms-hold layer, upper body only (blend mask PD_UpperBody)
  3 = the same additive on the spine only (PD_UpperSpine), then the aim pose's arms, neck and head in mesh space
      (PD_AimArmsHead)
Run apply(backup_dir), then verify(backup_dir), in the Editor. remove(backup_dir) deletes the PDCompare_* nodes and
restores AimUpper -> AimBlend.B; the skeleton masks stay, and the PDCompareUpperMode variable is deleted by hand.
"""

import json
import re
import uuid
from pathlib import Path

import unreal

from ConfigurePlayerBodyLayers import blocks, checked, pins, property_line

ASSET = '/Game/PADO/Player/ABP_PADOPlayer'
SKELETON = '/Game/PADO/GASP/Characters/UEFN_Mannequin/Meshes/SK_UEFN_Mannequin'
NEUTRAL = '/Game/PADO/GASP/Characters/UEFN_Mannequin/Animations/Idle/M_Neutral_Stand_Idle_Loop'
PREFIX = 'PDCompare_'
MODE = 'PDCompareUpperMode'
EVENT = 'PDCompare_SetUpperMode'
AIM_UPPER, AIM_BLEND = 'PDLayer_AimUpper', 'PDLayer_AimBlend'
HOLD_CACHE, AIM_CACHE = 'PDLayer_CacheHold', 'AnimGraphNode_SaveCachedPose_2'
# The additive delta is measured from unarmed locomotion (GASP stand idle), so it goes on "TPS Locomotion With Weapon
# Pose". PD Arms Hold already carries the aim pose's arms, and adding the delta there rotates the arms twice.
LOCOMOTION_CACHE = 'AnimGraphNode_SaveCachedPose_0'
# Modes 2 and 3 share locomotion + aim delta; a pose output feeds only one input, so it is cached once.
DELTA_CACHE, DELTA_CACHE_NAME = PREFIX + 'CacheDelta', 'PDCompare Loco With Aim Delta'
SPINE = ('spine_01', 'spine_02', 'spine_03', 'spine_04', 'spine_05')
ARMS_HEAD = ('neck_01', 'head', 'clavicle_l', 'clavicle_r', 'hand_l', 'hand_r')
LOWER = ('pelvis', 'thigh_l', 'thigh_r')
# Each entry weights its bone and every descendant; deeper entries override (UPDAnimationAuthoringLibrary::SetBlendMask).
MASKS = {
    'PD_AimUpperSpread': {'spine_01': 0.2, 'spine_02': 0.4, 'spine_03': 0.6, 'spine_04': 0.8, 'spine_05': 1.0},
    'PD_UpperBody': {'spine_01': 1.0},
    # Mode 3 splits PD_UpperBody at spine_05's children: the spine takes the additive, the arms and head the aim pose.
    'PD_UpperSpine': {'spine_01': 1.0, 'neck_01': 0.0, 'clavicle_l': 0.0, 'clavicle_r': 0.0},
    'PD_AimArmsHead': {'neck_01': 1.0, 'clavicle_l': 1.0, 'clavicle_r': 1.0},
}
# Bones each mask must carry at full weight, and bones it must leave to the base pose.
MASK_BONES = {
    'PD_AimUpperSpread': (ARMS_HEAD, LOWER),
    'PD_UpperBody': (SPINE + ARMS_HEAD, LOWER),
    'PD_UpperSpine': (SPINE, LOWER + ARMS_HEAD),
    'PD_AimArmsHead': (ARMS_HEAD, LOWER + SPINE),
}
ANIM_EDGES = [
    ('UseHoldSpread', 'Pose', 'Spread', 'BasePose'),
    ('UseAimSpread', 'Pose', 'Spread', 'BlendPoses_0'),
    ('Neutral', 'Pose', 'MakeAdditive', 'Base'),
    ('UseAimAdd', 'Pose', 'MakeAdditive', 'Additive'),
    ('UseLocoAdd', 'Pose', 'ApplyAdditive', 'Base'),
    ('MakeAdditive', 'Pose', 'ApplyAdditive', 'Additive'),
    ('ApplyAdditive', 'Pose', 'CacheDelta', 'Pose'),
    ('UseLocoMask', 'Pose', 'Additive', 'BasePose'),
    ('UseDeltaUpper', 'Pose', 'Additive', 'BlendPoses_0'),
    ('UseLocoSpine', 'Pose', 'SpineAdditive', 'BasePose'),
    ('UseDeltaSpine', 'Pose', 'SpineAdditive', 'BlendPoses_0'),
    ('SpineAdditive', 'Pose', 'ArmsHead', 'BasePose'),
    ('UseAimArms', 'Pose', 'ArmsHead', 'BlendPoses_0'),
    ('Spread', 'Pose', 'Mode', 'BlendPose_1'),
    ('Additive', 'Pose', 'Mode', 'BlendPose_2'),
    ('ArmsHead', 'Pose', 'Mode', 'BlendPose_3'),
    ('ModeGet', MODE, 'Mode', 'ActiveChildIndex'),
]
CACHE_USES = {'UseHoldSpread': HOLD_CACHE, 'UseAimSpread': AIM_CACHE, 'UseAimAdd': AIM_CACHE,
              'UseLocoAdd': LOCOMOTION_CACHE, 'UseLocoMask': LOCOMOTION_CACHE, 'UseDeltaUpper': DELTA_CACHE,
              'UseLocoSpine': LOCOMOTION_CACHE, 'UseDeltaSpine': DELTA_CACHE, 'UseAimArms': AIM_CACHE}
ANIM_NODE_COUNT = 20
EVENT_EDGES = [('SetUpperModeEvent', 'then', 'SetMode', 'execute'), ('SetUpperModeEvent', 'Mode', 'SetMode', MODE)]
NOTE = ('비교용 PDCompare_* - 조준 중 상체 레이어 전환. PIE 콘솔: ke * PDCompare_SetUpperMode 0=현재 PDLayer_AimUpper, '
        '1=메시 공간 덮어쓰기 + PD_AimUpperSpread, '
        '2=메시 공간 가산(기준 M_Neutral_Stand_Idle_Loop, 팔 Hold 전 이동 포즈에 적용) + PD_UpperBody, '
        '3=척추만 가산(PD_UpperSpine) + 팔·목·머리 메시 공간 덮어쓰기(PD_AimArmsHead). '
        '지울 때 Scripts/ConfigureUpperBlendCompare.py remove()')


def export(graph):
    return blocks(checked(unreal.CURemoteLibrary.export_blueprint_nodes_to_text(ASSET, graph))['t3d_text'])


def links(block, pin):
    for line in re.findall(r'(?m)^   CustomProperties Pin .*$', block):
        if re.search(r'PinName="' + re.escape(pin) + r'"', line):
            match = re.search(r'LinkedTo=\(([^)]*)\)', line)
            return re.findall(r'(\w+) [A-Fa-f0-9]+', match.group(1)) if match else []
    raise AssertionError((pin, 'missing pin'))


def position(block):
    # T3D omits a coordinate equal to its default of 0.
    found = [re.search(r'(?m)^   NodePos%s=(-?\d+)' % axis, block) for axis in 'XY']
    return tuple(int(m.group(1)) if m else 0 for m in found)


def guid(block):
    return re.search(r'(?m)^   NodeGuid=([A-F0-9]+)', block).group(1)


def object_path(path):
    return path + '.' + path.rsplit('/', 1)[1]


def mask_ref(name):
    return '"/Script/Engine.BlendProfile\'%s:%s\'"' % (object_path(SKELETON), name)


def node(cls, name, x, y, body='', custom=''):
    # Standard properties precede CustomProperties; the custom pin importer can consume later lines.
    return ('Begin Object Class=%s Name="%s"\n%s   NodePosX=%d\n   NodePosY=%d\n   NodeGuid=%s\n%sEnd Object\n'
            % (cls, PREFIX + name, body, x, y, uuid.uuid4().hex.upper(), custom))


def use_cache(source, name, x, y):
    cache = CACHE_USES[name]
    text = source['PDLayer_UseHoldAim'].replace('PDLayer_UseHoldAim', PREFIX + name)
    text = re.sub(r'LinkedTo=\([^)]*\),?', '', text)
    text = re.sub(r'(?m)^   (?:ErrorMsg|ErrorType|bHasCompilerMessage)=.*\n?', '', text)
    text = re.sub(r'PinId=[A-Fa-f0-9]+', lambda _: 'PinId=' + uuid.uuid4().hex.upper(), text)
    for prop, value in (('NodeGuid', uuid.uuid4().hex.upper()), ('NodePosX', str(x)), ('NodePosY', str(y))):
        text = property_line(text, prop, value)
    if cache.startswith(PREFIX):
        # A cache pasted in the same text resolves by its short name.
        ref = '"/Script/AnimGraph.AnimGraphNode_SaveCachedPose\'%s\'"' % cache
    else:
        # Existing caches require a fully qualified reference across the paste boundary.
        ref = '"/Script/AnimGraph.AnimGraphNode_SaveCachedPose\'%s:AnimGraph.%s\'"' % (object_path(ASSET), cache)
    return property_line(text, 'SaveCachedPoseNode', ref)


def masked_blend(name, mask, mesh_space, x, y):
    rotation = ',bMeshSpaceRotationBlend=True' if mesh_space else ''
    return node('/Script/AnimGraph.AnimGraphNode_LayeredBoneBlend', name, x, y,
                '   Node=(BlendMode=BlendMask,BlendMasks=(%s)%s,CurveBlendOption=UseBasePose)\n' % (mask_ref(mask), rotation))


def check_masks(skeleton):
    stored = {name: {str(b): w for b, w in unreal.PDAnimationAuthoringLibrary.get_blend_profile_weights(skeleton, name).items()}
              for name in MASKS}
    for name, weights in MASKS.items():
        for bone, weight in weights.items():
            assert abs(stored[name].get(bone, 0.0) - weight) < 1e-4, (name, bone, stored[name].get(bone))
        full, absent = MASK_BONES[name]
        assert all(abs(stored[name].get(b, 0.0) - 1.0) < 1e-4 for b in full), (name, 'full-weight bones')
        assert not any(b in stored[name] for b in absent), (name, 'base-pose bones')
    # spine_05 having another child would leave it in neither mode 3 mask.
    spine, arms_head = set(stored['PD_UpperSpine']), set(stored['PD_AimArmsHead'])
    assert not spine & arms_head and spine | arms_head == set(stored['PD_UpperBody']), 'Mode 3 masks must split PD_UpperBody'


def set_masks():
    skeleton = unreal.load_asset(SKELETON)
    for name, weights in MASKS.items():
        # Python returns the out error string on success and None on failure.
        error = unreal.PDAnimationAuthoringLibrary.set_blend_mask(skeleton, name, {unreal.Name(b): w for b, w in weights.items()})
        if error is None or error:
            raise RuntimeError((name, error))
    check_masks(skeleton)
    return skeleton


def connect(edges, nodes):
    for source, out_pin, target, in_pin in edges:
        checked(unreal.CURemoteLibrary.connect_pins_by_name(ASSET, nodes[source], out_pin, nodes[target], in_pin))


def apply(backup_dir):
    folder = Path(backup_dir)
    folder.mkdir(parents=True, exist_ok=True)
    dirty = {p.get_name() for p in unreal.EditorLoadingAndSavingUtils.get_dirty_content_packages()}
    assert not dirty & {ASSET, SKELETON}, ('Save or discard user edits first', sorted(dirty))
    anim = export('AnimGraph')
    events = export('EventGraph')
    assert not any(n.startswith(PREFIX) for n in list(anim) + list(events)), 'Comparison already exists.'
    assert links(anim[AIM_UPPER], 'Pose') == [AIM_BLEND] and links(anim[AIM_BLEND], 'B') == [AIM_UPPER]
    (folder / 'AnimGraph.t3d').write_text(checked(unreal.CURemoteLibrary.export_blueprint_nodes_to_text(ASSET, 'AnimGraph'))['t3d_text'], encoding='utf-8')
    skeleton = set_masks()
    if MODE not in [str(v) for v in unreal.BlueprintEditorLibrary.list_member_variable_names(unreal.load_asset(ASSET))]:
        checked(unreal.CURemoteLibrary.create_blueprint_variable(ASSET, MODE, 'int', '0', '{}'))

    # The player ABP's EventGraph may be empty; its logic lives in thread-safe functions.
    placed = [position(b) for b in events.values()]
    ex = min((p[0] for p in placed), default=0)
    ey = max((p[1] for p in placed), default=-400) + 400
    event_t3d = (node('/Script/BlueprintGraph.K2Node_CustomEvent', 'SetUpperModeEvent', ex, ey,
                      '   CustomFunctionName="%s"\n' % EVENT,
                      '   CustomProperties UserDefinedPin (PinName="Mode",PinType=(PinCategory="int"),DesiredPinDirection=EGPD_Output)\n')
                 + node('/Script/BlueprintGraph.K2Node_VariableSet', 'SetMode', ex + 350, ey,
                        '   VariableReference=(MemberName="%s",bSelfContext=True)\n' % MODE))
    imported = checked(unreal.CURemoteLibrary.import_blueprint_nodes_from_text(ASSET, 'EventGraph', event_t3d))
    connect([(PREFIX + a, p, PREFIX + b, q) for a, p, b, q in EVENT_EDGES],
            {n['node_name']: n['node_guid'] for n in imported['imported_nodes']})

    # Above the existing layer chain, clear of every authored node.
    x = position(anim[AIM_UPPER])[0] - 1300
    y = min(position(b)[1] for b in anim.values()) - 1500
    anim_t3d = ''.join([
        node('/Script/UnrealEd.EdGraphNode_Comment', 'Note', x - 100, y - 250,
             '   NodeWidth=2900\n   NodeHeight=1400\n   NodeComment="%s"\n' % NOTE),
        use_cache(anim, 'UseHoldSpread', x, y),
        use_cache(anim, 'UseAimSpread', x, y + 130),
        masked_blend('Spread', 'PD_AimUpperSpread', True, x + 350, y),
        node('/Script/AnimGraph.AnimGraphNode_SequenceEvaluator', 'Neutral', x, y + 330,
             '   Node=(Sequence="/Script/Engine.AnimSequence\'%s\'")\n' % object_path(NEUTRAL)),
        use_cache(anim, 'UseAimAdd', x, y + 480),
        node('/Script/AnimGraph.AnimGraphNode_MakeDynamicAdditive', 'MakeAdditive', x + 350, y + 330,
             '   Node=(bMeshSpaceAdditive=True)\n'),
        use_cache(anim, 'UseLocoAdd', x + 350, y + 520),
        node('/Script/AnimGraph.AnimGraphNode_ApplyMeshSpaceAdditive', 'ApplyAdditive', x + 700, y + 330),
        node('/Script/AnimGraph.AnimGraphNode_SaveCachedPose', 'CacheDelta', x + 1000, y + 330,
             '   Node=(CachePoseName="%s")\n   CacheName="%s"\n' % (DELTA_CACHE_NAME, DELTA_CACHE_NAME)),
        use_cache(anim, 'UseLocoMask', x + 1350, y + 330),
        use_cache(anim, 'UseDeltaUpper', x + 1350, y + 460),
        masked_blend('Additive', 'PD_UpperBody', False, x + 1700, y + 330),
        use_cache(anim, 'UseLocoSpine', x + 1350, y + 680),
        use_cache(anim, 'UseDeltaSpine', x + 1350, y + 810),
        masked_blend('SpineAdditive', 'PD_UpperSpine', False, x + 1700, y + 680),
        use_cache(anim, 'UseAimArms', x + 1700, y + 900),
        masked_blend('ArmsHead', 'PD_AimArmsHead', True, x + 2050, y + 680),
        node('/Script/BlueprintGraph.K2Node_VariableGet', 'ModeGet', x + 2050, y - 120,
             '   VariableReference=(MemberName="%s",bSelfContext=True)\n' % MODE),
        node('/Script/AnimGraph.AnimGraphNode_BlendListByInt', 'Mode', x + 2400, y,
             '   Node=(BlendPose=((),(),(),()),BlendTime=(0.200000,0.200000,0.200000,0.200000),BlendType=Linear)\n'),
    ])
    imported = checked(unreal.CURemoteLibrary.import_blueprint_nodes_from_text(ASSET, 'AnimGraph', anim_t3d))
    nodes = {n['node_name']: n['node_guid'] for n in imported['imported_nodes']}
    assert len(nodes) == ANIM_NODE_COUNT, sorted(nodes)
    connect([(PREFIX + a, p, PREFIX + b, q) for a, p, b, q in ANIM_EDGES], nodes)

    nodes.update({AIM_UPPER: guid(anim[AIM_UPPER]), AIM_BLEND: guid(anim[AIM_BLEND])})
    upper_pose, blend_b = pins(anim[AIM_UPPER])['Pose'], pins(anim[AIM_BLEND])['B']
    checked(unreal.CURemoteLibrary.disconnect_pins(ASSET, upper_pose, blend_b))
    connect([(AIM_UPPER, 'Pose', PREFIX + 'Mode', 'BlendPose_0'), (PREFIX + 'Mode', 'Pose', AIM_BLEND, 'B')], nodes)

    compile_result = checked(unreal.CURemoteLibrary.compile_blueprint(ASSET))
    assert not compile_result.get('error_count'), compile_result
    bp = unreal.load_asset(ASSET)
    assert unreal.EditorAssetLibrary.save_loaded_asset(bp, only_if_is_dirty=False)
    assert unreal.EditorAssetLibrary.save_loaded_asset(skeleton, only_if_is_dirty=False)
    (folder / 'CompileResult.json').write_text(json.dumps(compile_result, indent=2), encoding='utf-8')
    print(json.dumps({'applied': True, 'anim_nodes': len(nodes) - 2, 'event_nodes': 2, 'compile': compile_result}))


def verify(backup_dir):
    """Read authored topology, masks and defaults without recompiling or starting PIE."""
    folder = Path(backup_dir)
    anim, events = export('AnimGraph'), export('EventGraph')
    added = sorted(n for n in anim if n.startswith(PREFIX))
    assert len(added) == ANIM_NODE_COUNT, added
    for source, out_pin, target, in_pin in ANIM_EDGES:
        assert PREFIX + target in links(anim[PREFIX + source], out_pin), (source, out_pin, target)
    assert links(anim[AIM_UPPER], 'Pose') == [PREFIX + 'Mode']
    assert links(anim[PREFIX + 'Mode'], 'BlendPose_0') == [AIM_UPPER]
    assert links(anim[AIM_BLEND], 'B') == [PREFIX + 'Mode']
    for name, cache in CACHE_USES.items():
        assert "'%s'" % cache in re.search(r'(?m)^   SaveCachedPoseNode=.*$', anim[PREFIX + name]).group(0), (name, cache)
    assert 'CacheName="%s"' % DELTA_CACHE_NAME in anim[DELTA_CACHE]
    # ShowPinForProperties lists every property name, so read the node struct line only.
    config = {name: ''.join(re.findall(r'(?m)^   Node=.*$', anim[PREFIX + name]))
              for name in ('Spread', 'Additive', 'SpineAdditive', 'ArmsHead', 'Neutral', 'MakeAdditive')}
    for name, mask, mesh_space in (('Spread', 'PD_AimUpperSpread', True), ('Additive', 'PD_UpperBody', False),
                                   ('SpineAdditive', 'PD_UpperSpine', False), ('ArmsHead', 'PD_AimArmsHead', True)):
        assert mask_ref(mask) in config[name], (name, mask)
        assert ('bMeshSpaceRotationBlend=True' in config[name]) == mesh_space, (name, 'rotation space')
    assert object_path(NEUTRAL) in config['Neutral']
    assert 'bMeshSpaceAdditive=True' in config['MakeAdditive']
    for source, out_pin, target, in_pin in EVENT_EDGES:
        assert PREFIX + target in links(events[PREFIX + source], out_pin), (source, out_pin, target)
    assert 'CustomFunctionName="%s"' % EVENT in events[PREFIX + 'SetUpperModeEvent']
    generated = unreal.BlueprintEditorLibrary.generated_class(unreal.load_asset(ASSET))
    assert unreal.find_object(None, generated.get_path_name() + ':' + EVENT), 'Event function was not generated.'
    assert unreal.get_default_object(generated).get_editor_property(MODE) == 0
    skeleton = unreal.load_asset(SKELETON)
    check_masks(skeleton)
    report = {'success': True, 'anim_nodes': len(added), 'event_nodes': 2, 'event': EVENT, 'variable': MODE,
              'masks': {name: len(unreal.PDAnimationAuthoringLibrary.get_blend_profile_weights(skeleton, name)) for name in MASKS},
              'compile': json.loads((folder / 'CompileResult.json').read_text(encoding='utf-8')),
              'verification': 'Editor topology, masks, event, variable default; no PIE'}
    (folder / 'Validation.json').write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding='utf-8')
    print(json.dumps(report, ensure_ascii=False))
    return report


def remove(backup_dir):
    """Delete the comparison and restore the original link. Keeps the skeleton masks."""
    folder = Path(backup_dir)
    anim, events = export('AnimGraph'), export('EventGraph')
    # Narsha's node deletion saves after every node, and that save fails on this AnimBP. The reviewed C++ removal never
    # saves; this function saves once at the end.
    names = [unreal.Name(n) for n in anim if n.startswith(PREFIX)]
    if names:
        error = unreal.TPSPortAnimationLibrary.remove_anim_graph_nodes(unreal.load_asset(ASSET), names)
        if error is None or error:
            raise RuntimeError(('AnimGraph removal', error))
    for name, block in events.items():
        if name.startswith(PREFIX):
            result = json.loads(unreal.CURemoteLibrary.delete_blueprint_node(ASSET, guid(block)))
            # BP_ERR_501 is "node deleted, immediate save failed"; the absence check below confirms the deletion.
            if not result.get('success') and result.get('error_code') != 'BP_ERR_501':
                raise RuntimeError(result)
    assert not any(n.startswith(PREFIX) for n in list(export('AnimGraph')) + list(export('EventGraph')))
    connect([(AIM_UPPER, 'Pose', AIM_BLEND, 'B')], {AIM_UPPER: guid(anim[AIM_UPPER]), AIM_BLEND: guid(anim[AIM_BLEND])})
    compile_result = checked(unreal.CURemoteLibrary.compile_blueprint(ASSET))
    assert not compile_result.get('error_count'), compile_result
    assert links(export('AnimGraph')[AIM_BLEND], 'B') == [AIM_UPPER]
    assert unreal.EditorAssetLibrary.save_loaded_asset(unreal.load_asset(ASSET), only_if_is_dirty=False)
    (folder / 'RemoveResult.json').write_text(json.dumps(compile_result, indent=2), encoding='utf-8')
    # Narsha exposes no member-variable removal; delete PDCompareUpperMode in the My Blueprint panel.
    print(json.dumps({'removed': True, 'remaining_variable': MODE, 'compile': compile_result}))
