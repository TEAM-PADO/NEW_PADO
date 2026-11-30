"""튜토리얼 컷씬의 무너지는 상자 더미를 Take Recorder로 녹화한다.

대상: L_Tutorial_Basement에서 액터 태그 PDCinematicBoxPile이 붙은 상자들(Movable 스태틱 메시).
푸셔: LS_Tutorial_BoxPush의 보이지 않는 원기둥 BoxPusher. 경로는 그 시퀀스의 트랜스폼 키에서 고친다.

에디터 출력 로그의 Python 입력에서 실행한다.
    py "<프로젝트>/Scripts/CinematicBoxPile.py" record     물리 켜기 → 시뮬레이트 → 녹화 → 푸셔 재생 → 자동 종료 → 물리 끄기
    py "<프로젝트>/Scripts/CinematicBoxPile.py" prepare    녹화 모드만 켠다(Simulate Physics 켬, Start Awake 끔)
    py "<프로젝트>/Scripts/CinematicBoxPile.py" restore    녹화 모드를 끈다
record 뒤에 초를 주면 녹화 길이가 바뀐다(기본 8초).
결과 테이크는 /Game/PADO/Levels/Tutorial/Cinematic/Takes/BoxPile_<번호>에 생긴다. 상자마다 Possessable 바인딩과 트랜스폼 키가 들어간다.

녹화 모드는 저장하지 않는 임시 상태다. 켠 채로 레벨을 저장하지 않는다.
녹화 설정(카운트다운 없음, 소스별 서브시퀀스 없음, 저장 위치)은 이 녹화에만 쓰고 프로젝트 설정은 바꾸지 않는다.
에디터가 뒤에 있어도 녹화가 느려지지 않도록, 녹화 동안만 Use Less CPU when in Background를 끄고 끝나면 되돌린다.
"""
import gc
import sys
import time

import unreal

TAG = unreal.Name("PDCinematicBoxPile")
PUSH_SEQUENCE = "/Game/PADO/Levels/Tutorial/Cinematic/LS_Tutorial_BoxPush"
TAKE_ROOT = "/PADO/Levels/Tutorial/Cinematic"          # /Game 기준
TAKE_DIR = "/Game" + TAKE_ROOT + "/Takes"
SLATE = "BoxPile"
PERF_SETTINGS = "/Script/UnrealEd.Default__EditorPerformanceSettings"
THROTTLE = "bThrottleCPUWhenNotForeground"


def _editor_world():
    return unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()


def _game_world():
    return unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world()


def _boxes(world):
    return list(unreal.GameplayStatics.get_all_actors_with_tag(world, TAG)) if world else []


def _set_physics(simulate, boxes=None):
    boxes = boxes if boxes is not None else _boxes(_editor_world())
    for a in boxes:
        c = a.get_component_by_class(unreal.StaticMeshComponent)
        body = c.get_editor_property("body_instance")
        body.set_editor_property("start_awake", not simulate)   # 맞기 전까지 잠들어 있어야 더미가 혼자 무너지지 않는다
        c.set_editor_property("body_instance", body)
        c.set_simulate_physics(simulate)
    return len(boxes)


def prepare(boxes=None):
    unreal.log("CinematicBoxPile: 녹화 모드 켬 (%d개)" % _set_physics(True, boxes))


def restore(boxes=None):
    unreal.log("CinematicBoxPile: 녹화 모드 끔 (%d개)" % _set_physics(False, boxes))


def _next_take_number():
    names = [unreal.Paths.get_base_filename(p) for p in unreal.EditorAssetLibrary.list_assets(TAKE_DIR, False)] \
        if unreal.EditorAssetLibrary.does_directory_exist(TAKE_DIR) else []
    numbers = [int(n.rsplit("_", 1)[1]) for n in names if n.startswith(SLATE + "_") and n.rsplit("_", 1)[1].isdigit()]
    return max(numbers, default=0) + 1


def _base_sequence():
    """Take Recorder가 새 테이크를 만들 때 복제하는 빈 시퀀스. 패널을 열면 생기는 PendingTake를 쓴다."""
    unreal.TakeRecorderBlueprintLibrary.open_take_recorder_panel()
    for s in unreal.ObjectIterator(unreal.LevelSequence):
        if s.get_outermost().get_name() == "/Temp/TakeRecorder/PendingTake":
            return s
    return None


