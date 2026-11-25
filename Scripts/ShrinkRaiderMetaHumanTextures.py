# 약탈자 메타휴먼 조립 결과의 텍스처 원본을 줄여 저장소 용량을 줄인다(2026-11-24, 승인안: Docs/약탈자 프로토타입 작업 승인안.md §21).
# 에디터(GUI)에서 실행: 콘솔 `py ".../Scripts/ShrinkRaiderMetaHumanTextures.py"`. BuildRaiderMetaHuman.py로 다시 조립하면 원래 크기로 돌아오므로 조립 뒤 다시 실행한다.
# - 몸 8K → 4K, 얼굴 LOD1 4K → 2K, 눈·치아 2K → 1K. 메시·의상·재질 참조는 그대로이고 텍스처 원본 크기만 바뀐다.
# - 조립 품질 Medium은 의상 뒤쪽이 깨져서(11-18 확인) High 조립을 유지하고 텍스처만 줄인다.
# - 이미 목표 크기 이하인 텍스처는 건너뛴다(AlreadyDone).
import os
import unreal

ROOTS = ["/Game/PADO/MHC/Raider/Grunt/RaiderGrunt", "/Game/PADO/MHC/Raider/BossMuscular/RaiderBossMuscular"]
RULES = [("Body/Baked/T_Body_SRMF_VT", 4096), ("Body/Baked/T_Body_N_VT", 4096),
         ("Face/Baked/T_Head_LOD1_SRMF_VT", 2048), ("Face/Baked/T_Head_LOD1_N_VT", 2048),
         ("Face/Baked/T_EyeIrisL_BC", 1024), ("Face/Baked/T_EyeIrisR_BC", 1024),
         ("Face/Baked/T_EyeIrisL_N", 1024), ("Face/Baked/T_EyeIrisR_N", 1024),
         ("Face/Baked/T_EyeScleraL_BC", 1024), ("Face/Baked/T_EyeScleraR_BC", 1024),
         ("Face/Baked/T_EyeScleraL_N", 1024), ("Face/Baked/T_EyeScleraR_N", 1024),
         ("Face/Baked/T_Teeth_N", 1024), ("Face/Baked/T_Teeth_SRM", 1024)]
TAG = "[RaiderShrink]"

content = unreal.Paths.project_content_dir()
total_before = total_after = 0
for root in ROOTS:
    for rel, size in RULES:
        path = f"{root}/{rel}"
        texture = unreal.load_asset(path)
        if texture is None:
            unreal.log_warning(f"{TAG} missing {path}")
            continue
        disk = os.path.join(content, path[len("/Game/"):] + ".uasset")
        before = os.path.getsize(disk)
        result = unreal.TextureAssetActionsBlueprintFns.resize_texture_source(texture, size)
        if result == unreal.TextureAssetActionsBlueprintReturn.SUCCESS:
            unreal.EditorAssetLibrary.save_loaded_asset(texture, False)
        after = os.path.getsize(disk)
        total_before += before
        total_after += after
        unreal.log(f"{TAG} {root.rsplit('/', 1)[1]}/{rel.rsplit('/', 1)[1]} {result} "
                   f"{texture.blueprint_get_size_x()}px {before / 1048576:.1f}MB -> {after / 1048576:.1f}MB")
unreal.log(f"{TAG} total {total_before / 1048576:.1f}MB -> {total_after / 1048576:.1f}MB")
