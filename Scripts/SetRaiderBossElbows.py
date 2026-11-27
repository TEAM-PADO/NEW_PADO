# 약탈자 보스 화염방사기 자세의 팔꿈치 방향을 정한다(약탈자 승인안 §35).
# 에디터(GUI, PIE 아님)에서 실행: 콘솔 `py ".../Scripts/SetRaiderBossElbows.py"`
# - 오른팔: 기존 Two Bone IK(hand_r)의 관절 목표.
# - 왼팔: 공용 왼손 Control Rig(CR_PDMetaHumanWeaponHands, 수정 안 함) 바로 뒤에 Two Bone IK(hand_l)를 넣어,
#   왼손은 리그가 놓은 자리·방향 그대로 두고 팔꿈치만 다시 잡는다(없으면 추가, 있으면 값만 바꿈).
# - 관절 목표는 몸(Body) 컴포넌트 공간: +X = 보스 왼쪽, +Y = 앞, +Z = 위(발바닥 기준).
import unreal as u

TAG = "[RaiderBossElbows]"
RIGHT_POLE = u.Vector(*globals().get("right_pole", (-100.0, 20.0, 100.0)))   # §46: 높이 125 → 100(팔꿈치 덜 들림). §36
LEFT_POLE = u.Vector(*globals().get("left_pole", (100.0, 15.0, 40.0)))   # §37
bp = u.load_asset("/Game/PADO/AI/BluePrints/Raider/ABP_RaiderBoss_Flamer")
g = u.BlueprintGraphEditor.get_graph_editor_by_name(bp, "AnimGraph")

def ik_bone(n):
    return str(n.get_editor_property("node").get_editor_property("ik_bone").get_editor_property("bone_name"))

nodes = g.list_all_nodes()
right = next(n for n in nodes if n.get_class().get_name() == "AnimGraphNode_TwoBoneIK" and ik_bone(n) == "hand_r")
left = next((n for n in nodes if n.get_class().get_name() == "AnimGraphNode_TwoBoneIK" and ik_bone(n) == "hand_l"), None)
# 앞선 시도에서 연결 없이 남은 빈 IK 노드가 있으면 그것을 쓴다.
left = left or next((n for n in nodes if n.get_class().get_name() == "AnimGraphNode_TwoBoneIK" and ik_bone(n) in ("", "None")), None)
if not left or not left.find_input_pin("ComponentPose").list_connected_pins():
    rigs = [n for n in nodes if n.get_class().get_name() == "AnimGraphNode_ControlRig"]
    hands = next(n for n in rigs if "WeaponHands" in n.get_editor_property("node").export_text())
    fingers = next(n for n in rigs if n is not hands)
    out = hands.find_output_pin("Pose")
    finger_in = fingers.find_input_pin("Source")
    pos = hands.get_node_pos()
    if not left:
        left = g.create_node_from_name("Animation|SkeletalControls|TwoBoneIK", u.Vector2D(pos.x + 520, pos.y + 220), [])
    to_cs = g.create_node_from_name("Animation|ConvertSpaces|LocalToComponent", u.Vector2D(pos.x + 300, pos.y + 220), [])
    to_ls = g.create_node_from_name("Animation|ConvertSpaces|ComponentToLocal", u.Vector2D(pos.x + 780, pos.y + 220), [])
    out.break_pin_links(); finger_in.break_pin_links()
    assert out.try_create_connection(to_cs.find_input_pin("LocalPose")), "hands rig -> to component"
    assert to_cs.find_output_pin("ComponentPose").try_create_connection(left.find_input_pin("ComponentPose")), "to component -> left IK"
    assert left.find_output_pin("Pose").try_create_connection(to_ls.find_input_pin("ComponentPose")), "left IK -> to local"
    assert to_ls.find_output_pin("Pose").try_create_connection(finger_in), "to local -> fingers rig"
    u.log(f"{TAG} added left elbow IK after the weapon hands rig")

