"""Keep the locomotion left arm for one-handed holds; aim/action layers stay above it."""
import json
import re
import shutil
import uuid
from pathlib import Path
import unreal
import ConfigurePlayerBodyLayers as layers

ASSET = layers.ASSET
FOLDER = Path(unreal.Paths.project_dir()).resolve() / 'Saved/MetaHumanHandRig/PistolOneHandedIdle'
MESH = '/Game/Pistol_EA/Meshes/SKM_Pistol_EA'


def nested_template(text, class_name, predicate):
    lines = text.replace('\r', '').splitlines(True)
    for i, line in enumerate(lines):
        if not re.search(r'Begin Object Name="' + class_name + r'_\d+"', line):
            continue
        indent = len(line) - len(line.lstrip())
        end = next(j for j in range(i + 1, len(lines)) if lines[j].rstrip() == ' ' * indent + 'End Object')
        block = ''.join(l[indent:] for l in lines[i:end + 1])
        if predicate(block):
            return block.replace('Begin Object Name=', 'Begin Object Class=/Script/BlueprintGraph.' + class_name + ' Name=', 1)
    raise AssertionError('Missing template: ' + class_name)


def apply():
    assert not unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world(), 'Stop PIE first.'
    assert not (FOLDER/'Applied.json').exists(), 'Already applied.'
    FOLDER.mkdir(parents=True, exist_ok=True)
    before = layers.checked(unreal.CURemoteLibrary.export_blueprint_nodes_to_text(ASSET, 'AnimGraph'))
    old = layers.blocks(before['t3d_text'])
    assert not any(n.startswith('PDLayer_HoldRightArm') for n in old)
    mesh = unreal.load_asset(MESH)
    socket = mesh.find_socket('LH_Default')
    assert socket and socket.get_outer() == mesh, 'Review a shared skeleton socket before changing it.'
    for path in [ASSET, MESH]:
        relative = 'Content/' + path.removeprefix('/Game/') + '.uasset'
        src = Path(unreal.Paths.project_dir()).resolve()/relative
        dst = FOLDER/'Packages'/relative
        dst.parent.mkdir(parents=True, exist_ok=True)
        if not dst.exists():
            shutil.copy2(src, dst)
    (FOLDER/'BeforeCurrentGraph.json').write_text(json.dumps(before), encoding='utf-8')
    created = {}

    def clone(template, name, x, y, comment=''):
        text = re.sub(r' ExportPath="[^"]*"', '', template)
        old_name = re.search(r'^Begin Object Class=\S+ Name="([^"]+)"', text).group(1)
        text = text.replace(old_name, name)
        text = re.sub(r'LinkedTo=\([^)]*\),?', '', text)
        text = re.sub(r'(?m)^\s*(?:ErrorMsg|ErrorType|bHasCompilerMessage)=.*\n?', '', text)
        text = re.sub(r'PinId=[A-Fa-f0-9]+', lambda _: 'PinId=' + uuid.uuid4().hex.upper(), text)
        for prop, value in [('NodeGuid', uuid.uuid4().hex.upper()), ('NodePosX', str(x)), ('NodePosY', str(y)),
            ('NodeComment', json.dumps(comment)), ('bCommentBubbleVisible', 'True' if comment else 'False')]:
            text = layers.property_line(text, prop, value)
        created[name] = text

    clone(old['AnimGraphNode_LayeredBoneBlend_1'], 'PDLayer_HoldRightArm', 300, -3500,
        '01 OneHanded hold: right arm only; locomotion retains the left arm')
    created['PDLayer_HoldRightArm'] = layers.property_line(created['PDLayer_HoldRightArm'], 'Node',
        '(LayerSetup=((BranchFilters=((BoneName="clavicle_r",BlendDepth=3)))),bMeshSpaceRotationBlend=True)')
    for template, name, saved, y in [
        ('AnimGraphNode_UseCachedPose_0', 'PDLayer_UseOneHandedBase', 'AnimGraphNode_SaveCachedPose_0', -3500),
        ('AnimGraphNode_UseCachedPose_2', 'PDLayer_UseOneHandedWeapon', 'AnimGraphNode_SaveCachedPose_2', -3250)]:
        clone(old[template], name, 0, y)
        created[name] = layers.property_line(created[name], 'SaveCachedPoseNode',
            '"/Script/AnimGraph.AnimGraphNode_SaveCachedPose\'' + ASSET + '.ABP_PADOPlayer:AnimGraph.' + saved + '\'"')
    getter = nested_template(before['t3d_text'], 'K2Node_VariableGet', lambda t: 'MemberName="HeldPose"' in t)
    equality = nested_template(before['t3d_text'], 'K2Node_EnumEquality',
        lambda t: 'EPDHeldPose' in t and 'DefaultValue="OneHanded"' in t)
    clone(getter, 'PDLayer_HeldPose', 0, -3900)
    clone(equality, 'PDLayer_IsOneHanded', 300, -3900)
    clone(old['AnimGraphNode_BlendListByBool_0'], 'PDLayer_SelectHoldArms', 680, -3300,
        'OneHanded uses the right arm; other held poses use both arms. Aim is applied after this.')
    created['PDLayer_SelectHoldArms'] = layers.property_line(created['PDLayer_SelectHoldArms'], 'Node',
        '(BlendTime=(0.15,0.15))')
    created['PDLayer_SelectHoldArms'] = re.sub(r'(PinName="BlendTime_[01]"[^\n]*?DefaultValue=")[^"]*',
        r'\g<1>0.150000', created['PDLayer_SelectHoldArms'])
    internal = [
        ('PDLayer_HeldPose', 'HeldPose', 'PDLayer_IsOneHanded', 'A'),
        ('PDLayer_IsOneHanded', 'ReturnValue', 'PDLayer_SelectHoldArms', 'bActiveValue'),
        ('PDLayer_HoldRightArm', 'Pose', 'PDLayer_SelectHoldArms', 'BlendPose_0')]
    links = {}
    for a, ap, b, bp in internal:
        links.setdefault((a, ap), []).append((b, layers.pins(created[b])[bp]))
        links.setdefault((b, bp), []).append((a, layers.pins(created[a])[ap]))
    for name, text in created.items():
        def wire(match):
            line = match.group()
            pin = re.search(r'PinName="([^"]+)"', line).group(1)
            if (name, pin) in links:
                line = line.replace('PersistentGuid=', 'LinkedTo=(' + ''.join(n+' '+p+',' for n,p in links[name,pin]) + '),PersistentGuid=')
            return line
        created[name] = re.sub(r'(?m)^   CustomProperties Pin .*$', wire, text)
    draft = ''.join(created.values())
    (FOLDER/'RightArmHold.t3d').write_text(draft, encoding='utf-8')
    imported = layers.checked(unreal.CURemoteLibrary.import_blueprint_nodes_from_text(ASSET, 'AnimGraph', draft))
    assert imported['imported_node_count'] == 6
    graph = layers.checked(unreal.CURemoteLibrary.get_blueprint_graph_data(ASSET, 'AnimGraph'))
    nodes = {n['node_name']: n['node_guid'] for n in graph['nodes']}
    for a, ap, b, bp in [
        ('PDLayer_UseOneHandedBase', 'Pose', 'PDLayer_HoldRightArm', 'BasePose'),
        ('PDLayer_UseOneHandedWeapon', 'Pose', 'PDLayer_HoldRightArm', 'BlendPoses_0'),
        ('AnimGraphNode_LayeredBoneBlend_1', 'Pose', 'PDLayer_SelectHoldArms', 'BlendPose_1'),
        ('PDLayer_SelectHoldArms', 'Pose', 'PDLayer_CacheHold', 'Pose')]:
        layers.checked(unreal.CURemoteLibrary.connect_pins_by_name(ASSET, nodes[a], ap, nodes[b], bp))
    compile_result = layers.checked(unreal.CURemoteLibrary.compile_blueprint(ASSET))
    assert compile_result.get('error_count', 0) == 0
    assert mesh.remove_socket('LH_Default')
    assert not mesh.find_socket('LH_Default') and mesh.find_socket('LH_Aim')
    assert unreal.EditorAssetLibrary.save_loaded_asset(mesh, False)
    assert unreal.EditorAssetLibrary.save_asset(ASSET, False)
    report = {'success': True, 'compile': compile_result, 'new_nodes': list(created),
        'pistol_default_socket_absent': True, 'pistol_aim_socket_preserved': True, 'held_pose_rule': 'OneHanded'}
    (FOLDER/'Applied.json').write_text(json.dumps(report, indent=2), encoding='utf-8')
    print('ONE_HANDED_IDLE_APPLIED', json.dumps(report))


