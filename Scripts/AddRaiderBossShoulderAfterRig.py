# 약탈자 보스: 공용 왼손 리그(CR_PDMetaHumanWeaponHands) 뒤에서 오른쪽 쇄골을 앞으로 내밀고, 오른손을 같은 목표·회전으로
# 다시 맞춘다(약탈자 승인안 §35). 리그 앞에서 쇄골을 돌리면 리그가 오른팔을 다시 풀며 되돌려서 효과가 없었다.
# 에디터(GUI, PIE 아님)에서 실행: 콘솔 `py ".../Scripts/AddRaiderBossShoulderAfterRig.py"`. 이미 있으면 각도만 바꾼다.
# protraction_yaw: 몸 컴포넌트 공간 Z축 회전(음수 = 오른 어깨가 앞으로).
import unreal as u

TAG = "[RaiderBossShoulderAfterRig]"
YAW = globals().get("protraction_yaw", 0.0)   # §36: -18 → 0(SetRaiderBossShoulderTwist.py)
RIGHT_POLE = u.Vector(-100.0, 20.0, 125.0)
bp = u.load_asset("/Game/PADO/AI/BluePrints/Raider/ABP_RaiderBoss_Flamer")
g = u.BlueprintGraphEditor.get_graph_editor_by_name(bp, "AnimGraph")
nodes = g.list_all_nodes()
cls = lambda n: n.get_class().get_name()
def field(n, *path):
    v = n.get_editor_property("node")
    for p in path: v = v.get_editor_property(p)
    return str(v)
clav = next((n for n in nodes if cls(n) == "AnimGraphNode_ModifyBone" and field(n, "bone_to_modify", "bone_name") == "clavicle_r"), None)
# 앞선 시도가 중간에 멈춰 남긴 노드(이름 없는 뼈)를 치우고, 왼팔 IK를 공용 리그 쪽 변환 노드에 다시 잇는다.
orphans = [n for n in nodes if (cls(n) == "AnimGraphNode_ModifyBone" and field(n, "bone_to_modify", "bone_name") in ("", "None"))
           or (cls(n) == "AnimGraphNode_TwoBoneIK" and field(n, "ik_bone", "bone_name") in ("", "None"))
           or (cls(n) == "K2Node_VariableGet" and not any(p.list_connected_pins() for p in n.list_output_pins()))]
if orphans or (clav and not any(cls(n) == "K2Node_VariableGet" and "RightHandPosition" in str(n.get_node_title()) and
                                  any(p.list_connected_pins() for p in n.list_output_pins()) for n in nodes if n not in orphans and False)):
    pass
if orphans:
    if clav: orphans.append(clav)
    left_ik = next(n for n in nodes if cls(n) == "AnimGraphNode_TwoBoneIK" and field(n, "ik_bone", "bone_name") == "hand_l")
    to_cs = next(n for n in nodes if cls(n) == "AnimGraphNode_LocalToComponentSpace" and
                 any("Control Rig" in str(q.get_owning_node().get_node_title()) for q in n.find_input_pin("LocalPose").list_connected_pins()))
    g.remove_nodes(orphans)
    left_ik.find_input_pin("ComponentPose").break_pin_links()
    to_cs.find_output_pin("ComponentPose").try_create_connection(left_ik.find_input_pin("ComponentPose"))
    clav = None
    nodes = g.list_all_nodes()
    u.log(f"{TAG} cleaned up {len(orphans)} unfinished nodes")
