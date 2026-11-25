"""달릴 때 상체에 달리기 동작의 상체(앞 숙임·팔 흔들기)를 섞는다(승인안: 카르카스 근접 몬스터 §27 B).
에디터(GUI)에서 실행: 콘솔 `py ".../Scripts/AddZombieRunUpperBody.py"`. 이미 연결돼 있으면 다시 넣지 않는다.

  상체(대기/좀비 걷기) ─ UpperBody 슬롯 ─ Mirror ─┐
                                                  Two Way Blend(A, B, Alpha = UpperRunAlpha) ─ Inertialization ─ Layered blend
  이동 블렌드스페이스(같은 속도, 동기화 그룹 따름이) ┘

UpperRunAlpha(UPDZombieAnimInstance)는 속도가 UpperRunStartSpeed를 넘으면 오르고 상체 공격 비중만큼 빠진다.
두 번째 블렌드스페이스는 다리 블렌드스페이스(그룹 리더)의 걸음 표시를 따라가 팔 흔들기가 다리와 박자가 맞는다.
자식 ABP_Zombie_Thrower는 그래프를 물려받는다. 엘리트(ABP_Zombie_Elite 사본)는 경로를 인자로 준다:
  py ".../Scripts/AddZombieRunUpperBody.py" /Game/PADO/AI/BluePrints/Zombie/Elite/ABP_Zombie_Elite
"""
import sys
import traceback
import unreal as u

TAG = "[RunUpperBody]"
ABP = sys.argv[1] if len(sys.argv) > 1 else "/Game/PADO/AI/BluePrints/Animations/ABP_Zombie"
GROUP = "ZombieLocomotion"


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


def linked(node):
    return any(p.list_connected_pins() for p in node.list_output_pins())


try:
    bp = u.load_asset(ABP)
    graph = u.BlueprintGraphEditor.get_graph_editor_by_name(bp, "AnimGraph")
    nodes = graph.list_all_nodes()
    players = [n for n in nodes if "BlendSpacePlayer" in n.get_class().get_name()]
    legs = next(n for n in players if linked(n))
    spare = [n for n in players if not linked(n)]
    if not spare:
        u.log(f"{TAG} already present")
    else:
        upper_bs = spare[0]
        mirror = next(n for n in nodes if "Mirror" in n.get_class().get_name())
        target = output_pin(mirror).list_connected_pins()[0]  # Inertialization.Source
        speed_source = pin(legs, "X").list_connected_pins()[0]  # Get Speed
        settings = upper_bs.get_editor_property("node")
        settings.set_editor_property("blend_space", legs.get_editor_property("node").get_editor_property("blend_space"))
        settings.set_editor_property("group_name", GROUP)
        settings.set_editor_property("group_role", u.AnimGroupRole.ALWAYS_FOLLOWER)
        settings.set_editor_property("method", u.AnimSyncMethod.SYNC_GROUP)
        upper_bs.set_editor_property("node", settings)
        x, y = mirror.get_node_pos().x, mirror.get_node_pos().y
        upper_bs.set_node_pos(u.IntPoint(int(x), int(y) + 260))
        blend = graph.create_node_from_name("Animation|Blends|TwoWayBlend", u.Vector2D(x + 300, y), [])
        get_alpha = graph.add_get_member_variable_node("UpperRunAlpha")
        get_alpha.set_node_pos(u.IntPoint(int(x) + 40, int(y) + 180))
        output_pin(mirror).break_pin_links()
        links = {
            "speed->X": speed_source.try_create_connection(pin(upper_bs, "X")),
            "mirror->A": output_pin(mirror).try_create_connection(pin(blend, "A")),
            "run->B": output_pin(upper_bs).try_create_connection(pin(blend, "B")),
            "alpha": output_pin(get_alpha).try_create_connection(pin(blend, "Alpha")),
            "blend->inertialization": output_pin(blend).try_create_connection(target),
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