def repair_cache_readers():
    """Repair the first draft without touching unrelated user graph changes."""
    before = layers.checked(unreal.CURemoteLibrary.export_blueprint_nodes_to_text(ASSET, 'AnimGraph'))
    parts = layers.blocks(before['t3d_text'])
    assert 'PDLayer_UseOneHandedBase' not in parts
    created = []
    for template, name, saved, y in [
        ('AnimGraphNode_UseCachedPose_0', 'PDLayer_UseOneHandedBase', 'AnimGraphNode_SaveCachedPose_0', -3500),
        ('AnimGraphNode_UseCachedPose_2', 'PDLayer_UseOneHandedWeapon', 'AnimGraphNode_SaveCachedPose_2', -3250)]:
        text = re.sub(r' ExportPath="[^"]*"', '', parts[template]).replace(template, name)
        text = re.sub(r'LinkedTo=\([^)]*\),?', '', text)
        text = re.sub(r'PinId=[A-Fa-f0-9]+', lambda _: 'PinId='+uuid.uuid4().hex.upper(), text)
        for prop, value in [('NodeGuid',uuid.uuid4().hex.upper()),('NodePosX','0'),('NodePosY',str(y)),
            ('SaveCachedPoseNode','"/Script/AnimGraph.AnimGraphNode_SaveCachedPose\''+ASSET+'.ABP_PADOPlayer:AnimGraph.'+saved+'\'"')]:
            text = layers.property_line(text,prop,value)
        created.append(text)
    imported = layers.checked(unreal.CURemoteLibrary.import_blueprint_nodes_from_text(ASSET,'AnimGraph',''.join(created)))
    assert imported['imported_node_count']==2
    graph = layers.checked(unreal.CURemoteLibrary.get_blueprint_graph_data(ASSET,'AnimGraph'))
    nodes = {n['node_name']:n['node_guid'] for n in graph['nodes']}
    for a, ap, b, bp in [
        ('PDLayer_UseOneHandedBase','Pose','PDLayer_HoldRightArm','BasePose'),
        ('PDLayer_UseOneHandedWeapon','Pose','PDLayer_HoldRightArm','BlendPoses_0'),
        ('AnimGraphNode_UseCachedPose_0','Pose','AnimGraphNode_LayeredBoneBlend_1','BasePose'),
        ('AnimGraphNode_UseCachedPose_2','Pose','AnimGraphNode_LayeredBoneBlend_1','BlendPoses_0')]:
        layers.checked(unreal.CURemoteLibrary.connect_pins_by_name(ASSET,nodes[a],ap,nodes[b],bp))
    result = layers.checked(unreal.CURemoteLibrary.compile_blueprint(ASSET))
    assert result.get('error_count',0)==0
    assert unreal.EditorAssetLibrary.save_asset(ASSET,False)
    report = json.loads((FOLDER/'Applied.json').read_text())
    report['new_nodes'] += ['PDLayer_UseOneHandedBase','PDLayer_UseOneHandedWeapon']
    report['dedicated_cache_readers'] = True
    (FOLDER/'Applied.json').write_text(json.dumps(report,indent=2),encoding='utf-8')
    print('CACHE_READERS_REPAIRED',result)
