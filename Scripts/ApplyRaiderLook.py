# 조립한 약탈자 메타휴먼을 약탈자 BP에 연결한다(승인안: Docs/약탈자 프로토타입 작업 승인안.md). 에디터(GUI)에서 실행:
#   콘솔 `py ".../Scripts/ApplyRaiderLook.py" <grunt|boss>`
#   grunt → BP_PDRaider(잡몹), boss → BP_PDRaiderBoss(BP_PDRaider 자식, 없으면 만든다. 행동은 아직 잡몹과 같음)
# - 원거리 적 BP(부모, 다른 담당)의 메타휴먼 부품 구조를 그대로 쓰고, 같은 이름 부품의 메시·머리카락만 이 BP에서 덮어쓴다.
#   몸(Body)은 원거리 적의 리타깃 애님 BP(숨은 마네킹 동작을 메타휴먼 몸으로 옮김)를 그대로 쓴다.
# - 원본 BP가 바뀌지 않았는지(더티 아님) 끝에 확인한다.
import sys
import traceback
import unreal

TAG = "[RaiderLook]"
FOLDER = "/Game/PADO/AI/BluePrints/Raider"
PARENT_BP = "/Game/PADO/AI/BluePrints/RangedEnemy/BP_PDRangedEnemy"
LOOKS = {
    "grunt": ("BP_PDRaider", "/Game/PADO/MHC/Raider/Grunt/RaiderGrunt/BP_RaiderGrunt"),
    "boss": ("BP_PDRaiderBoss", "/Game/PADO/MHC/Raider/Boss/RaiderBoss/BP_RaiderBoss"),
}
MESH_PARTS = ("Body", "Face", "SkeletalMesh", "SkeletalMesh1")
GROOM_PARTS = ("Hair", "Eyebrows", "Eyelashes", "Fuzz", "Beard", "Mustache")
assets = unreal.EditorAssetLibrary
subsystem = unreal.get_engine_subsystem(unreal.SubobjectDataSubsystem)
lib = unreal.SubobjectDataBlueprintFunctionLibrary


def part_name(obj):
    return obj.get_name().replace("_GEN_VARIABLE", "")


def components(blueprint, for_blueprint=None):
    """이름 → 컴포넌트 템플릿. for_blueprint를 주면 그 BP가 덮어쓰는 템플릿(부모 원본이 아님)을 돌려준다."""
    result = {}
    for handle in subsystem.k2_gather_subobject_data_for_blueprint(blueprint):
        data = subsystem.k2_find_subobject_data_from_handle(handle)
        obj = lib.get_object_for_blueprint(data, for_blueprint) if for_blueprint else lib.get_object(data)
        if obj and isinstance(obj, unreal.ActorComponent):
            result.setdefault(part_name(obj), obj)
    return result


def ensure_boss_blueprint(name):
    path = f"{FOLDER}/{name}"
    if not assets.does_asset_exist(path):
        factory = unreal.BlueprintFactory()
        factory.set_editor_property("parent_class", unreal.load_class(None, f"{FOLDER}/BP_PDRaider.BP_PDRaider_C"))
        unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, FOLDER, unreal.Blueprint, factory)
    return assets.load_asset(path)


try:
    look = next((a for a in sys.argv[1:] if a in LOOKS), "grunt")
    target_name, assembled_path = LOOKS[look]
    target = ensure_boss_blueprint(target_name) if look == "boss" else assets.load_asset(f"{FOLDER}/{target_name}")
    source = components(assets.load_asset(assembled_path))
    parts = components(target, target)
    changed = {}
    for name in MESH_PARTS:
        comp = parts.get(name)
        if not isinstance(comp, unreal.SkeletalMeshComponent):
            continue
        src = source.get(name)
        mesh = src.get_skinned_asset() if isinstance(src, unreal.SkeletalMeshComponent) else None
        comp.set_editor_property("skeletal_mesh_asset", mesh)
        changed[name] = mesh.get_name() if mesh else None
    for name in GROOM_PARTS:
        comp = parts.get(name)
        if not isinstance(comp, unreal.GroomComponent):
            continue
        src = source.get(name)
        groom = src.get_editor_property("groom_asset") if src else None
        binding = src.get_editor_property("binding_asset") if src else None
        comp.set_editor_property("groom_asset", groom)
        comp.set_editor_property("binding_asset", binding)
        changed[name] = groom.get_name() if groom else None
    unreal.BlueprintEditorLibrary.compile_blueprint(target)
    target.modify()
    assets.save_loaded_asset(target, False)
    dirty = [p.get_name() for p in unreal.EditorLoadingAndSavingUtils.get_dirty_content_packages()]
    parent_dirty = any(name.endswith("/BP_PDRangedEnemy") or "/RangedEnemy/" in name or "/MHC/RangedEnemy" in name for name in dirty)
    unreal.log(f"{TAG} {look} -> {target_name} parts={changed} parent_dirty={parent_dirty}")
except Exception:
    unreal.log_error(TAG + " " + traceback.format_exc())
