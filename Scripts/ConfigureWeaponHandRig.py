"""Author the weapon hand solver with Unreal's native Editor APIs (run through MCP).

The reference asset is only used as the initial rig template. Runtime inputs live
on UTPSAnimInstance; weapon-specific calibration lives on item definitions.
"""
import json
import shutil
import uuid
from pathlib import Path
import unreal

ROOT = Path('F:/UE_Project/NEW_PADO')
RIG = '/Game/PADO/Player/Rigs/CR_PDWeaponHands'
ABP = '/Game/PADO/Player/ABP_PADOPlayer'
MESH = '/Game/PADO/GASP/Characters/UEFN_Mannequin/Meshes/SKM_UEFN_Mannequin'
CURVES = ('DisableLeftHandIK', 'DisableRightHandIK')
BACKUP = ROOT / 'Saved/WeaponHandRig/Before'


def checked(raw):
    value = json.loads(raw)
    assert value.get('success'), value
    return value


def prepare():
    BACKUP.mkdir(parents=True, exist_ok=True)
    for asset in [ABP] + ['/Game/PADO/Item/Definition/DA_Item_' + n for n in
                         ('AssaultRifle', 'Pistol', 'Shotgun', 'SniperRifle')]:
        src = ROOT / ('Content/' + asset.removeprefix('/Game/') + '.uasset')
        dst = BACKUP / src.name
        if not dst.exists():
            shutil.copy2(src, dst)
    (BACKUP / 'AnimGraph.json').write_text(
        unreal.CURemoteLibrary.export_blueprint_nodes_to_text(ABP, 'AnimGraph'), encoding='utf-8')
    assert not unreal.EditorAssetLibrary.does_asset_exist(RIG), 'Rig already exists; inspect before replacing.'
    rig = unreal.EditorAssetLibrary.duplicate_asset('/Game/__RigReference/CR_PDWeaponHands', RIG)
    assert rig
    return rig


