"""MCP/Editor setup: visible-body weapon IK after MetaHuman post-processing.

Call snapshot() before the native build, then author_rig(), author_post_process(),
and apply() after reopening the Editor. Existing user socket transforms are kept.
"""
import json
import re
import shutil
import uuid
from pathlib import Path
import unreal
from ConfigurePlayerBodyLayers import blocks, property_line

ROOT = Path('F:/UE_Project/NEW_PADO')
BACKUP = ROOT / 'Saved/MetaHumanHandRig/BodyPostProcess'
SOURCE = '/Game/PADO/Player/ABP_PADOPlayer'
PLAYER = '/Game/PADO/Player/BP_PADOPlayer'
OLD_RIG = '/Game/PADO/Player/Rigs/CR_PDWeaponHands'
RIG = '/Game/PADO/MHC/Rig/CR_PDMetaHumanWeaponHands'
ORIGINAL_POST = '/Game/MetaHumans/Common/Body/ABP_Body_PostProcess'
POST = '/Game/PADO/MHC/Rig/ABP_PDMetaHuman_PostProcess'
BODIES = {
    'Echo': '/Game/PADO/MHC/Echo/Body/SKM_MHC_Echo_BodyMesh',
    'Frigate': '/Game/PADO/MHC/Frigate/Body/SKM_MHC_Frigate_BodyMesh',
    'Quantum': '/Game/PADO/MHC/Quantum/Assembled/PADO_Quantum/Body/SKM_MHC_PADO_Quantum_BodyMesh',
}
RETARGETS = ['/Game/PADO/MHC/Rig/ABP_MetaHuman_Retarget',
             '/Game/PADO/MHC/Quantum/Rig/ABP_PADO_Quantum_Retarget']
SOCKETS = ['HandItem', 'Socket_AssaultRifle', 'Socket_Pistol', 'Socket_Shotgun', 'Socket_SniperRifle']
ARMS = ['upperarm_l', 'lowerarm_l', 'hand_l', 'upperarm_r', 'lowerarm_r', 'hand_r']
INPUTS = [('LeftHandIKAlpha', 'TPSLeftHandIKWeight'),
          ('LeftHandTargetRelative', 'TPSLeftHandTargetRelative'),
          ('RightHandIKAlpha', 'TPSRightHandIKWeight'), ('RightHandOffset', 'TPSRightHandOffset')]


def checked(raw):
    value = json.loads(raw)
    assert value.get('success'), value
    return value


def socket_state(mesh):
    result = {}
    for name in SOCKETS:
        s = mesh.find_socket(name)
        if s:
            p, r, z = s.relative_location, s.relative_rotation, s.relative_scale
            result[name] = {'bone': str(s.bone_name), 'owner': s.get_outer().get_path_name(),
                'location': [p.x, p.y, p.z], 'rotation': [r.pitch, r.yaw, r.roll], 'scale': [z.x, z.y, z.z]}
    return result


def snapshot():
    assert not (BACKUP / 'StateBefore.json').exists(), 'An earlier snapshot exists; review it before replacing.'
    BACKUP.mkdir(parents=True, exist_ok=True)
    assets = [SOURCE, PLAYER, OLD_RIG, ORIGINAL_POST] + list(BODIES.values()) + RETARGETS
    state = {'bodies': {}, 'player_attachment': checked(unreal.CURemoteLibrary.get_component_default(
        PLAYER, 'HeldItemComponent.AttachmentComponent'))['value']}
    for path in assets:
        obj = unreal.load_asset(path)
        assert obj, path
        if path in BODIES.values():
            state['bodies'][path] = {'sockets': socket_state(obj),
                'post_process': obj.get_editor_property('post_process_anim_blueprint').get_path_name()}
        if path in [SOURCE, ORIGINAL_POST] + RETARGETS:
            text = checked(unreal.CURemoteLibrary.export_blueprint_nodes_to_text(path, 'AnimGraph'))
            (BACKUP / (obj.get_name() + '.json')).write_text(json.dumps(text), encoding='utf-8')
        dst = BACKUP / ('Packages/' + path.removeprefix('/Game/') + '.uasset')
        dst.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(ROOT / ('Content/' + path.removeprefix('/Game/') + '.uasset'), dst)
    (BACKUP / 'StateBefore.json').write_text(json.dumps(state, indent=2), encoding='utf-8')
    print('SNAPSHOT', str(BACKUP), state['player_attachment'])


