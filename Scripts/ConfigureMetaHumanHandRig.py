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
HANDS_COMMENT = 'Visible-body hand IK; runs before RigLogic so twist/corrective joints follow the final arm'
ARM_SOLVE = 'PDSolveArmMinimalRotation'
# Old Basic IK node -> (new reference node, bones, axis toward the child bone on this side).
ARM_SOLVES = {
    'SolveRightArm': ('SolveRightArmMinimal', ('upperarm_r', 'lowerarm_r', 'hand_r'), '(X=-1.000000,Y=0.000000,Z=0.000000)'),
    'TwoBoneIKSimplePerItem': ('SolveLeftArmMinimal', ('upperarm_l', 'lowerarm_l', 'hand_l'), '(X=1.000000,Y=0.000000,Z=0.000000)'),
}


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
            text = property_line(text, 'NodeComment', '"' + HANDS_COMMENT + '"')
        draft += text
    (BACKUP / 'PostProcessNodes.t3d').write_text(draft, encoding='utf-8')
    checked(unreal.CURemoteLibrary.import_blueprint_nodes_from_text(POST, 'AnimGraph', draft))
    graph = checked(unreal.CURemoteLibrary.get_blueprint_graph_data(POST, 'AnimGraph'))
    guids = {n['node_name']: n['node_guid'] for n in graph['nodes']}
    def connect(a, out_pin, b, in_pin):
        checked(unreal.CURemoteLibrary.connect_pins_by_name(POST, guids[a], out_pin, guids[b], in_pin))
    for i, (rigvar, nativevar) in enumerate(INPUTS):
        connect('PDMetaHuman_Input' + str(i), nativevar, 'PDMetaHuman_Hands', rigvar)
    place_hands_before_riglogic(save=False)
    result = checked(unreal.CURemoteLibrary.compile_blueprint(POST))
    assert result.get('error_count', 0) == 0, result
    assert unreal.EditorAssetLibrary.save_loaded_asset(post, False)
    print('POST_PROCESS', result)


def place_hands_before_riglogic(save=True):
    """Put PDMetaHuman_Hands right before the cached pose RigLogic reads.

    RigLogic drives the MetaHuman twist and corrective joints from the arm it is given. After
    it, the hand IK left them on the pre-IK wrist (rifle aim: wrist 66 deg, lowerarm_twist_01 80 deg).
    Pins are relinked with BlueprintGraphPinLibrary, which does not save; saving is optional.
    """
    post = unreal.load_asset(POST)
    graph = checked(unreal.CURemoteLibrary.get_blueprint_graph_data(POST, 'AnimGraph'))
    by_guid = {n['node_guid']: n for n in graph['nodes']}
    by_name = {n['node_name']: n for n in graph['nodes']}
    L = unreal.BlueprintGraphPinLibrary
    node = lambda name: unreal.find_object(None, post.get_path_name() + ':AnimGraph.' + name)

    def pin(name, pin_name):
        p = next((p for p in unreal.BlueprintEditorLibrary.list_all_pins(node(name)) if str(L.get_pin_name(p)) == pin_name), None)
        assert p, (name, pin_name)
        return p

    def sources(name, pin_name):
        return [(by_guid[c['source_node']]['node_name'], c['source_pin']) for c in graph['connections']
                if by_guid[c['target_node']]['node_name'] == name and c['target_pin'] == pin_name]

    def targets(name, pin_name):
        return [(by_guid[c['target_node']]['node_name'], c['target_pin']) for c in graph['connections']
                if by_guid[c['source_node']]['node_name'] == name and c['source_pin'] == pin_name]

    riglogic = [n['node_name'] for n in graph['nodes'] if n['node_class'] == 'AnimGraphNode_RigLogic']
    assert len(riglogic) == 1, riglogic
    (use_cache, _), = sources(riglogic[0], 'AnimSequence')
    # A Use Cached Pose title carries its cache name in quotes; the Save node owns that name.
    cache, = [n['node_name'] for n in graph['nodes'] if n['node_class'] == 'AnimGraphNode_SaveCachedPose'
              and "'" + node(n['node_name']).get_editor_property('cache_name') + "'" in by_name[use_cache]['node_title']]
    (before_cache, before_pin), = sources(cache, 'Pose')
    if before_cache == 'PDMetaHuman_Hands':
        print('HANDS_ALREADY_BEFORE_RIGLOGIC', cache)
        return
    # Close the gap the hand rig leaves behind (an existing post-process ends with it before Root).
    upstream, downstream = sources('PDMetaHuman_Hands', 'Source'), targets('PDMetaHuman_Hands', 'Pose')
    for a in upstream:
        assert L.break_single_pin_link(pin(*a), pin('PDMetaHuman_Hands', 'Source')), a
    for b in downstream:
        assert L.break_single_pin_link(pin('PDMetaHuman_Hands', 'Pose'), pin(*b)), b
    for a in upstream:
        for b in downstream:
            assert L.try_create_connection(pin(*a), pin(*b)), (a, b)
    assert L.break_single_pin_link(pin(before_cache, before_pin), pin(cache, 'Pose'))
    assert L.try_create_connection(pin(before_cache, before_pin), pin('PDMetaHuman_Hands', 'Source'))
    assert L.try_create_connection(pin('PDMetaHuman_Hands', 'Pose'), pin(cache, 'Pose'))
    # NodeComment is not exposed to Python; this setter only marks the package dirty.
    checked(unreal.CURemoteLibrary.set_object_property_by_path(node('PDMetaHuman_Hands').get_path_name(), 'NodeComment', HANDS_COMMENT))
    unreal.BlueprintEditorLibrary.compile_blueprint(post)
    assert post.get_editor_property('status') == unreal.BlueprintStatus.BS_UP_TO_DATE, post.get_editor_property('status')
    if save:
        assert unreal.EditorAssetLibrary.save_loaded_asset(post, False)
    print('HANDS_BEFORE_RIGLOGIC', before_cache, '-> PDMetaHuman_Hands ->', cache, '| bypassed', upstream, '->', downstream)