node = right.get_editor_property("node")
node.set_editor_property("joint_target_location", RIGHT_POLE)
right.set_editor_property("node", node)

node = left.get_editor_property("node")
bone = node.get_editor_property("ik_bone"); bone.set_editor_property("bone_name", "hand_l"); node.set_editor_property("ik_bone", bone)
target = node.get_editor_property("effector_target")
tb = target.get_editor_property("bone_reference"); tb.set_editor_property("bone_name", "hand_l"); target.set_editor_property("bone_reference", tb)
target.set_editor_property("use_socket", False)
node.set_editor_property("effector_target", target)
node.set_editor_property("effector_location_space", u.BoneControlSpace.BCS_BONE_SPACE)   # 왼손 자기 자리 = 리그가 놓은 곳
node.set_editor_property("effector_location", u.Vector(0, 0, 0))
node.set_editor_property("take_rotation_from_effector_space", True)                      # 왼손 방향도 그대로
node.set_editor_property("allow_stretching", False)
node.set_editor_property("joint_target_location_space", u.BoneControlSpace.BCS_COMPONENT_SPACE)
node.set_editor_property("joint_target_location", LEFT_POLE)
left.set_editor_property("node", node)

# 관절 목표가 노드의 핀으로 노출돼 있으면 노드 속성이 아니라 핀 기본값을 쓴다 → 핀 값에도 넣는다.
for n in g.list_all_nodes():
    if n.get_class().get_name() != "AnimGraphNode_TwoBoneIK": continue
    pin = n.find_input_pin("JointTargetLocation")
    if pin and not pin.list_connected_pins():
        pole = LEFT_POLE if ik_bone(n) == "hand_l" else RIGHT_POLE
        pin.set_pin_value("%.1f,%.1f,%.1f" % (pole.x, pole.y, pole.z))

# 왼팔 IK는 왼손 그립이 있을 때만 켠다(원래 왼손 리그와 같은 LeftHandAlpha).
alpha = left.find_input_pin("Alpha")
if alpha and not alpha.list_connected_pins():
    get = g.add_get_member_variable_node("LeftHandAlpha")
    p = left.get_node_pos(); get.set_node_pos(u.IntPoint(int(p.x - 40), int(p.y + 300)))
    assert get.find_output_pin("LeftHandAlpha").try_create_connection(alpha), "bind left alpha"

u.BlueprintEditorLibrary.compile_blueprint(bp)
u.EditorAssetLibrary.save_loaded_asset(bp, False)
u.log(f"{TAG} right pole {RIGHT_POLE}, left pole {LEFT_POLE}; saved {bp.get_name()}")

# 왼손 그립 y만 옮기는 옛 설정(§35). §37부터 왼손은 가스통을 쥔다(SetRaiderBossLeftGripCanister.py) — left_grip_y를 줄 때만 실행.
LEFT_GRIP_Y = globals().get("left_grip_y")
boss = u.load_asset("/Game/PADO/AI/BluePrints/Raider/BP_PDRaiderBoss")
sub = u.get_engine_subsystem(u.SubobjectDataSubsystem)
for h in sub.k2_gather_subobject_data_for_blueprint(boss):
    o = u.SubobjectDataBlueprintFunctionLibrary.get_object(sub.k2_find_subobject_data_from_handle(h))
    if LEFT_GRIP_Y is not None and o and o.get_name().replace("_GEN_VARIABLE", "") == "LeftHandGrip":
        loc = o.get_editor_property("relative_location")
        o.set_editor_property("relative_location", u.Vector(loc.x, LEFT_GRIP_Y, loc.z))
        u.BlueprintEditorLibrary.compile_blueprint(boss)
        u.EditorAssetLibrary.save_loaded_asset(boss, False)
        u.log(f"{TAG} LeftHandGrip = ({loc.x}, {LEFT_GRIP_Y}, {loc.z}); saved {boss.get_name()}")
        break
