# 일반 좀비 시험 맵 L_Test_OTY를 만든다(기존 개인 시험 맵 이름 규칙 L_Test_<이니셜>).
# 내비메시·엄폐 지형이 있는 AI 시험 맵 L_Test_KSH를 복제하고(원본 수정 없음) 기존 적·보스·아이템을 지운 뒤
# 일반 좀비 3마리와 방해 좀비 1마리, 플레이어에게 소총·예비탄을 주는 시험 지급 액터를 배치한다.
# 이미 있으면 그 맵의 좀비·지급 액터를 지우고 다시 배치한다.
# 실행(에디터 GUI 필요): UnrealEditor PADO.uproject -ExecutePythonScript="Scripts/CreateZombieTestMap.py"
import unreal

SOURCE = "/Game/PADO/Levels/L_Test_KSH"
LEVEL = "/Game/PADO/Levels/L_Test_OTY"
ZOMBIE = "/Game/PADO/AI/BluePrints/Zombie/BP_PDZombie"
DISRUPTOR = "/Game/PADO/AI/BluePrints/Zombie/BP_PDZombie_Disruptor"
REMOVE_CLASS_KEYS = ("PDRangedEnemy", "PDBigOne", "PDBossArena", "PatrolRoute", "WorldItemActor", "PDAICoverPoint", "PDZombie")
# 첫 PlayerStart 기준 상대 위치. 일반 좀비는 정면 둘, 옆 하나를 둬 감지·추적·수색을 따로 볼 수 있게 하고,
# 방해 좀비는 시야(1500cm) 안쪽 정면에 하나 둬 일반 좀비와 속도·외형을 비교한다.
ZOMBIES = ((ZOMBIE, "Zombie_1", unreal.Vector(900.0, 0.0, 0.0)), (ZOMBIE, "Zombie_2", unreal.Vector(1400.0, 500.0, 0.0)),
           (ZOMBIE, "Zombie_3", unreal.Vector(1200.0, -700.0, 0.0)), (DISRUPTOR, "Disruptor_1", unreal.Vector(1300.0, 200.0, 0.0)))
# 소음 구역(첫 PlayerStart 기준 중심·반경)과 생성 포인트. 11-10 PIE 배치값을 상대 위치로 옮겼다.
NOISE_ZONE_CENTER = unreal.Vector(100.0, 1600.0, 0.0)
NOISE_ZONE_EXTENT = unreal.Vector(3500.0, 2900.0, 400.0)
NOISE_SPAWN_POINTS = (("ZombieSpawnPoint_1", unreal.Vector(-3900.0, 2800.0, 0.0)),
                      ("ZombieSpawnPoint_2", unreal.Vector(-3900.0, 400.0, 0.0)))
REPORT = unreal.Paths.project_saved_dir() + "ZombieTestMap.txt"

assets = unreal.EditorAssetLibrary
level_editor = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
actor_subsystem = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
lines = []


def log(text):
    lines.append(text)
    unreal.log(f"[CreateZombieTestMap] {text}")


def ground(world, location):
    start = location + unreal.Vector(0.0, 0.0, 500.0)
    end = location - unreal.Vector(0.0, 0.0, 2000.0)
    hit = unreal.SystemLibrary.line_trace_single(world, start, end, unreal.TraceTypeQuery.TRACE_TYPE_QUERY1,
        False, [], unreal.DrawDebugTrace.NONE, True)
    if hit:
        return hit.to_tuple()[4] + unreal.Vector(0.0, 0.0, 100.0)
    return location


def main():
    # 처음에는 원본을 열어 고친 뒤 새 경로로 저장한다(원본은 저장하지 않는다). 이미 있으면 그 맵을 다시 고친다.
    is_new = not assets.does_asset_exist(LEVEL)
    if not level_editor.load_level(SOURCE if is_new else LEVEL):
        raise RuntimeError("load_level failed")
    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()

    removed = 0
    starts = []
    for actor in actor_subsystem.get_all_level_actors():
        class_name = actor.get_class().get_name()
        if any(key in class_name for key in REMOVE_CLASS_KEYS):
            actor_subsystem.destroy_actor(actor)
            removed += 1
        elif isinstance(actor, unreal.PlayerStart):
            starts.append(actor)
    log(f"removed {removed} actors, player starts {len(starts)}")
    if not starts:
        raise RuntimeError("no PlayerStart")
    origin = starts[0].get_actor_location()
    forward = starts[0].get_actor_forward_vector()
    right = starts[0].get_actor_right_vector()
    log(f"start {origin} forward {forward}")

    for blueprint_path, label, offset in ZOMBIES:
        location = origin + forward * offset.x + right * offset.y
        location = ground(world, location)
        rotation = unreal.MathLibrary.find_look_at_rotation(location, origin)
        rotation = unreal.Rotator(roll=0.0, pitch=0.0, yaw=rotation.yaw)
        zombie = actor_subsystem.spawn_actor_from_class(assets.load_blueprint_class(blueprint_path), location, rotation)
        zombie.set_actor_label(label)
        log(f"{label} at {location}")

    # 클래스 이름에 PDZombie가 들어 있어 위에서 지워지고 여기서 하나만 다시 놓인다.
    loadout = actor_subsystem.spawn_actor_from_class(unreal.PDZombieTestLoadout, origin, unreal.Rotator())
    loadout.set_actor_label("TestLoadout")
    log("test loadout (weapon + reserve ammo) placed")

    # 소음 구역 1개와 생성 포인트 2개. 생성 포인트는 시작 위치에서 30m(플레이어 시야 확인 거리) 넘게 떨어진 내비메시 위에 둔다.
    points = []
    for label, offset in NOISE_SPAWN_POINTS:
        location = ground(world, origin + forward * offset.x + right * offset.y)
        point = actor_subsystem.spawn_actor_from_class(unreal.PDZombieSpawnPoint, location, unreal.Rotator())
        point.set_actor_label(label)
        points.append(point)
    zone_location = origin + forward * NOISE_ZONE_CENTER.x + right * NOISE_ZONE_CENTER.y
    zone = actor_subsystem.spawn_actor_from_class(unreal.PDZombieNoiseZone, zone_location, unreal.Rotator())
    zone.set_actor_label("NoiseZone_Test")
    zone.get_editor_property("bounds").set_editor_property("box_extent", NOISE_ZONE_EXTENT)
    zone.set_editor_property("spawn_points", points)
    log(f"noise zone at {zone_location} with {len(points)} spawn points")

    unreal.SystemLibrary.execute_console_command(world, "BUILDPATHS")
    if is_new:
        if not unreal.EditorLoadingAndSavingUtils.save_map(world, LEVEL):
            raise RuntimeError("save_map failed")
    else:
        level_editor.save_current_level()
    log("saved " + LEVEL)


try:
    main()
except Exception as error:
    log(f"ERROR {error}")
finally:
    with open(REPORT, "w", encoding="utf-8") as report:
        report.write("\n".join(lines))
    unreal.SystemLibrary.quit_editor()