def author_minimal_rotation_arms():
    """Replace both Basic IK nodes with one shared minimal-rotation arm solve.

    Basic IK rebuilds the arm roll from the bend direction (SecondaryAxisWeight 1) and
    restarts the forearm from the upper-arm rotation, so it twists the arm even when the
    hand is already on its target. Positions stay Basic IK Positions with the animated
    elbow as pole; each bone only swings toward its new child position, keeping the
    animation's roll. The hand takes the target rotation. Saving is a separate step.
    """
    rig = unreal.load_asset(RIG)
    ed = rig.get_editor_asset()
    c = ed.get_controller()
    graph = c.get_graph()
    assert all(graph.find_node(old) for old in ARM_SOLVES), 'Expected the Basic IK rig; review before re-authoring.'
    lc = ed.get_or_create_controller(ed.get_or_create_local_function_library())
    assert lc.get_graph().find_node(ARM_SOLVE) is None, ARM_SOLVE + ' already exists.'
    ed.set_auto_vm_recompile(False)
    fn = lc.add_function_to_library(ARM_SOLVE, True, unreal.Vector2D(0, 0), False)
    fc = ed.get_or_create_controller(fn.get_contained_graph())
    I = unreal.RigVMPinDirection.INPUT
    for name, cpp, path, value in [('Upper', 'FRigElementKey', '/Script/ControlRig.RigElementKey', ''),
                                   ('Lower', 'FRigElementKey', '/Script/ControlRig.RigElementKey', ''),
                                   ('Hand', 'FRigElementKey', '/Script/ControlRig.RigElementKey', ''),
                                   ('Effector', 'FTransform', '/Script/CoreUObject.Transform', ''),
                                   ('PrimaryAxis', 'FVector', '/Script/CoreUObject.Vector', '(X=1.000000,Y=0.000000,Z=0.000000)'),
                                   ('Weight', 'float', '', '1.000000')]:
        assert str(fc.add_exposed_pin(name, I, cpp, path, value, False)) == name, name

    def unit(ctl, struct, name, x, y):
        module = 'RigVM' if struct.startswith('RigVM') else 'ControlRig'
        n = ctl.add_unit_node_from_struct_path('/Script/' + module + '.' + struct, 'Execute', unreal.Vector2D(x, y), name, False)
        assert n, (struct, name)
        return n.get_name()

    def link(ctl, a, b):
        assert ctl.add_link(a, b, False), (a, b)

    def default(ctl, pin, value):
        assert ctl.set_pin_default_value(pin, value, False, False), pin

    for side, x in [('Upper', 0), ('Lower', 0), ('Hand', 0)]:
        node = unit(fc, 'RigUnit_GetTransform', 'Animated' + side, x, {'Upper': 0, 'Lower': 200, 'Hand': 400}[side])
        link(fc, 'Entry.' + side, node + '.Item')
    # Bone lengths come from this pose; only rotations are written, so the arm never stretches.
    for name, a, b, y in [('UpperLength', 'AnimatedUpper', 'AnimatedLower', 600), ('LowerLength', 'AnimatedLower', 'AnimatedHand', 750)]:
        unit(fc, 'RigVMFunction_MathVectorDistance', name, 300, y)
        link(fc, a + '.Transform.Translation', name + '.A')
        link(fc, b + '.Transform.Translation', name + '.B')
    unit(fc, 'RigUnit_TwoBoneIKSimpleVectors', 'SolvedPositions', 600, 300)
    link(fc, 'AnimatedUpper.Transform.Translation', 'SolvedPositions.Root')
    link(fc, 'AnimatedLower.Transform.Translation', 'SolvedPositions.PoleVector')
    link(fc, 'Entry.Effector.Translation', 'SolvedPositions.Effector')
    link(fc, 'UpperLength.Result', 'SolvedPositions.BoneALength')
    link(fc, 'LowerLength.Result', 'SolvedPositions.BoneBLength')
    for aim, source, target, x in [('UpperSwing', 'AnimatedUpper.Transform', 'SolvedPositions.Elbow', 900),
                                   ('LowerSwing', 'CarriedLower.Result', 'SolvedPositions.Effector', 1500)]:
        unit(fc, 'RigUnit_AimBoneMath', aim, x, 0)
        if aim == 'LowerSwing':
            # The forearm first follows the swung upper arm (same local transform), then swings itself.
            unit(fc, 'RigVMFunction_MathTransformMakeRelative', 'LowerInUpper', 1000, 400)
            link(fc, 'AnimatedLower.Transform', 'LowerInUpper.Global')
            link(fc, 'AnimatedUpper.Transform', 'LowerInUpper.Parent')
            unit(fc, 'RigVMFunction_MathTransformMul', 'CarriedLower', 1250, 400)
            link(fc, 'LowerInUpper.Local', 'CarriedLower.A')
            link(fc, 'UpperSwing.Result', 'CarriedLower.B')
        link(fc, source, aim + '.InputTransform')
        link(fc, 'Entry.PrimaryAxis', aim + '.Primary.Axis')
        link(fc, target, aim + '.Primary.Target')
        default(fc, aim + '.Primary.Kind', 'Location')
        default(fc, aim + '.Secondary.Weight', '0.000000')
    previous = 'Entry.ExecuteContext'
    for setter, item, value, x in [('SetUpper', 'Entry.Upper', 'UpperSwing.Result.Rotation', 1800),
                                   ('SetLower', 'Entry.Lower', 'LowerSwing.Result.Rotation', 2100),
                                   ('SetHand', 'Entry.Hand', 'Entry.Effector.Rotation', 2400)]:
        unit(fc, 'RigUnit_SetRotation', setter, x, 0)
        link(fc, item, setter + '.Item')
        link(fc, value, setter + '.Value')
        link(fc, 'Entry.Weight', setter + '.Weight')
        default(fc, setter + '.bPropagateToChildren', 'True')
        link(fc, previous, setter + '.ExecutePin')
        previous = setter + '.ExecutePin'
    link(fc, previous, 'Return.ExecuteContext')
    fc.add_comment_node('Positions: Basic IK Positions, animated elbow as pole, no stretch. '
        'Rotations: each bone only swings (Aim primary axis), keeping the animation roll; hand = target rotation.',
        unreal.Vector2D(-100, -200), unreal.Vector2D(2700, 1100), node_name='ArmSolveNote', setup_undo_redo=False)

    # Rewire both arms to the shared solve, keeping the target and release-weight nodes.
    previous = 'RigUnit_BeginExecution.ExecutePin'
    for old in ['SolveRightArm', 'TwoBoneIKSimplePerItem']:
        new, bones, axis = ARM_SOLVES[old]
        node = graph.find_node(old)
        effector = next(l.get_source_pin().get_pin_path() for l in graph.get_links() if l.get_target_pin().get_pin_path() == old + '.Effector')
        weight = next(l.get_source_pin().get_pin_path() for l in graph.get_links() if l.get_target_pin().get_pin_path() == old + '.Weight')
        ref = c.add_function_reference_node(fn, node.get_position(), new, False)
        assert ref and ref.get_name() == new, new
        for pin, bone in zip(('Upper', 'Lower', 'Hand'), bones):
            default(c, new + '.' + pin, '(Type=Bone,Name="' + bone + '")')
        default(c, new + '.PrimaryAxis', axis)
        assert c.remove_node_by_name(old, False, False), old
        link(c, effector, new + '.Effector')
        link(c, weight, new + '.Weight')
        link(c, previous, new + '.ExecuteContext')
        previous = new + '.ExecuteContext'
    for pole in ['AnimatedRightElbow', 'AnimatedLeftElbow']:
        assert c.remove_node_by_name(pole, False, False), pole
    ed.recompile_vm()
    ed.set_auto_vm_recompile(True)
    print('ARM_SOLVE_AUTHORED', [n.get_name() for n in graph.get_nodes()])


