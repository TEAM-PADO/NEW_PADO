# 약탈자 메타휴먼의 고해상도 텍스처 받기 → 자동 리깅 → 조립을 한다(승인안: Docs/약탈자 프로토타입 작업 승인안.md).
# 에디터(GUI)에서 실행: 콘솔 `py ".../Scripts/BuildRaiderMetaHuman.py" <grunt|boss> [textures] [rig] [build]`
#   조립 뒤 Scripts/ShrinkRaiderMetaHumanTextures.py로 텍스처 원본을 줄인다. 옛 boss 조립본(Raider/Boss)은 2026-11-24 삭제, 보스는 BossMuscular를 쓴다.
#   [low|medium|high] 조립 품질(기본 high). 단계를 적지 않으면 세 단계를 모두 한다. 텍스처·리깅은 Epic 클라우드(에디터에서 Epic 계정 로그인 필요), 끝날 때까지 에디터가 멈춘다.
# - 생김새는 Scripts/CreateRaiderMetaHuman.py로 먼저 만든다. 그 캐릭터의 MetaHuman Creator 탭은 직접 닫고 실행한다(스크립트로 닫으면 UE 5.8 크래시).
# - 리그: 관절만(JOINTS_ONLY). 적은 얼굴 표정을 쓰지 않아 블렌드셰이프를 뺀다(용량·비용 절약).
# - 조립: 게임용 Optimized. 품질은 high를 쓴다(Medium은 아웃핏 의상 뒤쪽이 깨짐, 11-18 확인). 출력 /Game/PADO/MHC/Raider/<Grunt|Boss>(팀 규칙: 메타휴먼은 PADO/MHC 아래).
import sys
import time
import traceback
import unreal

TAG = "[RaiderBuild]"
VARIANTS = {
    "grunt": ("/Game/PADO/MHC/Raider/MHC_RaiderGrunt", "/Game/PADO/MHC/Raider/Grunt", "RaiderGrunt"),
    "boss": ("/Game/PADO/MHC/Raider/MHC_Raider", "/Game/PADO/MHC/Raider/Boss", "RaiderBoss"),
}
QUALITY = {"low": unreal.MetaHumanQualityLevel.LOW, "medium": unreal.MetaHumanQualityLevel.MEDIUM, "high": unreal.MetaHumanQualityLevel.HIGH}
assets = unreal.EditorAssetLibrary
subsystem = unreal.get_editor_subsystem(unreal.MetaHumanCharacterEditorSubsystem)


def step(name, fn):
    start = time.time()
    result = fn()
    unreal.log(f"{TAG} {name} done in {time.time() - start:.1f}s result={result}")
    return result


try:
    args = sys.argv[1:]
    variant = next((a for a in args if a in VARIANTS), "grunt")
    steps = [s for s in ("textures", "rig", "build") if s in args] or ["textures", "rig", "build"]
    source, build_path, name = VARIANTS[variant]
    character = assets.load_asset(source)
    # UE 5.8: 열린 MetaHuman Creator 편집기의 편집 상태를 스크립트가 쓰거나 풀면 편집기가 비고 닫을 때 크래시한다.
    # 스크립트들은 끝날 때 편집 상태를 풀어 두므로, 편집 중이면 탭이 열려 있는 것 → 멈추고 탭을 직접 닫게 한다.
    if subsystem.is_object_added_for_editing(character):
        raise RuntimeError(f"{character.get_name()} is open in MetaHuman Creator: close its tab by hand, then rerun")
    if not subsystem.try_add_object_to_edit(character):
        raise RuntimeError("try_add_object_to_edit failed")
    unreal.log(f"{TAG} {variant} start steps={steps} hires={character.get_editor_property('has_high_resolution_textures')} "
               f"can_build={subsystem.can_build_meta_human(character, False)}")
    if "textures" in steps:
        params = unreal.MetaHumanCharacterTextureRequestParams(report_progress=True, blocking=True)
        step("textures", lambda: subsystem.request_texture_sources(character, params))
        unreal.log(f"{TAG} hires={character.get_editor_property('has_high_resolution_textures')}")
    if "rig" in steps:
        params = unreal.MetaHumanCharacterAutoRiggingRequestParams(rig_type=unreal.MetaHumanRigType.JOINTS_ONLY, report_progress=True, blocking=True)
        step("rig", lambda: subsystem.request_auto_rigging(character, params))
    assets.save_loaded_asset(character, False)
    if "build" in steps:
        if not subsystem.can_build_meta_human(character, True):
            raise RuntimeError("character is not ready to build (rig missing?)")
        params = unreal.MetaHumanCharacterEditorBuildParameters(
            pipeline_type=unreal.MetaHumanDefaultPipelineType.OPTIMIZED, pipeline_quality=QUALITY[next((a for a in args if a in QUALITY), "high")],
            absolute_build_path=build_path, name_override=name)
        step("build", lambda: subsystem.build_meta_human(character, params))
        # 조립 결과 폴더만 저장한다. 전체 저장(save_dirty_packages)은 조립이 건드린 다른 사람 에셋(참조한 의상 메시 등)까지 저장한다.
        assets.save_directory(build_path, only_if_is_dirty=True, recursive=True)
        built = assets.list_assets(build_path, True, False)
        unreal.log(f"{TAG} built {len(built)} assets under {build_path}: {[p.rsplit('/', 1)[1] for p in built][:40]}")
    can_build = subsystem.can_build_meta_human(character, False)
    subsystem.remove_object_to_edit(character)
    unreal.log(f"{TAG} {variant} finished can_build={can_build}")
except Exception:
    unreal.log_error(TAG + " " + traceback.format_exc())
