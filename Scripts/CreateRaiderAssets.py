# 약탈자 프로토타입 에셋을 만든다(승인안: Docs/약탈자 프로토타입 작업 승인안.md). 에디터(GUI)에서 실행: 콘솔 `py ".../Scripts/CreateRaiderAssets.py"`.
# - EQS_RaiderCover: 원거리 적 엄폐 EQS(EQS_RangedEnemyCover) 복사본 + 구역 안 필터(UPDEnvQueryTest_RaiderZone).
#   EQS 그래프 편집기에서 이 에셋을 고쳐 저장하면 필터가 빠질 수 있다 → 이 스크립트를 다시 실행한다.
# - BP_PDRaiderController: BP_PDRangedEnemyController 자식. 엄폐 EQS만 EQS_RaiderCover로 바꾼다.
#   IsHostile 덮어쓰기(APDRaiderZone::IsHostileForRaider 호출)는 파이썬으로 함수 덮어쓰기 그래프를 만들 수 없어
#   MCP BlueprintTools(add_function_graph "IsHostile" + write_graph_dsl)로 붙인다.
# - BP_PDRaider: BP_PDRangedEnemy 자식. 바스타티야 원거리 컨트롤러를 사용하고 장비 묶음을 DA_Raider_Rifle로 바꾼다.
# - BP_PDRaiderController: 약탈자 보스의 구역 기반 행동에 사용한다.
#   DA_Raider_Rifle: 원거리 적 장비 묶음(DA_Vastatia_Tactical_Rifle) 복사본에서 헬멧·조끼·배낭을 뺀 것(소총·탄약 유지).
#   외형(메타휴먼)은 Scripts/ApplyRaiderLook.py가 연결한다.
# 원본(원거리 적, 다른 담당 영역)은 읽기만 한다. 이미 있는 에셋은 다시 만들지 않는다(손으로 고친 그래프·값을 지키려고).
#
# 인자 `camp`: 열린 맵(L_Test_OTY)에 시험 거점을 놓고 맵을 저장한다(같은 이름의 이전 배치는 지우고 다시 놓음).
#   구역 1개(RaiderZone_Test, 시험 맵이 좁아 반지름 25m·경고대 10m·유지 20m), 잡몹 6명(얼굴 문신 1~6), 보스 1명, 엄폐 상자 6개.
import sys
import traceback
import unreal

TAG = "[RaiderAssets]"
FOLDER = "/Game/PADO/AI/BluePrints/Raider"
RANGED = "/Game/PADO/AI/BluePrints/RangedEnemy"
SOURCE_QUERY = "/Game/PADO/AI/EQS/EQS_RangedEnemyCover"
assets = unreal.EditorAssetLibrary
asset_tools = unreal.AssetToolsHelpers.get_asset_tools()


def child_blueprint(name, parent_path):
    path = f"{FOLDER}/{name}"
    if assets.does_asset_exist(path):
        blueprint = assets.load_asset(path)
    else:
        factory = unreal.BlueprintFactory()
        factory.set_editor_property("parent_class", unreal.load_class(None, parent_path))
        blueprint = asset_tools.create_asset(name, FOLDER, unreal.Blueprint, factory)
    unreal.BlueprintEditorLibrary.compile_blueprint(blueprint)
    generated = unreal.BlueprintEditorLibrary.generated_class(blueprint)
    return blueprint, generated, unreal.get_default_object(generated)


def save(asset):
    asset.modify()
    assets.save_loaded_asset(asset, False)


def cover_query():
    path = f"{FOLDER}/EQS_RaiderCover"
    if not assets.does_asset_exist(path):
        assets.duplicate_asset(SOURCE_QUERY, path)
    query = assets.load_asset(path)
    added = unreal.PDEnvQueryTest_RaiderZone.add_to_query(query)
    save(query)
    return query, added


TATTOO = "/Game/PADO/AI/BluePrints/Raider/Tattoo"
FACE_SLOTS = {"head_LOD1_shader_shader": "LOD1", "head_LOD3_shader_shader": "LOD3", "head_LOD57_shader_shader": "LOD57"}


def apply_tattoo(raider, number):
    """배치한 잡몹의 얼굴 피부 재질을 문신 number(1~6) 재질 인스턴스로 바꾼다(레벨 인스턴스 값)."""
    face = next((c for c in raider.get_components_by_class(unreal.SkeletalMeshComponent) if c.get_name() == "Face"), None)
    if not face:
        return False
    for slot, lod in FACE_SLOTS.items():
        face.set_material_by_name(slot, unreal.load_asset(f"{TATTOO}/MI_RaiderGrunt_Face_{lod}_Tattoo0{number}"))
    return True


CAMP_CENTER = unreal.Vector(-14300.0, 0.0, 0.0)
CAMP_PREFIXES = ("RaiderZone_Test", "Raider_", "RaiderCover_")


