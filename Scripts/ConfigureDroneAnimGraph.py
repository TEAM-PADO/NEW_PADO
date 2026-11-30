"""Author ABP_PDDrone's AnimGraph and switch BP_PDDrone to it (PythonScript commandlet, after CreateDroneAssets.py).

Graph (all inputs are PDDroneAnimInstance values):
  Blend Space Player ABS_AerisDroneMovement (X=MoveRight, Y=MoveForward)
  -> Layered blend per bone: gun arm and lids (root_lidGunArm) from the last pose of AS_Aeris_DeployArm, weight DeployAlpha
  -> component space -> arm_00 yaw (GunYawRotation, additive, component space)
  -> arm_03 pitch (GunPitchRotation, additive, bone space) -> root hover (HoverOffset/HoverRotation, additive)
  -> local space -> Output Pose
Node layouts are cloned from ABP_PDHunter's nodes of the same kind (read only), the way ConfigurePlayerBodyLayers.py
clones its templates. An ABP that already has more than its root node is left as it is; the script then only reports.
Aim signs and spaces depend on the pack's bone axes; check them on screen and adjust the two aim nodes if needed.
"""
import json
import re
import uuid

import unreal

ASSET = '/Game/PADO/AI/BluePrints/Drone/ABP_PDDrone'
BP = '/Game/PADO/AI/BluePrints/Drone/BP_PDDrone'
TEMPLATE = '/Game/PADO/AI/BluePrints/Hunter/ABP_PDHunter'
GRAPH = 'AnimGraph'
PACK = '/Game/AdvancedCompanionDroneSystem/Mesh/Drone/Aeris/'
BLEND_SPACE = PACK + 'Animation/ABS_AerisDroneMovement.ABS_AerisDroneMovement'
DEPLOY_ARM = PACK + 'Animation/AnimationSequence/AS_Aeris_DeployArm.AS_Aeris_DeployArm'
DEPLOYED_TIME = 0.98
PREFIX = 'PDDrone_'


def checked(result):
    data = json.loads(result)
    if not data.get('success'):
        raise RuntimeError(json.dumps(data, ensure_ascii=False))
    return data


def blocks(text):
    text = text.replace('\r', '')
    return {m.group(1): m.group(0) for m in re.finditer(
        r'(?ms)^Begin Object Class=\S+ Name="([^"]+)"[^\n]*\n.*?^End Object\n?', text)}


def node_class(text):
    return re.match(r'Begin Object Class=/Script/[A-Za-z]+\.([A-Za-z_]+)', text).group(1)


def property_line(text, name, value):
    line = '   ' + name + '=' + value
    pattern = r'(?m)^   ' + re.escape(name) + r'=.*$'
    if re.search(pattern, text):
        return re.sub(pattern, lambda _: line, text)
    # Standard properties must precede CustomProperties, or the pin importer consumes them.
    insertion = re.search(r'(?m)^   CustomProperties Pin ', text)
    offset = insertion.start() if insertion else text.rfind('\nEnd Object') + 1
    return text[:offset] + line + '\n' + text[offset:]


def pins(text):
    result = {}
    for line in re.findall(r'(?m)^   CustomProperties Pin .*$', text):
        name = re.search(r'PinName="([^"]+)"', line).group(1)
        result[name] = re.search(r'PinId=([A-Fa-f0-9]+)', line).group(1)
    return result


def set_pin_default(text, pin_name, value):
    def change(match):
        line = match.group(0)
        if 'PinName="' + pin_name + '"' not in line:
            return line
        return re.sub(r'DefaultValue="[^"]*"', 'DefaultValue="' + value + '"', line, count=1)
    return re.sub(r'(?m)^   CustomProperties Pin .*$', change, text)


def struct_pin(struct):
    return ('PinType.PinCategory="struct",PinType.PinSubCategory="",'
            'PinType.PinSubCategoryObject="/Script/CoreUObject.ScriptStruct\'/Script/CoreUObject.' + struct + '\'"')


VARIABLE_TYPES = {
    'MoveRight': 'PinType.PinCategory="real",PinType.PinSubCategory="float"',
    'MoveForward': 'PinType.PinCategory="real",PinType.PinSubCategory="float"',
    'DeployAlpha': 'PinType.PinCategory="real",PinType.PinSubCategory="float"',
    'GunYawRotation': struct_pin('Rotator'),
    'GunPitchRotation': struct_pin('Rotator'),
    'HoverOffset': struct_pin('Vector'),
    'HoverRotation': struct_pin('Rotator'),
}


