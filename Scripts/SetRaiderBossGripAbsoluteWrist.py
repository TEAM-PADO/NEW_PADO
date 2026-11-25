# 약탈자 보스 ABP의 오른손 손목 노드를 몸(컴포넌트) 공간 대체 회전으로 바꾼다(약탈자 승인안 §34).
# 에디터(GUI, PIE 아님)에서 실행: 콘솔 `py ".../Scripts/SetRaiderBossGripAbsoluteWrist.py"`
# - 이후 BP_PDRaiderBoss의 RightHandPose 위치·회전이 그대로 오른손 위치·회전이 된다(뷰포트에서 보이는 대로 편집).
# - joint_target = (x, y, z)를 주면 오른팔 Two Bone IK의 팔꿈치 관절 목표(몸 컴포넌트 공간)도 바꾼다.
import unreal as u

TAG = "[RaiderBossWrist]"
ABP = "/Game/PADO/AI/BluePrints/Raider/ABP_RaiderBoss_Flamer"
bp = u.load_asset(ABP)
graph = u.BlueprintGraphEditor.get_graph_editor_by_name(bp, "AnimGraph")
changed = False
for n in graph.list_all_nodes():
    cls = n.get_class().get_name()
    if cls == "AnimGraphNode_ModifyBone":
        node = n.get_editor_property("node")
        if str(node.get_editor_property("bone_to_modify").get_editor_property("bone_name")) != "hand_r": continue
        node.set_editor_property("rotation_mode", u.BoneModificationMode.BMM_REPLACE)
        node.set_editor_property("rotation_space", u.BoneControlSpace.BCS_COMPONENT_SPACE)
        n.set_editor_property("node", node)
        changed = True
        u.log(f"{TAG} hand_r wrist: replace in component space")
    elif cls == "AnimGraphNode_TwoBoneIK" and "joint_target" in globals():
        node = n.get_editor_property("node")
        node.set_editor_property("joint_target_location", u.Vector(*joint_target))
        n.set_editor_property("node", node)
        changed = True
        u.log(f"{TAG} elbow joint target = {joint_target}")
if changed:
    u.BlueprintEditorLibrary.compile_blueprint(bp)
    u.EditorAssetLibrary.save_loaded_asset(bp, False)
    u.log(f"{TAG} saved {bp.get_name()}")