def author_rig():
    rig = unreal.load_asset(RIG)
    ed = rig.get_editor_asset()
    ed.set_auto_vm_recompile(False)
    c = ed.get_controller()
    hc = ed.get_hierarchy_controller()
    hc.import_bones(unreal.load_asset(MESH).skeleton)
    ed.set_preview_mesh(unreal.load_asset(MESH))

    def unit(struct, name, x, y):
        module = 'RigVM' if struct.startswith('RigVM') else 'ControlRig'
        n = c.add_unit_node_from_struct_path('/Script/' + module + '.' + struct,
            'Execute', unreal.Vector2D(x, y), name, False)
        assert n, (struct, name)
        return n.get_name()

    def default(pin, value):
        assert c.set_pin_default_value(pin, value, setup_undo_redo=False), pin

    def link(a, b):
        assert c.add_link(a, b, setup_undo_redo=False), (a, b)

    def get_transform(name, bone, x, y):
        n = unit('RigUnit_GetTransform', name, x, y)
        default(n + '.Item', '(Type=Bone,Name="' + bone + '")')
        return n

    def variable(name, cpp_type, x, y):
        obj = unreal.load_object(None, '/Script/CoreUObject.Transform') if cpp_type == 'FTransform' else None
        n = c.add_variable_node(name, cpp_type, obj, True, '', unreal.Vector2D(x, y), name + '_Input', False)
        assert n
        return n.get_name() + '.Value'

    # The primary hand moves first; the support target uses that corrected pose.
    ed.add_member_variable('RightHandIKAlpha', 'double', True, False, '0.0')
    # UE 5.8 runtime assets resolve struct variables by object path, not C++ name.
    ed.add_member_variable('RightHandOffset', '/Script/CoreUObject.Transform', True, False,
        '(Rotation=(X=0,Y=0,Z=0,W=1),Translation=(X=0,Y=0,Z=0),Scale3D=(X=1,Y=1,Z=1))')
    right_weight = variable('RightHandIKAlpha', 'double', -1000, -300)
    right_offset = variable('RightHandOffset', 'FTransform', -1000, -700)
    r_hand = get_transform('AnimatedRightHand', 'hand_r', -1000, -900)
    r_elbow = get_transform('AnimatedRightElbow', 'lowerarm_r', -650, -700)
    r_target = unit('RigVMFunction_MathTransformMul', 'RightHandTarget', -650, -950)
    link(right_offset, r_target + '.A')
    link(r_hand + '.Transform', r_target + '.B')
    right = unit('RigUnit_TwoBoneIKSimplePerItem', 'SolveRightArm', 400, -1000)
    for pin, bone in [('ItemA', 'upperarm_r'), ('ItemB', 'lowerarm_r'), ('EffectorItem', 'hand_r')]:
        default(right + '.' + pin, '(Type=Bone,Name="' + bone + '")')
    default(right + '.PrimaryAxis', '(X=-1,Y=0,Z=0)')
    default(right + '.SecondaryAxis', '(X=0,Y=1,Z=0)')
    default(right + '.PoleVectorKind', 'Location')
    link(r_elbow + '.Transform.Translation', right + '.PoleVector')
    link(r_target + '.Result', right + '.Effector')
    assert c.break_link('RigUnit_BeginExecution.ExecutePin', 'TwoBoneIKSimplePerItem.ExecutePin', False)
    link('RigUnit_BeginExecution.ExecutePin', right + '.ExecutePin')
    link(right + '.ExecutePin', 'TwoBoneIKSimplePerItem.ExecutePin')

    left_elbow = get_transform('AnimatedLeftElbow', 'lowerarm_l', 700, 300)
    default('TwoBoneIKSimplePerItem.PoleVectorKind', 'Location')
    link(left_elbow + '.Transform.Translation', 'TwoBoneIKSimplePerItem.PoleVector')
    assert c.break_link('VariableNode.Value', 'TwoBoneIKSimplePerItem.Weight', False)

    # Input curves are copied from this frame's composed AnimGraph pose.
    for side, weight, solver, y in [('Left', 'VariableNode.Value', 'TwoBoneIKSimplePerItem', 700),
                                  ('Right', right_weight, right, -300)]:
        curve = 'Disable' + side + 'HandIK'
        hc.add_curve(curve, 0.0, False)
        read = unit('RigUnit_GetCurveValue', side + 'ReleaseCurve', -1000, y)
        default(read + '.Curve', curve)
        clamp = unit('RigVMFunction_MathFloatClamp', side + 'ReleaseClamped', -750, y)
        default(clamp + '.Maximum', '1.0')
        inverse = unit('RigVMFunction_MathFloatSub', side + 'EnabledByCurve', -500, y)
        default(inverse + '.A', '1.0')
        mul = unit('RigVMFunction_MathFloatMul', side + 'EffectiveWeight', -200, y)
        link(read + '.Value', clamp + '.Value')
        link(clamp + '.Result', inverse + '.B')
        link(inverse + '.Result', mul + '.B')
        link(weight, mul + '.A')
        link(mul + '.Result', solver + '.Weight')

    positions = {'RigUnit_BeginExecution': (-1000, -1200), 'GetTransform': (700, -200),
                 'VariableNode_1': (700, 0), 'Multiply': (1000, -200),
                 'VariableNode': (-1000, 1000), 'TwoBoneIKSimplePerItem': (1400, -100)}
    for n in c.get_graph().get_nodes():
        if n.get_name() in positions:
            c.set_node_position(n, unreal.Vector2D(*positions[n.get_name()]), False)
    c.add_comment_node('01 Primary hand: local offset; animated elbow; no stretching',
        unreal.Vector2D(-1100, -1300), unreal.Vector2D(1850, 1100), node_name='PrimaryHand', setup_undo_redo=False)
    c.add_comment_node('02 Support hand: relative target x current corrected hand_r; animated elbow',
        unreal.Vector2D(650, -300), unreal.Vector2D(1150, 1000), node_name='SupportHand', setup_undo_redo=False)
    c.add_comment_node('03 Per-hand release: weight x (1 - clamp(Disable*HandIK, 0, 1))',
        unreal.Vector2D(-1100, 600), unreal.Vector2D(1750, 650), node_name='HandRelease', setup_undo_redo=False)
    ed.recompile_vm()
    ed.set_auto_vm_recompile(True)
    assert unreal.EditorAssetLibrary.save_loaded_asset(rig, False)
    print('RIG_AUTHORED', len(c.get_graph().get_nodes()), len(c.get_graph().get_links()))