def _start_take(world, take_number):
    base = _base_sequence()
    if not base:
        raise RuntimeError("Take Recorder의 PendingTake를 찾지 못했다. Take Recorder 창을 한 번 연 뒤 다시 실행한다")
    sources = base.find_or_add_meta_data_by_class(unreal.TakeRecorderSources)
    for old in list(sources.get_sources_copy()):
        sources.remove_source(old)
    for box in _boxes(world):
        src = sources.add_source(unreal.TakeRecorderActorSource)
        src.set_source_actor(box)
        src.set_editor_property("record_type", unreal.TakeRecorderActorRecordType.POSSESSABLE)
        src.set_editor_property("reduce_keys", True)

    meta = base.find_or_add_meta_data_by_class(unreal.TakeMetaData)
    meta.set_slate(SLATE)
    meta.set_take_number(take_number)
    meta.set_frame_rate(unreal.FrameRate(30, 1))
    base.set_display_rate(unreal.FrameRate(30, 1))

    params = unreal.TakeRecorderBlueprintLibrary.get_default_parameters()
    user = params.user
    user.countdown_seconds = 0.0
    params.user = user
    project = params.project
    project.root_take_save_dir = unreal.DirectoryPath(path=TAKE_ROOT)
    project.take_save_dir = "Takes/{slate}_{take}"
    project.record_sources_into_sub_sequences = False
    project.start_at_current_timecode = False     # 테이크가 0프레임에서 시작한다
    params.project = project
    return unreal.TakeRecorderBlueprintLibrary.start_recording(base, sources, meta, params)


def record(seconds=8.0):
    if _game_world():
        unreal.log_error("CinematicBoxPile: 플레이 중에는 시작할 수 없다. 플레이를 끝내고 다시 실행한다.")
        return
    push = unreal.load_asset(PUSH_SEQUENCE)
    if not push:
        unreal.log_error("CinematicBoxPile: 푸셔 시퀀스가 없다: " + PUSH_SEQUENCE)
        return

    editor_boxes = _boxes(_editor_world())        # 플레이 중에는 에디터 월드를 다시 찾지 않는다
    take_number = _next_take_number()             # 에셋 라이브러리는 플레이 중에 동작하지 않는다
    perf = unreal.find_object(None, PERF_SETTINGS)
    state = {"phase": "wait_play", "throttle": perf.get_editor_property(THROTTLE), "started": 0.0, "handle": None,
             "recorder": None, "take": "", "busy": False}
    perf.set_editor_property(THROTTLE, False)
    prepare(editor_boxes)
    unreal.get_editor_subsystem(unreal.LevelEditorSubsystem).editor_play_simulate()

    def end_play():
        if _game_world():
            unreal.get_editor_subsystem(unreal.LevelEditorSubsystem).editor_request_end_play()

    def finish(message, error=False):
        unreal.unregister_slate_post_tick_callback(state["handle"])
        perf.set_editor_property(THROTTLE, state["throttle"])
        restore(editor_boxes)
        (unreal.log_error if error else unreal.log)("CinematicBoxPile: " + message)

    def tick(_delta):
        # 녹화 시작·저장 중에 진행 창이 Slate를 다시 돌려 이 콜백이 겹쳐 불릴 수 있다
        if state["busy"]:
            return
        state["busy"] = True
        try:
            phase = state["phase"]
            world = _game_world()
            if phase == "wait_play":
                if not world or not _boxes(world):
                    return
                state["recorder"] = _start_take(world, take_number)
                if not state["recorder"]:
                    raise RuntimeError("Take Recorder가 녹화를 시작하지 않았다")
                pushers = [a for a in unreal.GameplayStatics.get_all_actors_of_class(world, unreal.LevelSequenceActor)
                           if a.get_sequence() == push]
                if not pushers:
                    raise RuntimeError("지하 레벨에서 LS_Tutorial_BoxPush 액터를 찾지 못했다")
                pushers[0].get_editor_property("sequence_player").play()
                state["started"] = time.time()
                state["phase"] = "recording"
            elif phase == "recording":
                if time.time() - state["started"] < seconds:
                    return
                take = state["recorder"].get_sequence()
                state["take"] = take.get_path_name() if take else ""
                state["recorder"] = None
                state["phase"] = "ending"
                unreal.TakeRecorderBlueprintLibrary.stop_recording()
                gc.collect()
                end_play()
            elif phase == "ending":
                if world:
                    return
                finish("녹화 완료: %s" % (state["take"] or "(테이크 경로 없음)"))
        except Exception as e:
            state["phase"] = "failed"
            state["recorder"] = None
            if unreal.TakeRecorderBlueprintLibrary.is_recording():
                unreal.TakeRecorderBlueprintLibrary.cancel_recording()
            end_play()
            finish("녹화 중 오류: %s" % e, True)
        finally:
            state["busy"] = False

    state["handle"] = unreal.register_slate_post_tick_callback(tick)
    unreal.log("CinematicBoxPile: 시뮬레이트를 시작했다. %.0f초 녹화 후 자동으로 끝난다." % seconds)


if __name__ == "__main__":
    args = sys.argv[1:]
    command = args[0] if args else "record"
    if command == "prepare":
        prepare()
    elif command == "restore":
        restore()
    elif command == "record":
        record(float(args[1]) if len(args) > 1 else 8.0)
    else:
        unreal.log_error("CinematicBoxPile: record | prepare | restore 중 하나를 준다")