def build_draft(template_text):
    templates = blocks(template_text)
    by_class = {}
    for name, text in templates.items():
        by_class.setdefault(node_class(text), name)
    created = {}

    def clone(kind, name, x, y, comment, node_value):
        source_name = by_class['AnimGraphNode_' + kind]
        text = templates[source_name].replace(source_name, name)
        text = re.sub(r'LinkedTo=\([^)]*\),?', '', text)
        text = re.sub(r'(?m)^      PropertyBindings=.*$', '      PropertyBindings=()', text)
        text = re.sub(r'(?m)^   (?:ErrorMsg|ErrorType|bHasCompilerMessage|NodeComment|bCommentBubbleVisible)=.*\n?', '', text)
        text = re.sub(r'PinFriendlyName="[^"]*",', '', text)
        text = re.sub(r'PinId=[A-Fa-f0-9]+', lambda _: 'PinId=' + uuid.uuid4().hex.upper(), text)
        text = property_line(text, 'NodeGuid', uuid.uuid4().hex.upper())
        text = property_line(text, 'NodePosX', str(x))
        text = property_line(text, 'NodePosY', str(y))
        if comment:
            text = property_line(text, 'NodeComment', json.dumps(comment))
            text = property_line(text, 'bCommentBubbleVisible', 'True')
        if node_value is not None:
            text = property_line(text, 'Node', node_value)
        created[name] = text
        return name

    def variable(member, x, y):
        name = PREFIX + 'Get' + member
        created[name] = (
            'Begin Object Class=/Script/BlueprintGraph.K2Node_VariableGet Name="' + name + '"\n'
            '   VariableReference=(MemberName="' + member + '",bSelfContext=True)\n'
            '   NodePosX=' + str(x) + '\n   NodePosY=' + str(y) + '\n   NodeGuid=' + uuid.uuid4().hex.upper() + '\n'
            '   CustomProperties Pin (PinId=' + uuid.uuid4().hex.upper() + ',PinName="' + member + '",Direction="EGPD_Output",'
            + VARIABLE_TYPES[member] + ',PersistentGuid=00000000000000000000000000000000,bHidden=False,)\nEnd Object\n')
        return name

    clone('BlendSpacePlayer', PREFIX + 'Locomotion', -1200, 0, 'Directional tilt (RL = MoveRight, FB = MoveForward)',
          '(BlendSpace="/Script/Engine.BlendSpace\'' + BLEND_SPACE + '\'")')
    clone('SequenceEvaluator', PREFIX + 'DeployedArm', -1200, 300, 'Gun arm and lids out (last pose of DeployArm)',
          '(Sequence="/Script/Engine.AnimSequence\'' + DEPLOY_ARM + '\'",ExplicitTime=' + str(DEPLOYED_TIME) + ',bShouldLoop=False)')
    created[PREFIX + 'DeployedArm'] = set_pin_default(created[PREFIX + 'DeployedArm'], 'ExplicitTime', '%f' % DEPLOYED_TIME)
    clone('LayeredBoneBlend', PREFIX + 'DeployBlend', -800, 0, 'Weapon deploy: gun arm and lids only',
          '(LayerSetup=((BranchFilters=((BoneName="root_lidGunArm",BlendDepth=0)))),bMeshSpaceRotationBlend=False)')
    clone('LocalToComponentSpace', PREFIX + 'ToComponent', -500, 0, '', None)
    clone('ModifyBone', PREFIX + 'GunYaw', -250, 0, 'Gun arm yaw toward the aim (component space)',
          '(BoneToModify=(BoneName="arm_00"),RotationMode=BMM_Additive,RotationSpace=BCS_ComponentSpace)')
    clone('ModifyBone', PREFIX + 'GunPitch', 100, 0, 'Gun pitch toward the aim (bone space)',
          '(BoneToModify=(BoneName="arm_03"),RotationMode=BMM_Additive,RotationSpace=BCS_BoneSpace)')
    clone('ModifyBone', PREFIX + 'Hover', 450, 0, 'Hover bob',
          '(BoneToModify=(BoneName="root"),TranslationMode=BMM_Additive,TranslationSpace=BCS_ComponentSpace,'
          'RotationMode=BMM_Additive,RotationSpace=BCS_ComponentSpace)')
    clone('ComponentToLocalSpace', PREFIX + 'ToLocal', 800, 0, '', None)
    for index, member in enumerate(['MoveRight', 'MoveForward']):
        variable(member, -1500, index * 80)
    variable('DeployAlpha', -1100, 550)
    variable('GunYawRotation', -500, 300)
    variable('GunPitchRotation', -150, 300)
    variable('HoverOffset', 200, 300)
    variable('HoverRotation', 200, 400)

    edges = [
        (PREFIX + 'GetMoveRight', 'MoveRight', PREFIX + 'Locomotion', 'X'),
        (PREFIX + 'GetMoveForward', 'MoveForward', PREFIX + 'Locomotion', 'Y'),
        (PREFIX + 'Locomotion', 'Pose', PREFIX + 'DeployBlend', 'BasePose'),
        (PREFIX + 'DeployedArm', 'Pose', PREFIX + 'DeployBlend', 'BlendPoses_0'),
        (PREFIX + 'GetDeployAlpha', 'DeployAlpha', PREFIX + 'DeployBlend', 'BlendWeights_0'),
        (PREFIX + 'DeployBlend', 'Pose', PREFIX + 'ToComponent', 'LocalPose'),
        (PREFIX + 'ToComponent', 'ComponentPose', PREFIX + 'GunYaw', 'ComponentPose'),
        (PREFIX + 'GetGunYawRotation', 'GunYawRotation', PREFIX + 'GunYaw', 'Rotation'),
        (PREFIX + 'GunYaw', 'Pose', PREFIX + 'GunPitch', 'ComponentPose'),
        (PREFIX + 'GetGunPitchRotation', 'GunPitchRotation', PREFIX + 'GunPitch', 'Rotation'),
        (PREFIX + 'GunPitch', 'Pose', PREFIX + 'Hover', 'ComponentPose'),
        (PREFIX + 'GetHoverOffset', 'HoverOffset', PREFIX + 'Hover', 'Translation'),
        (PREFIX + 'GetHoverRotation', 'HoverRotation', PREFIX + 'Hover', 'Rotation'),
        (PREFIX + 'Hover', 'Pose', PREFIX + 'ToLocal', 'ComponentPose'),
    ]
    links = {}
    for source, out_pin, target, in_pin in edges:
        source_pins, target_pins = pins(created[source]), pins(created[target])
        if out_pin not in source_pins or in_pin not in target_pins:
            raise RuntimeError('Missing pin %s.%s -> %s.%s (have %s / %s)' % (
                source, out_pin, target, in_pin, list(source_pins), list(target_pins)))
        links.setdefault((source, out_pin), []).append((target, target_pins[in_pin]))
        links.setdefault((target, in_pin), []).append((source, source_pins[out_pin]))
    for name, text in list(created.items()):
        def wire(match, name=name):
            line = match.group(0)
            pin_name = re.search(r'PinName="([^"]+)"', line).group(1)
            connected = links.get((name, pin_name), [])
            if connected:
                line = line.replace('PersistentGuid=', 'LinkedTo=(' + ''.join(
                    n + ' ' + p + ',' for n, p in connected) + '),PersistentGuid=')
            return line
        created[name] = re.sub(r'(?m)^   CustomProperties Pin .*$', wire, text)
    return created, edges


