"""던져진 좀비가 래그돌에서 일어설 때 쓰는 자세 스냅샷 블렌드를 ABP_Zombie 애님 그래프 맨 끝에 넣는다(승인안: 엘리트 좀비 §10).
에디터(GUI)에서 실행: 콘솔 `py ".../Scripts/AddZombieGetUpSnapshot.py"`. 이미 있으면 다시 넣지 않는다.

  기존 최종 포즈 ─┐
                  Two Way Blend(A, B, Alpha = ThrownSnapshotAlpha) ─ Output Pose
  Pose Snapshot ──┘  (이름 "ThrownGetUp" = UPDZombieAnimInstance::ThrownSnapshotName)

ThrownSnapshotAlpha는 평소 0이라 일반·투척·방해 좀비 동작에 영향이 없다. 던져진 좀비만 일어서는 동안 1→0으로 내려
래그돌 자세를 일어서기 첫 자세로 뼈마다 로컬 회전으로 섞는다(PDZombieThrownComponent::BeginGetUp).
"""
import traceback
import unreal as u

TAG = "[GetUpSnapshot]"
ABP = "/Game/PADO/AI/BluePrints/Animations/ABP_Zombie"


def pin(node, name):
    for p in node.list_all_pins():
        if str(p.get_pin_name()) == name:
            return p
    raise RuntimeError(f"pin {name} not on {node.get_class().get_name()}: {[str(p.get_pin_name()) for p in node.list_all_pins()]}")


def output_pin(node):
    pins = list(node.list_output_pins())
    if not pins:
        raise RuntimeError(f"no output pin on {node.get_class().get_name()}")
    return pins[0]


try:
    bp = u.load_asset(ABP)
    graph = u.BlueprintGraphEditor.get_graph_editor_by_name(bp, "AnimGraph")
    nodes = graph.list_all_nodes()
    if any("AnimGraphNode_PoseSnapshot" in n.get_class().get_name() for n in nodes):
        u.log(f"{TAG} already present")
    else:
        root = next(n for n in nodes if "AnimGraphNode_Root" in n.get_class().get_name())
        result = pin(root, "Result")
        source = result.list_connected_pins()[0]
        x, y = root.get_node_pos().x, root.get_node_pos().y
        # Named snapshot (default mode): the thrown-zombie code writes the lying pose under this name (AddPoseSnapshot).
        snap = graph.create_node_from_name("Animation|Poses|PoseSnapshot", u.Vector2D(x - 560, y + 260), [])
        pin(snap, "SnapshotName").set_pin_value("ThrownGetUp")
        blend = graph.create_node_from_name("Animation|Blends|TwoWayBlend", u.Vector2D(x - 260, y), [])
        get_alpha = graph.add_get_member_variable_node("ThrownSnapshotAlpha")
        get_alpha.set_node_pos(u.IntPoint(int(x) - 560, int(y) + 140))
        result.break_pin_links()
        links = {
            "final->A": source.try_create_connection(pin(blend, "A")),
            "snapshot->B": output_pin(snap).try_create_connection(pin(blend, "B")),
            "alpha": output_pin(get_alpha).try_create_connection(pin(blend, "Alpha")),
            "blend->result": output_pin(blend).try_create_connection(result),
        }
        u.log(f"{TAG} links {links}")
        if not all(links.values()):
            raise RuntimeError("a connection failed")
    u.BlueprintEditorLibrary.compile_blueprint(bp)
    errors = graph.list_nodes_with_errors()
    if errors:
        raise RuntimeError(f"compile errors on {[n.get_node_title() for n in errors]}")
    if not u.EditorAssetLibrary.save_loaded_asset(bp, False):
        raise RuntimeError("save failed")
    u.log(f"{TAG} saved")
except Exception:
    u.log_error(TAG + " " + traceback.format_exc())
