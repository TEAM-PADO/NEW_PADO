# 좀비 제자리 회전 동작을 만든다(승인안 §25 3단계). 에디터(GUI)에서 실행한다: 콘솔 `py "…/Scripts/CreateZombieTurnAnims.py"`.
# - 원본: Epic Game Animation Sample의 서서 도는 동작 8개(GASP/Characters/UEFN_Mannequin/Animations/Idle/M_Neutral_Stand_Turn_*).
#   Epic 샘플 콘텐츠라 언리얼 엔진 프로젝트에서 상업용으로 쓸 수 있고 리타깃해도 된다. 원본은 읽기만 한다(다른 담당 영역).
# - IK_Zombie_TurnSource / IK_Zombie_TurnTarget (AI/BluePrints/Animations/Rig): 자동 생성한 리타깃 체인 + 전신 IK.
# - RTG_UEFN_to_Zombie_Turn: 위 두 리그를 잇는 리타기터.
# - Anim_Zombie_Turn_<각도>_<L|R> (AI/BluePrints/Animations/Turn): 좀비 뼈대로 옮긴 회전 동작.
# - ABP_Zombie에 LowerBody 슬롯(다리 쪽), BP_PDZombie.TurnAnims에 동작 8개를 넣는다(C++ 빌드 뒤에 실행).
# 이미 있는 에셋은 다시 만들지 않는다(리타기터를 손본 경우를 지키려고). 다시 만들려면 Turn 폴더의 동작을 지우고 실행한다.
import traceback
import unreal

TAG = "[ZombieTurnAnims]"
RIG_FOLDER = "/Game/PADO/AI/BluePrints/Animations/Rig"
TURN_FOLDER = "/Game/PADO/AI/BluePrints/Animations/Turn"
SOURCE_MESH = "/Game/PADO/GASP/Characters/UEFN_Mannequin/Meshes/SKM_UEFN_Mannequin"
TARGET_MESH = "/Game/Zombie/Meshes/SK_Zombie"
SOURCE_FOLDER = "/Game/PADO/GASP/Characters/UEFN_Mannequin/Animations/Idle"
ANGLES = ("045", "090", "135", "180")
TURN_SLOT = "LowerBody"
assets = unreal.EditorAssetLibrary
asset_tools = unreal.AssetToolsHelpers.get_asset_tools()


def create_rig(name, mesh):
    path = f"{RIG_FOLDER}/{name}"
    if assets.does_asset_exist(path):
        return assets.load_asset(path)
    rig = asset_tools.create_asset(name, RIG_FOLDER, unreal.IKRigDefinition, unreal.IKRigDefinitionFactory())
    controller = unreal.IKRigController.get_controller(rig)
    controller.set_skeletal_mesh(mesh)
    controller.apply_auto_generated_retarget_definition()
    controller.apply_auto_fbik()
    names = [c.get_editor_property("chain_name") for c in controller.get_retarget_chains()]
    chains = [(str(n), str(controller.get_retarget_chain_start_bone(n)), str(controller.get_retarget_chain_end_bone(n))) for n in names]
    unreal.log(f"{TAG} {name}: root={controller.get_retarget_root()} chains={chains} goals={[str(g.goal_name) for g in controller.get_all_goals()]}")
    assets.save_loaded_asset(rig, False)
    return rig


def create_retargeter(source_rig, target_rig, source_mesh, target_mesh):
    name = "RTG_UEFN_to_Zombie_Turn"
    path = f"{RIG_FOLDER}/{name}"
    if assets.does_asset_exist(path):
        return assets.load_asset(path)
    retargeter = asset_tools.create_asset(name, RIG_FOLDER, unreal.IKRetargeter, unreal.IKRetargetFactory())
    controller = unreal.IKRetargeterController.get_controller(retargeter)
    controller.set_ik_rig(unreal.RetargetSourceOrTarget.SOURCE, source_rig)
    controller.set_ik_rig(unreal.RetargetSourceOrTarget.TARGET, target_rig)
    controller.set_preview_mesh(unreal.RetargetSourceOrTarget.SOURCE, source_mesh)
    controller.set_preview_mesh(unreal.RetargetSourceOrTarget.TARGET, target_mesh)
    if controller.get_num_retarget_ops() == 0:
        controller.add_default_ops()
    controller.assign_ik_rig_to_all_ops(unreal.RetargetSourceOrTarget.SOURCE, source_rig)
    controller.assign_ik_rig_to_all_ops(unreal.RetargetSourceOrTarget.TARGET, target_rig)
    controller.auto_map_chains(unreal.AutoMapChainType.FUZZY, True)
    # 두 뼈대의 기본 자세(팔 벌림 등)가 달라도 같은 자세에서 시작하게 맞춘다.
    controller.auto_align_all_bones(unreal.RetargetSourceOrTarget.TARGET)
    ops = [str(controller.get_op_name(i)) for i in range(controller.get_num_retarget_ops())]
    unreal.log(f"{TAG} {name}: ops={ops}")
    assets.save_loaded_asset(retargeter, False)
    return retargeter


