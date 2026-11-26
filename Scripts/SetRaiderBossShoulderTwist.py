# 약탈자 보스 화염방사기 자세: 오른 어깨를 뒤로, 왼 어깨를 앞으로(약탈자 승인안 §36).
# 에디터(GUI, PIE 아님)에서 실행: 콘솔 `py ".../Scripts/SetRaiderBossShoulderTwist.py"`. 다시 실행하면 값만 바꾼다.
# - right_yaw: 공용 왼손 리그 뒤 오른쪽 쇄골 회전(몸 공간 Z, 음수 = 앞). AddRaiderBossShoulderAfterRig.py가 만든 노드.
# - left_yaw: 왼쪽 쇄골 회전(양수 = 앞). 리그 앞(오른손 손목 노드 뒤)에 넣어 리그가 왼손을 그 어깨에서 그립으로 다시 푼다.
# - right_pole / left_pole: 팔꿈치 관절 목표(몸 공간 +X 왼쪽, +Y 앞, +Z 위).
import unreal as u

TAG = "[RaiderBossShoulderTwist]"
RIGHT_YAW = globals().get("right_yaw", -14.0)   # §39: 0이면 오른 위팔이 가슴 앞에 4cm 묻힘
LEFT_YAW = globals().get("left_yaw", 30.0)   # §37(가스통 그립)
RIGHT_POLE = globals().get("right_pole", (-150.0, 10.0, 150.0))   # §39
LEFT_POLE = globals().get("left_pole", (100.0, 15.0, 40.0))   # §37
bp = u.load_asset("/Game/PADO/AI/BluePrints/Raider/ABP_RaiderBoss_Flamer")
g = u.BlueprintGraphEditor.get_graph_editor_by_name(bp, "AnimGraph")
cls = lambda n: n.get_class().get_name()
def bone(n):
    node = n.get_editor_property("node")
    key = "ik_bone" if cls(n) == "AnimGraphNode_TwoBoneIK" else "bone_to_modify"
    return str(node.get_editor_property(key).get_editor_property("bone_name"))
nodes = g.list_all_nodes()
find = lambda c, b: [n for n in nodes if cls(n) == c and bone(n) == b]

# 왼쪽 쇄골 노드: 첫 오른손 손목 노드(리그 앞) 바로 뒤.
left_clav = (find("AnimGraphNode_ModifyBone", "clavicle_l") or [None])[0]
if not left_clav:
    wrist = next(n for n in find("AnimGraphNode_ModifyBone", "hand_r")
                 if any(cls(q.get_owning_node()) == "AnimGraphNode_ComponentToLocalSpace" for q in n.find_output_pin("Pose").list_connected_pins()))
    out = wrist.find_output_pin("Pose"); target = out.list_connected_pins()[0]
    pos = wrist.get_node_pos()
    left_clav = g.create_node_from_name("Animation|SkeletalControls|Transform(Modify)Bone", u.Vector2D(pos.x + 150, pos.y - 260), [])
    out.break_pin_links()
    assert out.try_create_connection(left_clav.find_input_pin("ComponentPose")), "wrist -> left clavicle"
    assert left_clav.find_output_pin("Pose").try_create_connection(target), "left clavicle -> to local"
    get = g.add_get_member_variable_node("LeftHandAlpha")
    get.set_node_pos(u.IntPoint(int(pos.x + 110), int(pos.y - 40)))
    assert get.find_output_pin("LeftHandAlpha").try_create_connection(left_clav.find_input_pin("Alpha")), "left clavicle alpha"
    u.log(f"{TAG} added clavicle_l before the weapon hands rig")
n = left_clav.get_editor_property("node")
b = n.get_editor_property("bone_to_modify"); b.set_editor_property("bone_name", "clavicle_l"); n.set_editor_property("bone_to_modify", b)
n.set_editor_property("rotation_mode", u.BoneModificationMode.BMM_ADDITIVE)
n.set_editor_property("rotation_space", u.BoneControlSpace.BCS_COMPONENT_SPACE)
n.set_editor_property("translation_mode", u.BoneModificationMode.BMM_IGNORE)
n.set_editor_property("scale_mode", u.BoneModificationMode.BMM_IGNORE)
left_clav.set_editor_property("node", n)

# 노출된 핀은 노드 속성이 아니라 핀 기본값을 쓴다.
left_clav.find_input_pin("Rotation").set_pin_value("0,%.1f,0" % LEFT_YAW)          # Pitch, Yaw, Roll
# 오른 쇄골은 그립 애님 인스턴스의 RightShoulderRotation에 묶는다(§42: 평소 ShoulderYaw, 돌진 중 ClosingRunShoulderYaw).
# 각도 값은 BP_PDRaiderBoss의 RightHandPose(그립 컴포넌트)에 있다.
rot_pin = find("AnimGraphNode_ModifyBone", "clavicle_r")[0].find_input_pin("Rotation")
if not rot_pin.list_connected_pins():
    get = g.add_get_member_variable_node("RightShoulderRotation")
    p = rot_pin.get_owning_node().get_node_pos(); get.set_node_pos(u.IntPoint(int(p.x - 260), int(p.y + 200)))
    assert get.find_output_pin("RightShoulderRotation").try_create_connection(rot_pin), "bind shoulder rotation"
boss = u.load_asset("/Game/PADO/AI/BluePrints/Raider/BP_PDRaiderBoss")
sub = u.get_engine_subsystem(u.SubobjectDataSubsystem)
for h in sub.k2_gather_subobject_data_for_blueprint(boss):
    o = u.SubobjectDataBlueprintFunctionLibrary.get_object(sub.k2_find_subobject_data_from_handle(h))
    if o and o.get_name().replace("_GEN_VARIABLE", "") == "RightHandPose":
        o.set_editor_property("ShoulderYaw", RIGHT_YAW)
        o.set_editor_property("ClosingRunShoulderYaw", globals().get("run_right_yaw", -34.0))
        u.BlueprintEditorLibrary.compile_blueprint(boss); u.EditorAssetLibrary.save_loaded_asset(boss, False)
for ik in find("AnimGraphNode_TwoBoneIK", "hand_r"):
    ik.find_input_pin("JointTargetLocation").set_pin_value("%.1f,%.1f,%.1f" % tuple(RIGHT_POLE))
for ik in find("AnimGraphNode_TwoBoneIK", "hand_l"):
    ik.find_input_pin("JointTargetLocation").set_pin_value("%.1f,%.1f,%.1f" % tuple(LEFT_POLE))

u.BlueprintEditorLibrary.compile_blueprint(bp)
u.EditorAssetLibrary.save_loaded_asset(bp, False)
u.log(f"{TAG} right clavicle yaw {RIGHT_YAW}, left clavicle yaw {LEFT_YAW}, poles R{RIGHT_POLE} L{LEFT_POLE}; saved {bp.get_name()}")
