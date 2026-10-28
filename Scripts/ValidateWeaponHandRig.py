"""Focused, transient RigVM pose checks. No PIE or asset writes except a report."""
import json
import math
import unreal
from ConfigureWeaponHandRig import ABP, RIG, MESH, ROOT, checked


def transform_text(t):
    q, p, s = t.rotation, t.translation, t.scale3d
    r = unreal.MathLibrary.quat_rotator(q)
    # RigVMHost's variable setter uses Blueprint property text (FTransform::ToString),
    # rather than the UObject/RigVM pin import format.
    return f'{p.x},{p.y},{p.z}|{r.pitch},{r.yaw},{r.roll}|{s.x},{s.y},{s.z}'


def distance(a, b):
    return math.sqrt(sum((getattr(a, k) - getattr(b, k)) ** 2 for k in ('x', 'y', 'z')))


def run():
    rig_asset = unreal.load_asset(RIG)
    ed = rig_asset.get_editor_asset()
    host = ed.create_rig_vm_host()
    host.request_init()
    assert host.execute('Forwards Solve'), 'Initial VM execution failed'
    h = host.get_hierarchy()
    key = lambda name: unreal.RigElementKey(name=name, type=unreal.RigElementType.BONE)
    curve_key = lambda name: unreal.RigElementKey(name=name, type=unreal.RigElementType.CURVE)
    mesh = unreal.load_asset(MESH)
    seq = unreal.load_asset('/Game/PADO/Player/Anims/UEFN/Rifle/UEFN_MF_Rifle_Idle_ADS')
    pose = unreal.AnimPoseExtensions.get_anim_pose_at_time(seq, 0.0,
        unreal.AnimPoseEvaluationOptions(optional_skeletal_mesh=mesh))
    names = unreal.AnimPoseExtensions.get_bone_names(pose)
    local = {str(n): unreal.AnimPoseExtensions.get_bone_pose(pose, n, unreal.AnimPoseSpaces.LOCAL) for n in names}

    def reset():
        for n, t in local.items():
            h.set_local_transform(key(n), t, False, True, False, False)
        for n in ('DisableLeftHandIK', 'DisableRightHandIK'):
            h.set_curve_value(curve_key(n), 0.0)
        for n in ('LeftHandIKAlpha', 'RightHandIKAlpha'):
            assert host.set_variable_from_string(n, '0.0')
        assert host.set_variable_from_string('RightHandOffset', transform_text(unreal.Transform()))

    reset()
    before = {n: h.get_global_transform(key(n)) for n in local}
    assert host.execute('Forwards Solve')
    zero_error = max(distance(t.translation, h.get_global_transform(key(n)).translation) for n, t in before.items())
    assert zero_error < 0.001, zero_error
    left = before['hand_l']
    right = before['hand_r']
    # A small reachable displacement verifies that the solver actually moves the arm.
    target = unreal.Transform(location=unreal.Vector(left.translation.x + 1.0,
        left.translation.y, left.translation.z + 1.0),
        rotation=unreal.MathLibrary.quat_rotator(left.rotation), scale=unreal.Vector(1, 1, 1))
    relative = unreal.MathLibrary.make_relative_transform(target, right)
    offset = unreal.Transform(location=unreal.Vector(0.5, 0, 0.5))
    assert host.set_variable_from_string('LeftHandTargetRelative', transform_text(relative))
    results = {'zero_weight_max_bone_error_cm': zero_error, 'cases': []}
    for left_alpha, right_alpha, release_l, release_r in [
        (1, 0, 0, 0), (0.5, 0, 0, 0), (1, 1, 0, 0),
        (1, 1, 1, 0), (1, 1, 0, 1), (1, 1, 1, 1)]:
        reset()
        host.set_variable_from_string('LeftHandTargetRelative', transform_text(relative))
        host.set_variable_from_string('RightHandOffset', transform_text(offset))
        host.set_variable_from_string('LeftHandIKAlpha', str(left_alpha))
        host.set_variable_from_string('RightHandIKAlpha', str(right_alpha))
        h.set_curve_value(curve_key('DisableLeftHandIK'), float(release_l))
        h.set_curve_value(curve_key('DisableRightHandIK'), float(release_r))
        assert host.execute('Forwards Solve')
        actual_r = h.get_global_transform(key('hand_r'))
        actual_l = h.get_global_transform(key('hand_l'))
        expected_l = unreal.MathLibrary.compose_transforms(relative, actual_r) if not release_l else left
        expected_r = unreal.MathLibrary.compose_transforms(offset, right) if right_alpha and not release_r else right
        left_error = distance(actual_l.translation, expected_l.translation)
        right_error = distance(actual_r.translation, expected_r.translation)
        if left_alpha == 1:
            assert left_error < 0.1, ('left', left_error)
        else:
            moved = distance(actual_l.translation, left.translation)
            assert 0 < moved < distance(expected_l.translation, left.translation), moved
        assert right_error < 0.1, ('right', right_error)
        for bone in ('root', 'pelvis', 'spine_03', 'spine_05', 'neck_01', 'head', 'foot_l', 'foot_r'):
            assert distance(before[bone].translation, h.get_global_transform(key(bone)).translation) < 0.001, bone
        results['cases'].append({'left_alpha': left_alpha, 'right_alpha': right_alpha,
            'release_left': release_l, 'release_right': release_r,
            'left_error_cm': left_error, 'right_error_cm': right_error})
    graph = checked(unreal.CURemoteLibrary.get_blueprint_graph_data(ABP, 'AnimGraph'))
    results['animgraph_node_count'] = len(graph['nodes'])
    results['rig_nodes'] = len(ed.get_controller().get_graph().get_nodes())
    results['success'] = True
    (ROOT / 'Saved/WeaponHandRig/RigValidation.json').write_text(json.dumps(results, indent=2), encoding='utf-8')
    print(json.dumps(results))
