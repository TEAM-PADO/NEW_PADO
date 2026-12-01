import unreal as u
# 정조준 §21 B: 플레이어 메타휴먼 후처리 애니(ABP_PDMetaHuman_PostProcess)에서 손 컨트롤 릭(PDMetaHuman_Hands) 바로 앞에
# 왼손 손가락 자세 층을 넣는다. 에디터(GUI, PIE 아님) 콘솔: py "C:/Unreal Project/NEW_PADO/Scripts/AddLeftHandGripLayer.py"
#   기존 입력 ─► LB(총열 덮개) ─► LB(수직) ─► LB(각진) ─► LB(펌프) ─► LB(권총 받침) ─► LB(전방 받침) ─► PDMetaHuman_Hands.Source
#   LB = Layered blend per bone(왼손 손가락 다섯 뿌리 뼈부터 아래), Blend Poses 0 = A_PD_LeftGrip_<종류> Sequence Evaluator,
#   가중치 = LeftGripWeight_<종류>(UPDMetaHumanAnimInstance가 든 총의 손잡이 하나만 IK 가중치로 채움).
# 'Blend Poses by int'는 파이썬에서 자식 핀을 늘릴 수 없어(AddPinToBlendList 미노출) 기본 핀만 쓰는 사슬로 만든다.
# 이미 넣었으면 아무것도 하지 않는다. 손가락 뼈 이름은 UE5 마네킹·메타휴먼 공통.
TAG = "[LeftGripLayer]"
POST = "/Game/PADO/MHC/Rig/ABP_PDMetaHuman_PostProcess"
GRIPS = ["Handguard", "Vertical", "Angled", "Pump", "PistolSupport", "Forend"]
ROOTS = ["thumb_01_l", "index_metacarpal_l", "middle_metacarpal_l", "ring_metacarpal_l", "pinky_metacarpal_l"]
L = u.BlueprintGraphPinLibrary
bp = u.load_asset(POST)
g = u.BlueprintGraphEditor.get_graph_editor_by_name(bp, "AnimGraph")
nodes = g.list_all_nodes()
cls = lambda n: n.get_class().get_name()
pname = lambda p: str(L.get_pin_name(p))
def pin(node, name, out=False):
    pins = node.list_output_pins() if out else node.list_input_pins()
    p = next((p for p in pins if pname(p) == name), None)
    assert p, "%s has no %s pin %s (has %s)" % (node.get_node_title(), "output" if out else "input", name, [pname(q) for q in pins])
    return p
if any(cls(n) == "AnimGraphNode_LayeredBoneBlend" for n in nodes):
    u.log("%s already in place" % TAG)
else:
    hands = next(n for n in nodes if cls(n) == "AnimGraphNode_ControlRig" and n.get_name() == "PDMetaHuman_Hands")
    src_in = pin(hands, "Source")
    prev = src_in.list_connected_pins()[0]
    pos = hands.get_node_pos()
    L.break_single_pin_link(prev, src_in)
    for i, name in enumerate(GRIPS):
        x = pos.x - 420 * (len(GRIPS) - i); y = pos.y + 300
        lb = g.create_node_from_name("Animation|Blends|Layeredblendperbone", u.Vector2D(x, y), [])
        an = lb.get_editor_property("node")
        setup = an.get_editor_property("layer_setup")
        layer = setup[0] if len(setup) else u.InputBlendPose()
        filters = []
        for b in ROOTS:
            f = u.BranchFilter(); f.set_editor_property("bone_name", b); f.set_editor_property("blend_depth", 0); filters.append(f)
        layer.set_editor_property("branch_filters", filters)
        an.set_editor_property("layer_setup", [layer]); lb.set_editor_property("node", an)
        ev = g.create_node_from_name("Animation|Sequences|SequenceEvaluator", u.Vector2D(x - 200, y + 220), [])
        en = ev.get_editor_property("node")
        en.set_editor_property("sequence", u.load_asset("/Game/PADO/Player/Anims/Grip/A_PD_LeftGrip_" + name))
        en.set_editor_property("explicit_time", 0.0)
        ev.set_editor_property("node", en)
        w = g.add_get_member_variable_node("LeftGripWeight_" + name); w.set_node_pos(u.IntPoint(int(x - 200), int(y + 380)))
        assert L.try_create_connection(prev, pin(lb, "BasePose")), "base %s" % name
        assert L.try_create_connection(pin(ev, "Pose", True), pin(lb, "BlendPoses_0")), "pose %s" % name
        assert L.try_create_connection(pin(w, "LeftGripWeight_" + name, True), pin(lb, "BlendWeights_0")), "weight %s" % name
        prev = pin(lb, "Pose", True)
    assert L.try_create_connection(prev, src_in), "to hands"
    u.log("%s added %d finger layers before %s" % (TAG, len(GRIPS), hands.get_name()))
u.BlueprintEditorLibrary.compile_blueprint(bp)
u.log("%s compiled status %s" % (TAG, bp.get_editor_property("status")))
u.EditorAssetLibrary.save_loaded_asset(bp, False)