def main():
    for folder in (RIG_FOLDER, TURN_FOLDER):
        if not assets.does_directory_exist(folder):
            assets.make_directory(folder)
    source_mesh = assets.load_asset(SOURCE_MESH)
    target_mesh = assets.load_asset(TARGET_MESH)
    source_rig = create_rig("IK_Zombie_TurnSource", source_mesh)
    target_rig = create_rig("IK_Zombie_TurnTarget", target_mesh)
    retargeter = create_retargeter(source_rig, target_rig, source_mesh, target_mesh)
    wanted = []
    for angle in ANGLES:
        for side in ("L", "R"):
            if assets.does_asset_exist(f"{TURN_FOLDER}/Anim_Zombie_Turn_{angle}_{side}"):
                continue
            source = f"{SOURCE_FOLDER}/M_Neutral_Stand_Turn_{angle}_{side}"
            data = assets.find_asset_data(source)
            if not data.is_valid():
                raise RuntimeError(f"source animation not found: {source}")
            wanted.append(data)
    if wanted:
        made = unreal.IKRetargetBatchOperation.duplicate_and_retarget(
            wanted, source_mesh, target_mesh, retargeter, "M_Neutral_Stand_", "Anim_Zombie_", "", "", TURN_FOLDER, False, False, False)
        for data in made:
            animation = data.get_asset()
            assets.save_loaded_asset(animation, False)
            unreal.log(f"{TAG} made {animation.get_path_name()} length={animation.get_play_length():.2f}")
    unreal.log(f"{TAG} done: {[str(p) for p in assets.list_assets(TURN_FOLDER, False)]}")


try:
    main()
except Exception:
    unreal.log_error(TAG + " " + traceback.format_exc())


def add_turn_slot():
    """ABP_Zombie의 다리 쪽(상하체 섞기 전 기본 자세)에 LowerBody 슬롯을 넣는다. 회전 동작은 이 슬롯에서 재생되어
    다리와 골반만 움직이고 상체는 좀비 동작을 유지한다. 이미 있으면 그대로 둔다."""
    abp = assets.load_asset("/Game/PADO/AI/BluePrints/Animations/ABP_Zombie")
    anim = unreal.BlueprintGraphEditor.get_graph_editor_by_name(abp, "AnimGraph")
    nodes = anim.list_all_nodes()

    def pin(node, name):
        for candidate in node.list_all_pins():
            if str(candidate.get_pin_name()) == name:
                return candidate
        raise RuntimeError(f"{node.get_name()} has no pin {name}")

    for node in nodes:
        if "Slot" in node.get_class().get_name():
            if str(node.get_editor_property("node").get_editor_property("slot_name")) == TURN_SLOT:
                unreal.log(f"{TAG} ABP_Zombie already has slot {TURN_SLOT}")
                return
    layered = next(n for n in nodes if "LayeredBoneBlend" in n.get_class().get_name())
    base_input = pin(layered, "BasePose")
    sources = base_input.list_connected_pins()
    if len(sources) != 1:
        raise RuntimeError("ABP_Zombie layered blend base input changed; expected one source")
    slot_type = next(t for t in anim.list_available_nodes([]) if "slot'defaultslot'" in t.lower())
    slot = anim.create_node_from_name(slot_type, unreal.Vector2D(-650, -150), [])
    settings = slot.get_editor_property("node")
    settings.set_editor_property("slot_name", TURN_SLOT)
    slot.set_editor_property("node", settings)
    base_input.break_pin_links()
    if not sources[0].try_create_connection(pin(slot, "Source")):
        raise RuntimeError("connect lower body pose -> LowerBody slot failed")
    if not pin(slot, "Pose").try_create_connection(base_input):
        raise RuntimeError("connect LowerBody slot -> layered blend base failed")
    unreal.BlueprintEditorLibrary.compile_blueprint(abp)
    problems = [n.get_name() for n in anim.list_nodes_with_errors()]
    if problems:
        raise RuntimeError(f"ABP_Zombie compile errors: {problems}")
    assets.save_loaded_asset(abp)
    # 컴파일 때 슬롯 노드가 스켈레톤에 슬롯 이름을 등록한다.
    assets.save_loaded_asset(unreal.load_asset("/Game/Zombie/Meshes/SKEL_Zombie"), True)
    unreal.log(f"{TAG} ABP_Zombie: added slot {TURN_SLOT} on the lower body pose")


def assign_turn_anims():
    """BP_PDZombie의 TurnAnims에 회전 동작 8개를 넣는다(방해·투척 좀비 BP는 물려받는다)."""
    blueprint = assets.load_asset("/Game/PADO/AI/BluePrints/Zombie/BP_PDZombie")
    default_object = unreal.get_default_object(unreal.BlueprintEditorLibrary.generated_class(blueprint))
    anims = [assets.load_asset(f"{TURN_FOLDER}/Anim_Zombie_Turn_{angle}_{side}") for angle in ANGLES for side in ("L", "R")]
    if any(a is None for a in anims):
        raise RuntimeError("turn animations missing; run main() first")
    for animation in anims:
        # 루트를 고정해 다리만 제자리에서 딛게 한다. 몸은 서버가 같은 회전 곡선으로 돌린다.
        if not animation.get_editor_property("enable_root_motion") or not animation.get_editor_property("force_root_lock"):
            animation.modify()
            animation.set_editor_property("enable_root_motion", True)
            animation.set_editor_property("force_root_lock", True)
            assets.save_loaded_asset(animation, False)
    blueprint.modify()
    default_object.set_editor_property("turn_anims", anims)
    unreal.BlueprintEditorLibrary.compile_blueprint(blueprint)
    assets.save_loaded_asset(blueprint, False)
    unreal.log(f"{TAG} BP_PDZombie.TurnAnims = {[a.get_name() for a in anims]}")


try:
    add_turn_slot()
    assign_turn_anims()
except Exception:
    unreal.log_error(TAG + " " + traceback.format_exc())