def integrate():
    """Insert the rig after foot/root correction and before pose-history capture."""
    assert not unreal.EditorAssetLibrary.does_asset_exist('/Game/PADO/MHC/Rig/ABP_PDMetaHuman_PostProcess'), \
        'Visible-body hand IK is configured; do not restore a second solve on the hidden source.'
    from ConfigurePlayerBodyLayers import blocks
    before = checked(unreal.CURemoteLibrary.export_blueprint_nodes_to_text(ABP, 'AnimGraph'))
    old = blocks(before['t3d_text'])
    assert 'PDHands_ControlRig' not in old, 'Already integrated.'
    params = [('LeftHandIKAlpha', 'TPSLeftHandIKWeight', 'float'),
              ('LeftHandTargetRelative', 'TPSLeftHandTargetRelative', 'transform'),
              ('RightHandIKAlpha', 'TPSRightHandIKWeight', 'float'),
              ('RightHandOffset', 'TPSRightHandOffset', 'transform')]
    text = 'Begin Object Class=/Script/ControlRigDeveloper.AnimGraphNode_ControlRig Name="PDHands_ControlRig"\n'
    text += '   Node=(ControlRigAssetReference=(ControlRigAsset="/Script/ControlRig.ControlRigRuntimeAsset\'' + RIG + '.CR_PDWeaponHands\'"),bTransferInputPose=True,bTransferInputCurves=True,bResetInputPoseToInitial=False,bSetRefPoseFromSkeleton=True)\n'
    for i, (rigvar, _, _) in enumerate(params):
        text += f'   CustomPinProperties({i})=(PropertyName="{rigvar}",bShowPin=True,bCanToggleVisibility=True)\n'
    text += '   NodePosX=1100\n   NodePosY=1600\n   NodeComment="07 Weapon hands: item settings / DisableLeftHandIK / DisableRightHandIK"\n   bCommentBubbleVisible=True\n'
    text += '   NodeGuid=' + uuid.uuid4().hex.upper() + '\nEnd Object\n'
    for i, (_, native, kind) in enumerate(params):
        pin_type = ('PinType.PinCategory="struct",PinType.PinSubCategoryObject="/Script/CoreUObject.ScriptStruct\'/Script/CoreUObject.Transform\'",'
                    if kind == 'transform' else 'PinType.PinCategory="real",PinType.PinSubCategory="float",')
        text += f'Begin Object Class=/Script/BlueprintGraph.K2Node_VariableGet Name="PDHands_Input{i}"\n'
        text += f'   VariableReference=(MemberName="{native}",bSelfContext=True)\n   NodePosX=650\n   NodePosY={1700 + i * 110}\n'
        text += '   NodeGuid=' + uuid.uuid4().hex.upper() + '\n'
        text += f'   CustomProperties Pin (PinId={uuid.uuid4().hex.upper()},PinName="{native}",Direction="EGPD_Output",{pin_type}PersistentGuid=00000000000000000000000000000000,bHidden=False,)\nEnd Object\n'
    (BACKUP.parent / 'HandNodes.t3d').write_text(text, encoding='utf-8')
    checked(unreal.CURemoteLibrary.import_blueprint_nodes_from_text(ABP, 'AnimGraph', text))
    graph = checked(unreal.CURemoteLibrary.get_blueprint_graph_data(ABP, 'AnimGraph'))
    (BACKUP.parent / 'ImportedGraph.json').write_text(json.dumps(graph), encoding='utf-8')
    nodes = {n['node_name']: n['node_guid'] for n in graph['nodes']}
    for i, (rigvar, native, _) in enumerate(params):
        checked(unreal.CURemoteLibrary.connect_pins_by_name(ABP, nodes['PDHands_Input' + str(i)], native,
            nodes['PDHands_ControlRig'], rigvar))
    checked(unreal.CURemoteLibrary.connect_pins_by_name(ABP, nodes['AnimGraphNode_ComponentToLocalSpace_2'], 'Pose',
        nodes['PDHands_ControlRig'], 'Source'))
    checked(unreal.CURemoteLibrary.connect_pins_by_name(ABP, nodes['PDHands_ControlRig'], 'Pose',
        nodes['AnimGraphNode_PoseSearchHistoryCollector_0'], 'Source'))
    result = checked(unreal.CURemoteLibrary.compile_blueprint(ABP))
    assert result.get('error_count', 0) == 0, result
    assert unreal.EditorAssetLibrary.save_asset(ABP, False)
    print('ABP_INTEGRATED', result)


