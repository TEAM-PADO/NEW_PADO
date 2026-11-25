# 약탈자 보스: 도발 가산(AS_RaiderBoss_FlamerTaunt)을 손 IK 뒤(손가락 리그 바로 앞)로 옮긴다(약탈자 승인안 §38).
# 에디터(GUI, PIE 아님)에서 실행: 콘솔 `py ".../Scripts/MoveRaiderBossTauntAfterIK.py"`. 이미 옮겨졌으면 아무것도 안 함.
# 도발이 IK 앞에 있으면 상체가 비틀려 오른 어깨가 뒤로 가는 동안 손은 제자리라, 팔이 다 펴지며 팔꿈치가 몸 안으로 접혔다.
# IK 뒤에 두면 팔·총이 상체와 함께 움직인다.
import unreal as u

TAG = "[RaiderBossTauntAfterIK]"
bp = u.load_asset("/Game/PADO/AI/BluePrints/Raider/ABP_RaiderBoss_Flamer")
g = u.BlueprintGraphEditor.get_graph_editor_by_name(bp, "AnimGraph")
cls = lambda n: n.get_class().get_name()
nodes = g.list_all_nodes()
def seq_name(n):
    try:
        s = n.get_editor_property("node").get_editor_property("sequence"); return s.get_name() if s else ""
    except Exception: return ""
taunt_eval = next(n for n in nodes if cls(n) == "AnimGraphNode_SequenceEvaluator" and seq_name(n) == "AS_RaiderBoss_FlamerTaunt")
taunt_add = taunt_eval.find_output_pin("Pose").list_connected_pins()[0].get_owning_node()
rigs = [n for n in nodes if cls(n) == "AnimGraphNode_ControlRig"]
fingers = next(n for n in rigs if "WeaponHands" not in n.get_editor_property("node").export_text())
finger_in = fingers.find_input_pin("Source")
feeding = finger_in.list_connected_pins()[0].get_owning_node()
if feeding == taunt_add:
    u.log(f"{TAG} already after the IK chain")
else:
    base_src = taunt_add.find_input_pin("Base").list_connected_pins()[0]          # 상체 가산 출력
    out = taunt_add.find_output_pin("Pose")
    first = out.list_connected_pins()[0]                                           # IK 사슬 시작(Local To Component)
    last_out = finger_in.list_connected_pins()[0]                                  # IK 사슬 끝(Component To Local) 출력
    taunt_add.find_input_pin("Base").break_pin_links(); out.break_pin_links(); finger_in.break_pin_links()
    assert base_src.try_create_connection(first), "upper body -> IK chain"
    assert last_out.try_create_connection(taunt_add.find_input_pin("Base")), "IK chain -> taunt"
    assert out.try_create_connection(finger_in), "taunt -> fingers"
    pos = fingers.get_node_pos()
    taunt_add.set_node_pos(u.IntPoint(int(pos.x - 260), int(pos.y + 200)))
    taunt_eval.set_node_pos(u.IntPoint(int(pos.x - 560), int(pos.y + 360)))
    u.log(f"{TAG} moved the taunt additive after the hand IK")
u.BlueprintEditorLibrary.compile_blueprint(bp)
u.EditorAssetLibrary.save_loaded_asset(bp, False)
u.log(f"{TAG} saved {bp.get_name()}")
