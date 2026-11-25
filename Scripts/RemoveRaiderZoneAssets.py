# 약탈자 구역을 없애고 바스타티야 원거리 적 로직(원본 BP 컨트롤러·StateTree·엄폐 EQS)으로 바꾼다(약탈자 승인안 §41).
# 에디터(GUI, PIE 아님)에서 실행: 콘솔 `py ".../Scripts/RemoveRaiderZoneAssets.py"`. 다시 실행해도 된다.
# - 원본 StateTree(ST_RangedEnemy)는 컨텍스트가 BP_PDRangedEnemyController라서, 약탈자 컨트롤러 BP는 그 BP의 자식이어야 한다
#   (C++ 컨트롤러 클래스를 따로 두면 StateTree가 시작되지 않는다). StateTree·엄폐 EQS·시야는 부모 BP 것을 그대로 쓴다.
# 1) BP_PDRaiderController / BP_PDRaiderBossController → 부모 BP_PDRangedEnemyController, 시야를 부모와 같게.
#    보스는 엄폐 탐색(CoverQuery)을 비워 숨지 않고 "엄폐 실패 → 보이는 적 공격"으로 화염.
# 2) 두 BP의 IsHostile 덮어쓰기 = UPDRaiderStatsComponent::IsHostileForRaider(원본 규칙 + 살아 있는 좀비).
# 3) BP_PDRaider·BP_PDRaiderBoss의 AI 컨트롤러 지정. 4) L_Test_OTY 구역 액터 삭제·배치 인스턴스 정리. 5) 구역 전용 에셋 삭제.
import unreal as u

TAG = "[RaiderZoneRemoval]"
R = "/Game/PADO/AI/BluePrints/"
EAL, BEL = u.EditorAssetLibrary, u.BlueprintEditorLibrary
assert not u.get_editor_subsystem(u.UnrealEditorSubsystem).get_game_world(), "PIE를 끄고 실행"
sub = u.get_engine_subsystem(u.SubobjectDataSubsystem)

def cdo(bp): return u.get_default_object(bp.generated_class())
def save(bp):
    BEL.compile_blueprint(bp); EAL.save_loaded_asset(bp, False)
def perception(bp):
    for h in sub.k2_gather_subobject_data_for_blueprint(bp):
        o = u.SubobjectDataBlueprintFunctionLibrary.get_object(sub.k2_find_subobject_data_from_handle(h))
        if isinstance(o, u.AIPerceptionComponent): return o
def sight(bp): return next(c for c in perception(bp).get_editor_property("senses_config") if isinstance(c, u.AISenseConfig_Sight))

base = u.load_asset(R + "RangedEnemy/BP_PDRangedEnemyController")
base_sight = sight(base)
controllers = {}
for name, no_cover in (("BP_PDRaiderController", False), ("BP_PDRaiderBossController", True)):
    path = R + "Raider/" + name
    bp = u.load_asset(path) if EAL.does_asset_exist(path) else EAL.duplicate_asset(R + "Raider/BP_PDRaiderController", path)
    BEL.reparent_blueprint(bp, base.generated_class())
    BEL.compile_blueprint(bp)
    cdo(bp).set_editor_property("CoverQuery", None if no_cover else cdo(base).get_editor_property("CoverQuery"))
    s = sight(bp)
    for k in ("sight_radius", "lose_sight_radius", "peripheral_vision_angle_degrees"):
        s.set_editor_property(k, base_sight.get_editor_property(k))
    # IsHostile 덮어쓰기: 입력 Candidate → IsHostileForRaider(self, Candidate) → 반환
    if "IsHostile" in [str(g) for g in BEL.list_graph_names(bp)]: BEL.remove_function_graph(bp, "IsHostile")
    BEL.add_function_override(bp, "IsHostile")
    ge = u.BlueprintGraphEditor.get_graph_editor_by_name(bp, "IsHostile")
    nodes = ge.list_all_nodes()
    entry = next(n for n in nodes if n.get_class().get_name() == "K2Node_FunctionEntry")
    ret = next(n for n in nodes if n.get_class().get_name() == "K2Node_FunctionResult")
    call = ge.create_node_from_name("Raider|IsHostileforRaider", u.Vector2D(250, 120), [])
    if not entry.find_output_pin("then").list_connected_pins():
        assert entry.find_output_pin("then").try_create_connection(ret.find_input_pin("execute"))
    assert entry.find_output_pin("Candidate").try_create_connection(call.find_input_pin("Candidate"))
    assert call.find_output_pin("ReturnValue").try_create_connection(ret.find_input_pin("ReturnValue"))
    save(bp)
    controllers[name] = bp
    u.log(f"{TAG} {name}: parent BP_PDRangedEnemyController, cover {'none' if no_cover else 'base'}, IsHostile + zombies")

for pawn, ctrl in (("Raider/BP_PDRaider", "BP_PDRaiderController"), ("Raider/BP_PDRaiderBoss", "BP_PDRaiderBossController")):
    bp = u.load_asset(R + pawn)
    cdo(bp).set_editor_property("ai_controller_class", controllers[ctrl].generated_class())
    save(bp)

level = u.get_editor_subsystem(u.LevelEditorSubsystem)
level.load_level("/Game/PADO/Levels/L_Test_OTY")
actors = u.get_editor_subsystem(u.EditorActorSubsystem)
zone_class = getattr(u, "PDRaiderZone", None)   # 구역 클래스를 지운 뒤에는 없음
removed = fixed = 0
for a in list(actors.get_all_level_actors()):
    if zone_class and isinstance(a, zone_class):
        actors.destroy_actor(a); removed += 1
    elif a.get_class().get_name() in ("BP_PDRaider_C", "BP_PDRaiderBoss_C"):
        boss = "Boss" in a.get_class().get_name()
        a.set_editor_property("ai_controller_class", controllers["BP_PDRaiderBossController" if boss else "BP_PDRaiderController"].generated_class())
        if boss: a.set_editor_property("CoverPoint", None)
        fixed += 1
level.save_current_level()
u.log(f"{TAG} L_Test_OTY: removed zones {removed}, raiders set {fixed}; saved")

for p in ("Raider/BP_PDRaiderTerritoryController", "Raider/ST_RaiderTerritory", "Raider/STT_Raider_ClearHit", "Raider/EQS_RaiderCover"):
    if EAL.does_asset_exist(R + p):
        u.log(f"{TAG} delete {p}: {EAL.delete_asset(R + p)}")