def release_reload_hands():
    # Curves are authored on the source sequences so montage blending releases
    # and restores the support hand naturally, without checking action names.
    for kind in ('Rifle', 'Pistol'):
        path = '/Game/PADO/Player/Anims/UEFN/' + kind + '/UEFN_MM_' + kind + '_Reload'
        seq = unreal.load_asset(path)
        backup = BACKUP / (seq.get_name() + '.uasset')
        if not backup.exists():
            shutil.copy2(ROOT / ('Content/' + path.removeprefix('/Game/') + '.uasset'), backup)
        curve = CURVES[0]
        if not unreal.AnimationLibrary.does_curve_exist(seq, curve, unreal.RawCurveTrackTypes.RCT_FLOAT):
            unreal.AnimationLibrary.add_curve(seq, curve)
        unreal.AnimationLibrary.add_float_curve_keys(seq, curve, [0.0, seq.sequence_length], [1.0, 1.0])
        assert unreal.EditorAssetLibrary.save_loaded_asset(seq, False)
    print('RELOAD_RELEASE_AUTHORED')


def calibrate_items():
    """Seed grip transforms from the current ADS animation and attachment setup.

    These are editable starting values, not a geometry-dependent auto fitter.
    Current four weapons have no actual Grip socket (the Grip bone is ignored
    by PDWorldItemActor), so their actor is directly attached to the holder socket.
    """
    assert not unreal.EditorAssetLibrary.does_asset_exist('/Game/PADO/MHC/Rig/ABP_PDMetaHuman_PostProcess'), \
        'Use the visible-body grip fitting workflow; source-pose calibration would replace the fitted targets.'
    mesh = unreal.load_asset(MESH)
    options = unreal.AnimPoseEvaluationOptions(optional_skeletal_mesh=mesh)
    samples = {
        'Rifle': '/Game/PADO/Player/Anims/UEFN/Rifle/UEFN_MF_Rifle_Idle_ADS',
        'Pistol': '/Game/PADO/Player/Anims/UEFN/Pistol/UEFN_MF_Pistol_Idle_ADS'}
    result = {}
    for name in ('AssaultRifle', 'Pistol', 'Shotgun', 'SniperRifle'):
        definition = unreal.load_asset('/Game/PADO/Item/Definition/DA_Item_' + name)
        p = definition.presentation
        seq = unreal.load_asset(samples['Pistol' if name == 'Pistol' else 'Rifle'])
        assert seq, name
        pose = unreal.AnimPoseExtensions.get_anim_pose_at_time(seq, 0.0, options)
        left = unreal.AnimPoseExtensions.get_bone_pose(pose, 'hand_l', unreal.AnimPoseSpaces.WORLD)
        holder = unreal.AnimPoseExtensions.get_socket_pose(pose, p.holder_socket_name_override, unreal.AnimPoseSpaces.WORLD)
        assert p.holder_socket_name_override in unreal.AnimPoseExtensions.get_socket_names(pose), name
        weapon = unreal.MathLibrary.compose_transforms(p.mesh_relative_transform, holder)
        ik = p.hand_ik
        for field, value in {
            'enabled': True, 'left_hand_socket': 'None',
            'left_hand_target': unreal.MathLibrary.make_relative_transform(left, weapon),
            'left_hand_weight': 1.0, 'right_hand_weight': 0.0,
        }.items():
            ik.set_editor_property(field, value)
        p.set_editor_property('hand_ik', ik)
        definition.set_editor_property('presentation', p)
        assert unreal.EditorAssetLibrary.save_loaded_asset(definition, False)
        result[name] = str(ik.left_hand_target)
    (BACKUP.parent / 'Calibration.json').write_text(json.dumps(result, indent=2), encoding='utf-8')
    print('ITEMS_CALIBRATED', result)