def author_rig():
    assert not unreal.EditorAssetLibrary.does_asset_exist(RIG)
    rig = unreal.EditorAssetLibrary.duplicate_asset(OLD_RIG, RIG)
    ed = rig.get_editor_asset()
    ed.set_auto_vm_recompile(False)
    mesh = unreal.load_asset(BODIES['Echo'])
    hc, h = ed.get_hierarchy_controller(), rig.hierarchy
    hc.import_bones(mesh.skeleton)
    keep = set(ARMS)
    for bone in ARMS:
        k = unreal.RigElementKey(name=bone, type=unreal.RigElementType.BONE)
        for parent in h.get_parents(k, True):
            keep.add(str(parent.name))
    # Only solver bones and their ancestors are needed. The AnimGraph node copies
    # six local bone outputs; fingers and MetaHuman corrective bones keep their input.
    for k in reversed(h.get_all_keys()):
        if (k.type == unreal.RigElementType.BONE and str(k.name) not in keep) or (
            k.type == unreal.RigElementType.CURVE and str(k.name) not in ['DisableLeftHandIK', 'DisableRightHandIK']):
            assert hc.remove_element(k)
    ed.set_preview_mesh(mesh)
    ed.recompile_vm()
    ed.set_auto_vm_recompile(True)
    assert unreal.EditorAssetLibrary.save_loaded_asset(rig, False)
    print('BODY_RIG', len(h.get_all_keys()), 'elements', sorted(keep))


def author_post_process():
    assert not unreal.EditorAssetLibrary.does_asset_exist(POST)
    post = unreal.EditorAssetLibrary.duplicate_asset(ORIGINAL_POST, POST)
    unreal.BlueprintEditorLibrary.reparent_blueprint(post, unreal.PDMetaHumanAnimInstance)
    source_text = json.loads((BACKUP / 'ABP_PADOPlayer.json').read_text(encoding='utf-8'))['t3d_text']
    templates = blocks(source_text)
    draft = ''
    for old, name in [('PDHands_ControlRig', 'PDMetaHuman_Hands')] + [
        ('PDHands_Input' + str(i), 'PDMetaHuman_Input' + str(i)) for i in range(4)]:
        text = templates[old].replace(old, name)
        text = re.sub(r' ExportPath="[^"]*"', '', text)
        text = re.sub(r'LinkedTo=\([^)]*\),?', '', text)
        text = re.sub(r'PinId=[A-Fa-f0-9]+', lambda _: 'PinId=' + uuid.uuid4().hex.upper(), text)
        text = property_line(text, 'NodeGuid', uuid.uuid4().hex.upper())
        text = property_line(text, 'NodePosX', '1800' if old == 'PDHands_ControlRig' else '1300')
        text = property_line(text, 'NodePosY', '0' if old == 'PDHands_ControlRig' else str(150 + 100 * int(old[-1])))
        if old == 'PDHands_ControlRig':
            bones = ','.join('(BoneName="' + n + '")' for n in ARMS)
            text = property_line(text, 'Node', '(ControlRigAssetReference=(ControlRigAsset="/Script/ControlRig.ControlRigRuntimeAsset\'' +
                RIG + '.CR_PDMetaHumanWeaponHands\'"),bSetRefPoseFromSkeleton=True,bResetInputPoseToInitial=False,'
                'OutputBonesToTransfer=(' + bones + '))')
            text = property_line(text, 'NodeComment', '"Final visible-body hand IK; keep MetaHuman RigLogic/correctives upstream"')
        draft += text
    (BACKUP / 'PostProcessNodes.t3d').write_text(draft, encoding='utf-8')
    checked(unreal.CURemoteLibrary.import_blueprint_nodes_from_text(POST, 'AnimGraph', draft))
    graph = checked(unreal.CURemoteLibrary.get_blueprint_graph_data(POST, 'AnimGraph'))
    guids = {n['node_name']: n['node_guid'] for n in graph['nodes']}
    def connect(a, out_pin, b, in_pin):
        checked(unreal.CURemoteLibrary.connect_pins_by_name(POST, guids[a], out_pin, guids[b], in_pin))
    for i, (rigvar, nativevar) in enumerate(INPUTS):
        connect('PDMetaHuman_Input' + str(i), nativevar, 'PDMetaHuman_Hands', rigvar)
    # The original MetaHuman corrective Control Rig is the existing last stage.
    original_graph = checked(unreal.CURemoteLibrary.get_blueprint_graph_data(ORIGINAL_POST, 'AnimGraph'))
    old_text = blocks(json.loads((BACKUP / 'ABP_Body_PostProcess.json').read_text(encoding='utf-8'))['t3d_text'])
    root = next(n for n in original_graph['nodes'] if n['node_class'] == 'AnimGraphNode_Root')
    root_block = old_text[root['node_name']]
    previous = re.search(r'LinkedTo=\((\w+) [A-Fa-f0-9]+', root_block).group(1)
    connect(previous, 'Pose', 'PDMetaHuman_Hands', 'Source')
    connect('PDMetaHuman_Hands', 'Pose', root['node_name'], 'Result')
    result = checked(unreal.CURemoteLibrary.compile_blueprint(POST))
    assert result.get('error_count', 0) == 0, result
    assert unreal.EditorAssetLibrary.save_loaded_asset(post, False)
    print('POST_PROCESS', result)