if not clav:
    left_ik = next(n for n in nodes if cls(n) == "AnimGraphNode_TwoBoneIK" and field(n, "ik_bone", "bone_name") == "hand_l")
    left_in = left_ik.find_input_pin("ComponentPose")
    source = left_in.list_connected_pins()[0]
    pos = left_ik.get_node_pos()
    clav = g.create_node_from_name("Animation|SkeletalControls|Transform(Modify)Bone", u.Vector2D(pos.x - 900, pos.y + 260), [])
    ik_r = g.create_node_from_name("Animation|SkeletalControls|TwoBoneIK", u.Vector2D(pos.x - 600, pos.y + 260), [])
    wrist = g.create_node_from_name("Animation|SkeletalControls|Transform(Modify)Bone", u.Vector2D(pos.x - 300, pos.y + 260), [])
    left_in.break_pin_links()
    assert source.try_create_connection(clav.find_input_pin("ComponentPose"))
    assert clav.find_output_pin("Pose").try_create_connection(ik_r.find_input_pin("ComponentPose"))
    assert ik_r.find_output_pin("Pose").try_create_connection(wrist.find_input_pin("ComponentPose"))
    assert wrist.find_output_pin("Pose").try_create_connection(left_in)
    get_pos = g.add_get_member_variable_node("RightHandPosition")
    get_rot = g.add_get_member_variable_node("RightWristRotation")
    get_pos.set_node_pos(u.IntPoint(int(pos.x - 800), int(pos.y + 480)))
    get_rot.set_node_pos(u.IntPoint(int(pos.x - 500), int(pos.y + 480)))
    assert get_pos.find_output_pin("RightHandPosition").try_create_connection(ik_r.find_input_pin("EffectorLocation")), "bind effector"
    assert get_rot.find_output_pin("RightWristRotation").try_create_connection(wrist.find_input_pin("Rotation")), "bind wrist"
    n = ik_r.get_editor_property("node")
    b = n.get_editor_property("ik_bone"); b.set_editor_property("bone_name", "hand_r"); n.set_editor_property("ik_bone", b)
    n.set_editor_property("effector_location_space", u.BoneControlSpace.BCS_COMPONENT_SPACE)
    n.set_editor_property("joint_target_location_space", u.BoneControlSpace.BCS_COMPONENT_SPACE)
    n.set_editor_property("joint_target_location", RIGHT_POLE)
    n.set_editor_property("allow_stretching", False)
    ik_r.set_editor_property("node", n)
    n = wrist.get_editor_property("node")
    b = n.get_editor_property("bone_to_modify"); b.set_editor_property("bone_name", "hand_r"); n.set_editor_property("bone_to_modify", b)
    n.set_editor_property("rotation_mode", u.BoneModificationMode.BMM_REPLACE)
    n.set_editor_property("rotation_space", u.BoneControlSpace.BCS_COMPONENT_SPACE)
    n.set_editor_property("translation_mode", u.BoneModificationMode.BMM_IGNORE)
    n.set_editor_property("scale_mode", u.BoneModificationMode.BMM_IGNORE)
    wrist.set_editor_property("node", n)
    u.log(f"{TAG} added shoulder + right hand re-solve after the weapon hands rig")
n = clav.get_editor_property("node")
b = n.get_editor_property("bone_to_modify"); b.set_editor_property("bone_name", "clavicle_r"); n.set_editor_property("bone_to_modify", b)
n.set_editor_property("rotation_mode", u.BoneModificationMode.BMM_ADDITIVE)
n.set_editor_property("rotation_space", u.BoneControlSpace.BCS_COMPONENT_SPACE)
n.set_editor_property("translation_mode", u.BoneModificationMode.BMM_IGNORE)
n.set_editor_property("scale_mode", u.BoneModificationMode.BMM_IGNORE)
n.set_editor_property("rotation", u.Rotator(0.0, 0.0, YAW))
clav.set_editor_property("node", n)
# 회전·관절 목표가 핀으로 노출돼 있으면 핀 기본값이 쓰인다(노드 속성은 무시됨) → 핀 값에 넣는다.
clav.find_input_pin("Rotation").set_pin_value("0,%.1f,0" % YAW)           # Pitch, Yaw, Roll
for node_ in g.list_all_nodes():
    if node_.get_class().get_name() == "AnimGraphNode_TwoBoneIK":
        pin = node_.find_input_pin("JointTargetLocation")
        if pin and not pin.list_connected_pins() and field(node_, "ik_bone", "bone_name") == "hand_r":
            pin.set_pin_value("%.1f,%.1f,%.1f" % (RIGHT_POLE.x, RIGHT_POLE.y, RIGHT_POLE.z))
# 그립이 없을 때(애니메이션 BP 미리보기 등) 원래 오른손 노드처럼 꺼지도록 Alpha를 RightHandAlpha에 잇는다.
# 이게 없으면 목표 (0,0,0)으로 팔을 발 쪽으로 당긴다.
def bind_alpha(n, var):
    pin = n.find_input_pin("Alpha")
    if not pin or pin.list_connected_pins(): return
    get = g.add_get_member_variable_node(var)
    p = n.get_node_pos(); get.set_node_pos(u.IntPoint(int(p.x - 40), int(p.y + 300)))
    assert get.find_output_pin(var).try_create_connection(pin), "bind alpha " + var
for n in g.list_all_nodes():
    c = cls(n)
    if c == "AnimGraphNode_ModifyBone" and field(n, "bone_to_modify", "bone_name") in ("clavicle_r", "hand_r"): bind_alpha(n, "RightHandAlpha")
    elif c == "AnimGraphNode_TwoBoneIK" and field(n, "ik_bone", "bone_name") == "hand_r": bind_alpha(n, "RightHandAlpha")
u.BlueprintEditorLibrary.compile_blueprint(bp)
u.EditorAssetLibrary.save_loaded_asset(bp, False)
u.log(f"{TAG} clavicle_r yaw {YAW}; saved {bp.get_name()}")