def place_camp(raider_class):
    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    if world.get_name() != "L_Test_OTY":
        raise RuntimeError(f"open L_Test_OTY first (now {world.get_name()})")
    actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    for actor in actors.get_all_level_actors():
        if actor.get_actor_label().startswith(CAMP_PREFIXES):
            actors.destroy_actor(actor)
    c = CAMP_CENTER
    # 바닥 높이를 찾는다(시작 위치 바닥 윗면은 z≈-1).
    hit = unreal.SystemLibrary.line_trace_single(world, c + unreal.Vector(0, 0, 1000), c - unreal.Vector(0, 0, 1000),
                                                 unreal.TraceTypeQuery.ECC_VISIBILITY, False, [], unreal.DrawDebugTrace.NONE, True)
    floor = hit.to_tuple()[4].z if hit and hit.to_tuple()[0] else 0.0
    zone = actors.spawn_actor_from_class(unreal.PDRaiderZone, unreal.Vector(c.x, c.y, floor), unreal.Rotator(0, 0, 0))
    zone.set_actor_label("RaiderZone_Test")
    zone.set_editor_property("zone_radius", 2500.0)
    zone.set_editor_property("warning_band", 1000.0)
    zone.set_editor_property("engage_keep_distance", 2000.0)
    # set_editor_property가 편집 알림을 보내 구역 표시(구) 크기도 함께 갱신된다.
    # 약탈자는 동쪽(+X, 시작 위치 쪽)을 본다. 잡몹 6명(얼굴 문신 1~6) + 거점 뒤쪽 보스 1명(외형만, 행동은 아직 잡몹과 같음).
    spots = ((-900.0, 600.0), (-900.0, -600.0), (500.0, 1000.0), (500.0, -1000.0), (-200.0, 1600.0), (-200.0, -1600.0))
    for index, (dx, dy) in enumerate(spots):
        raider = actors.spawn_actor_from_class(raider_class, unreal.Vector(c.x + dx, c.y + dy, floor + 100.0), unreal.Rotator(0, 0, 0))
        raider.set_actor_label(f"Raider_{index + 1}")
        apply_tattoo(raider, index + 1)
    boss_class = unreal.load_class(None, f"{FOLDER}/BP_PDRaiderBoss.BP_PDRaiderBoss_C")
    if boss_class:
        actors.spawn_actor_from_class(boss_class, unreal.Vector(c.x - 1600.0, c.y, floor + 100.0), unreal.Rotator(0, 0, 0)).set_actor_label("Raider_Boss")
    cube = unreal.load_asset("/Engine/BasicShapes/Cube")
    for index, (dx, dy, yaw) in enumerate(((150.0, 600.0, 0.0), (150.0, -600.0, 0.0), (-400.0, 0.0, 90.0),
                                           (1000.0, 0.0, 0.0), (-1300.0, 1300.0, 45.0), (-1300.0, -1300.0, -45.0))):
        box = actors.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(c.x + dx, c.y + dy, floor + 60.0), unreal.Rotator(0, 0, yaw))
        box.static_mesh_component.set_static_mesh(cube)
        box.set_actor_scale3d(unreal.Vector(0.6, 2.0, 1.2))
        box.set_actor_label(f"RaiderCover_{index + 1}")
    unreal.EditorLoadingAndSavingUtils.save_current_level()
    return floor


SOURCE_PRESET = "/Game/PADO/AI/BluePrints/DA/DA_Vastatia_Tactical_Rifle"


def raider_preset():
    """원거리 적 장비 묶음 복사본에서 헬멧·조끼·배낭을 뺀다(소총·탄약 유지). 약탈자는 군용 방어구를 입지 않는다."""
    path = f"{FOLDER}/DA_Raider_Rifle"
    if not assets.does_asset_exist(path):
        assets.duplicate_asset(SOURCE_PRESET, path)
    preset = assets.load_asset(path)
    for slot in ("helmet", "vest", "backpack"):
        preset.set_editor_property(slot, None)
    save(preset)
    return preset


def set_component_property(blueprint, component_class, name, value):
    """BP가 물려받은 컴포넌트의 이 BP용 덮어쓰기 템플릿에 값을 넣는다(부모 BP는 그대로)."""
    sub = unreal.get_engine_subsystem(unreal.SubobjectDataSubsystem)
    lib = unreal.SubobjectDataBlueprintFunctionLibrary
    for handle in sub.k2_gather_subobject_data_for_blueprint(blueprint):
        obj = lib.get_object_for_blueprint(sub.k2_find_subobject_data_from_handle(handle), blueprint)
        if obj and obj.get_class().get_name() == component_class:
            obj.set_editor_property(name, value)
            return True
    return False


try:
    query, added = cover_query()
    controller_bp, controller_class, controller_cdo = child_blueprint(
        "BP_PDRaiderController", f"{RANGED}/BP_PDRangedEnemyController.BP_PDRangedEnemyController_C")
    controller_cdo.set_editor_property("cover_query", query)
    save(controller_bp)
    raider_bp, raider_class, raider_cdo = child_blueprint("BP_PDRaider", f"{RANGED}/BP_PDRangedEnemy.BP_PDRangedEnemy_C")
    vastatia_controller_class = unreal.load_class(
        None, f"{RANGED}/BP_PDRangedEnemyController.BP_PDRangedEnemyController_C")
    raider_cdo.set_editor_property("ai_controller_class", vastatia_controller_class)
    preset = raider_preset()
    preset_set = set_component_property(raider_bp, "PDAIEquipmentComponent", "equipment_preset", preset)
    unreal.BlueprintEditorLibrary.compile_blueprint(raider_bp)
    save(raider_bp)
    unreal.log(f"{TAG} preset {preset.get_name()} set={preset_set} weapon={preset.get_editor_property('primary_weapon').get_name()}")
    unreal.log(f"{TAG} done query_filter_added={added} controller={controller_class.get_name()} "
               f"cover_query={controller_cdo.get_editor_property('cover_query').get_name()} "
               f"raider_ai={raider_cdo.get_editor_property('ai_controller_class').get_name()}")
    if len(sys.argv) > 1 and sys.argv[1] == "camp":
        unreal.log(f"{TAG} camp placed (floor z={place_camp(raider_class):.1f})")
except Exception:
    unreal.log_error(TAG + " " + traceback.format_exc())