def apply():
    # Remove the old source solve as one edit, then compile only the finished graph.
    graph = checked(unreal.CURemoteLibrary.get_blueprint_graph_data(SOURCE, 'AnimGraph'))
    guids = {n['node_name']: n['node_guid'] for n in graph['nodes']}
    names = ['PDHands_ControlRig'] + ['PDHands_Input' + str(i) for i in range(4)]
    present = [name for name in names if name in guids]
    assert not present or len(present) == len(names), 'Review a partially edited source stage.'
    if present:
        checked(unreal.CURemoteLibrary.connect_pins_by_name(SOURCE,
            guids['AnimGraphNode_ComponentToLocalSpace_2'], 'Pose', guids['AnimGraphNode_PoseSearchHistoryCollector_0'], 'Source'))
        error = unreal.TPSPortAnimationLibrary.remove_anim_graph_nodes(unreal.load_asset(SOURCE), names)
        assert error == '', error
    result = checked(unreal.CURemoteLibrary.compile_blueprint(SOURCE))
    assert result.get('error_count', 0) == 0, result
    assert unreal.EditorAssetLibrary.save_asset(SOURCE, False)

    # Preserve the user's Echo/Frigate socket fitting. Seed only missing body sockets.
    reference = unreal.load_asset(BODIES['Echo'])
    for name, path in BODIES.items():
        mesh = unreal.load_asset(path)
        for socket in SOCKETS:
            if not mesh.find_socket(socket):
                s = reference.find_socket(socket)
                assert s and str(s.bone_name) == 'hand_r'
                error = unreal.TPSPortBlueprintLibrary.add_skeletal_mesh_socket(
                    mesh, socket, 'hand_r', s.relative_location, s.relative_rotation)
                assert error == '', error
        mesh.set_editor_property('post_process_anim_blueprint', unreal.load_asset(POST).generated_class())
        assert unreal.EditorAssetLibrary.save_loaded_asset(mesh, False)
    print('APPLIED', list(BODIES), result)