def author_graph():
    current = checked(unreal.CURemoteLibrary.export_blueprint_nodes_to_text(ASSET, GRAPH))
    if current['node_count'] > 1:
        return {'authored': False, 'reason': 'graph already has %d nodes' % current['node_count']}
    template = checked(unreal.CURemoteLibrary.export_blueprint_nodes_to_text(TEMPLATE, GRAPH))
    created, edges = build_draft(template['t3d_text'])
    draft = ''.join(created.values())
    result = checked(unreal.CURemoteLibrary.import_blueprint_nodes_from_text(ASSET, GRAPH, draft))
    if result['imported_node_count'] != len(created):
        raise RuntimeError('Imported %s of %d nodes' % (result['imported_node_count'], len(created)))
    nodes = {n['node_name']: n['node_guid'] for n in result['imported_nodes']}
    graph = checked(unreal.CURemoteLibrary.get_blueprint_graph_data(ASSET, GRAPH))
    root = next(n['node_guid'] for n in graph['nodes'] if 'Root' in n['node_name'])
    checked(unreal.CURemoteLibrary.connect_pins_by_name(ASSET, nodes[PREFIX + 'ToLocal'], 'Pose', root, 'Result'))
    repaired = unreal.TPSPortAnimationLibrary.repair_animation_node_bindings(unreal.load_asset(ASSET))
    compile_result = checked(unreal.CURemoteLibrary.compile_blueprint(ASSET))
    blueprint = unreal.load_asset(ASSET)
    if not unreal.EditorAssetLibrary.save_loaded_asset(blueprint, only_if_is_dirty=False):
        raise RuntimeError('Could not save ' + ASSET)
    return {'authored': True, 'nodes': len(created), 'edges': len(edges) + 1, 'repaired': str(repaired),
            'compile': compile_result}


def use_anim_blueprint():
    blueprint = unreal.load_asset(BP)
    anim = unreal.load_asset(ASSET)
    cdo = unreal.get_default_object(blueprint.generated_class())
    body = cdo.get_editor_property('mesh')
    if body.get_editor_property('anim_class') == anim.generated_class():
        return {'switched': False}
    body.set_editor_property('animation_mode', unreal.AnimationMode.ANIMATION_BLUEPRINT)
    body.set_editor_property('anim_class', anim.generated_class())
    unreal.BlueprintEditorLibrary.compile_blueprint(blueprint)
    if not unreal.EditorAssetLibrary.save_loaded_asset(blueprint, only_if_is_dirty=False):
        raise RuntimeError('Could not save ' + BP)
    return {'switched': True}


report = {'graph': author_graph()}
report['blueprint'] = use_anim_blueprint()
print('DRONE_ANIM_GRAPH=' + json.dumps(report, ensure_ascii=False))