def save_rig():
    assert unreal.EditorAssetLibrary.save_loaded_asset(unreal.load_asset(RIG), False)


def author_palm_grip():
    """Use the editable LH_Palm rig socket as the support-hand contact frame.

    Edit its initial local transform under hand_l, then compile/save the rig.
    Translation is in cm; rotation defines the palm axes aligned to weapon grips.
    Existing weapon sockets, body meshes and right-hand solving are preserved.
    """
    rig = unreal.load_asset(RIG)
    ed = rig.get_editor_asset()
    c = ed.get_controller()
    graph = c.get_graph()
    assert not graph.find_node('PalmToWrist'), 'Palm grip is already installed.'
    assert not unreal.get_editor_subsystem(unreal.LevelEditorSubsystem).is_in_play_in_editor(), \
        'Stop the user play session before applying/saving the rig.'
    assert not unreal.EditorLoadingAndSavingUtils.get_dirty_content_packages(), 'Preserve unsaved edits.'
    before = ROOT / 'Saved/MetaHumanHandRig/PalmGrip/CR_PDMetaHumanWeaponHands.before.uasset'
    before.parent.mkdir(parents=True, exist_ok=True)
    assert not before.exists(), 'Review the existing palm-grip backup before reapplying.'
    shutil.copy2(ROOT / ('Content/' + RIG.removeprefix('/Game/') + '.uasset'), before)

    # Seed the contact point halfway from the wrist to the finger knuckles.
    # This is only the initial authoring value; runtime always reads the socket.
    mesh = unreal.load_asset(BODIES['Echo'])
    pose = unreal.AnimPoseExtensions.get_reference_pose(mesh.skeleton)
    wrist = unreal.AnimPoseExtensions.get_ref_bone_pose(pose, 'hand_l', unreal.AnimPoseSpaces.WORLD)
    knuckles = [unreal.MathLibrary.make_relative_transform(
        unreal.AnimPoseExtensions.get_ref_bone_pose(pose, finger + '_01_l', unreal.AnimPoseSpaces.WORLD),
        wrist).translation for finger in ('index', 'middle', 'ring', 'pinky')]
    center = unreal.Vector(*(sum(getattr(p, axis) for p in knuckles) / 8.0 for axis in ('x', 'y', 'z')))
    assert center.length() > 1.0, 'Reference-pose palm position was not resolved.'

    ed.set_auto_vm_recompile(False)
    try:
        key = ed.get_hierarchy_controller().add_socket('LH_Palm',
            unreal.RigElementKey(name='hand_l', type=unreal.RigElementType.BONE),
            unreal.Transform(location=center), transform_in_global=False,
            color=unreal.LinearColor(0.1, 0.8, 0.4, 1.0),
            description='왼손 그립 접촉 기준(LH_Palm). hand_l 기준 초기 로컬 위치(cm)와 회전(도)을 조절합니다. '
                        '무기 그립 소켓에 이 지점과 축이 맞춰집니다. 수정 후 리그를 컴파일하고 저장하세요.',
            setup_undo=True)
        assert str(key.name) == 'LH_Palm', key
        for struct, name, x, y in [
            ('/Script/ControlRig.RigUnit_GetTransform', 'PalmContactLocal', 650, -250),
            ('/Script/RigVM.RigVMFunction_MathTransformInverse', 'PalmToWrist', 900, -250),
            ('/Script/RigVM.RigVMFunction_MathTransformMul', 'LeftWristTarget', 1150, -100)]:
            assert c.add_unit_node_from_struct_path(struct, 'Execute', unreal.Vector2D(x, y), name, True)
        for pin, value in [('PalmContactLocal.Item', '(Type=Socket,Name="LH_Palm")'),
                           ('PalmContactLocal.Space', 'LocalSpace'), ('PalmContactLocal.bInitial', 'True')]:
            assert c.set_pin_default_value(pin, value, setup_undo_redo=True), pin
        assert c.break_link('Multiply.Result', 'SolveLeftArmMinimal.Effector', True)
        # UE transforms compose local first: wrist = inverse(palm local) * palm target.
        for source, target in [('PalmContactLocal.Transform', 'PalmToWrist.Value'),
                               ('PalmToWrist.Result', 'LeftWristTarget.A'),
                               ('Multiply.Result', 'LeftWristTarget.B'),
                               ('LeftWristTarget.Result', 'SolveLeftArmMinimal.Effector')]:
            assert c.add_link(source, target, setup_undo_redo=True), (source, target)
        c.add_comment_node('왼손 손바닥 기준: LH_Palm 초기 로컬 변환의 역변환으로 손목 목표를 계산합니다. '
                           '위치(cm)·회전(도) 조절 후 컴파일/저장. 무기 LH_Default/LH_Aim은 손바닥 접촉 목표입니다.',
                           unreal.Vector2D(600, -450), unreal.Vector2D(900, 650),
                           node_name='PalmGripGuide', setup_undo_redo=True)
        ed.recompile_vm()
    finally:
        ed.set_auto_vm_recompile(True)
    assert unreal.EditorAssetLibrary.save_loaded_asset(rig, False)
    print('PALM_GRIP_APPLIED', key, center)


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
