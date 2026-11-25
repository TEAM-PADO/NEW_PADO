# 약탈자 메타휴먼을 만든다(승인안: Docs/약탈자 프로토타입 작업 승인안.md). 에디터(GUI)에서 실행:
#   콘솔 `py ".../Scripts/CreateRaiderMetaHuman.py" <종류> [reset] [open]`
#     종류: boss(기본, MHC_Raider) / grunt(MHC_RaiderGrunt)
#     reset → 기존 캐릭터를 지우고 프리셋에서 다시 만든 뒤 적용, open → 적용 후 MetaHuman Creator 편집기로 연다(눈으로 확인)
# - 필요: 엔진에 MetaHuman Creator Core Data(Launcher 5.8 옵션). 프리셋·머리카락은 그 안의 Optional 콘텐츠를 쓴다.
# - 황무지 약탈자 스타일(특정 배우·캐릭터를 따라 하지 않음).
#   boss(폭발물 투척 엘리트): Victor 프리셋, 그을리고 거친 피부, 긴 헝클어진 머리, 덥수룩한 수염, 티셔츠 + 카고 바지.
#   grunt(잡몹): Orlando 프리셋(마른 젊은 남성), 민머리·수염 없음, 먼지 낀 피부, 상의 없음 + 카고 바지.
#     얼굴 문신 6종은 조립 뒤 얼굴 재질 인스턴스로 바꾼다(메시·리그·조립은 1개).
# - 텍스처 원본 받기·자동 리깅(Epic 계정)·조립은 생김새 확정 뒤 따로 한다.
# - MHC_*.uasset은 팀 .gitignore 대상(조립 결과물만 커밋).
import sys
import traceback
import unreal

TAG = "[RaiderMH]"
GROOMS = "/MetaHumanCharacter/Optional/Grooms/Bindings"
# 의상은 체형에 맞춰 변형되는 아웃핏 에셋(WI_OA_*, Outfits 칸)을 쓴다. 단, 조립을 Medium으로 하면 의상 뒤쪽이 깨지므로
# Scripts/BuildRaiderMetaHuman.py를 high로 조립한다. 다른 사람 몸에 맞춘 스켈레탈 메시 의상(WI_SKM_*, 예: 브루노 의상)은
# 움직일 때 허벅지·팔이 드러나서 쓰지 않는다.
OUTFIT = "/Game/PADO/MHC/Outfit"
NONE = None  # 칸을 비운다(예: 민머리)
VARIANTS = {
    "boss": {
        "path": "/Game/PADO/MHC/Raider/MHC_Raider",
        "preset": "/MetaHumanCharacter/Optional/Presets/Victor",
        "single": {
            "Hair": f"{GROOMS}/Hair/WI_Hair_L_MessyClumps",
            "Beard": f"{GROOMS}/Beards/WI_Beard_L_Messy",
            "Eyebrows": f"{GROOMS}/Eyebrows/WI_Eyebrows_L_Scraggly",
            "SkeletalMesh": NONE,
        },
        "multi": {"Outfits": [f"{OUTFIT}/WI_OA_Tshirt_Tucked", f"{OUTFIT}/WI_OA_Pants_Cargo"]},
        "skin": {"u": 0.62, "v": 0.68, "roughness": 1.25},
        "redness": {"nose": 0.7, "cheeks": 0.66, "forehead": 0.62, "ears": 0.64},
    },
    "grunt": {
        "path": "/Game/PADO/MHC/Raider/MHC_RaiderGrunt",
        "preset": "/MetaHumanCharacter/Optional/Presets/Orlando",
        "single": {"Hair": NONE, "Beard": NONE, "Mustache": NONE, "Eyebrows": f"{GROOMS}/Eyebrows/WI_Eyebrows_M_Thin", "SkeletalMesh": NONE},
        "multi": {"Outfits": [f"{OUTFIT}/WI_OA_Pants_Cargo"]},
        "skin": {"u": 0.55, "v": 0.6, "roughness": 1.3, "show_top_underwear": False},
        "redness": {"nose": 0.62, "cheeks": 0.58, "forehead": 0.6, "scalp": 0.62, "ears": 0.6},
    },
}
assets = unreal.EditorAssetLibrary
subsystem = unreal.get_editor_subsystem(unreal.MetaHumanCharacterEditorSubsystem)


def release(character):
    # UE 5.8: MetaHuman Creator 편집기를 스크립트로 닫거나(close_all_editors_for_asset), 열린 편집기의 편집 상태를 풀면
    # (remove_object_to_edit) 편집기가 비고 닫을 때 에디터가 크래시한다. 편집 중이면 멈추고 탭을 직접 닫게 한다.
    # 이 스크립트는 끝날 때 편집 상태를 스스로 풀므로, 편집 중이면 MetaHuman Creator 탭이 열려 있는 것이다.
    if subsystem.is_object_added_for_editing(character):
        raise RuntimeError(f"{character.get_name()} is open in MetaHuman Creator: close its tab by hand, then rerun")


def load_or_create(variant, reset):
    path = variant["path"]
    if assets.does_asset_exist(path) and reset:
        release(assets.load_asset(path))
        assets.delete_asset(path)
    if not assets.does_asset_exist(path):
        if not assets.duplicate_asset(variant["preset"], path):
            raise RuntimeError(f"duplicate {variant['preset']} failed (Core Data installed?)")
    return assets.load_asset(path)


def apply_skin(character, variant):
    settings = character.get_editor_property("skin_settings")
    skin = settings.get_editor_property("skin")
    for key, value in variant["skin"].items():
        skin.set_editor_property(key, value)
    settings.set_editor_property("skin", skin)
    accents = settings.get_editor_property("accents")
    for region, redness in variant["redness"].items():
        props = accents.get_editor_property(region)
        props.set_editor_property("redness", redness)
        accents.set_editor_property(region, props)
    settings.set_editor_property("accents", accents)
    subsystem.commit_skin_settings(character, settings)


def add_item(collection, slot, item_path):
    item = assets.load_asset(item_path)
    if not item:
        raise RuntimeError(f"missing wardrobe item {item_path}")
    # 다시 실행할 때 같은 항목이 팔레트에 쌓이지 않게 이미 있으면 그 항목을 쓴다.
    existing = list(collection.get_item_keys_for_wardrobe_item(item))
    return existing[0] if existing else collection.try_add_item_from_wardrobe_item(slot, item)


def apply_wardrobe(character, variant):
    collection = character.get_editor_property("internal_collection")
    instance = collection.get_editor_property("default_instance")
    result = {}
    for slot, item_path in variant["single"].items():
        if item_path is NONE:
            instance.set_single_slot_selection(slot, unreal.MetaHumanPaletteItemKey())
            result[slot] = "none"
            continue
        key = add_item(collection, slot, item_path)
        if key:
            instance.set_single_slot_selection(slot, key)
        result[slot] = bool(key)
    # 여러 개를 고르는 칸(의상): 기존 선택이 겹치지 않게 첫 항목으로 칸을 비우고 나머지를 더한다.
    for slot, items in variant.get("multi", {}).items():
        selected = []
        for index, item_path in enumerate(items):
            key = add_item(collection, slot, item_path)
            if not key:
                selected.append(False)
            elif index == 0:
                instance.set_single_slot_selection(slot, key)
                selected.append(True)
            else:
                selected.append(instance.try_add_slot_selection(unreal.MetaHumanPipelineSlotSelection(slot_name=slot, selected_item=key)))
        result[slot] = selected
    return result


try:
    args = sys.argv[1:]
    name = next((a for a in args if a in VARIANTS), "boss")
    variant = VARIANTS[name]
    character = load_or_create(variant, "reset" in args)
    release(character)
    if not subsystem.try_add_object_to_edit(character):
        raise RuntimeError("try_add_object_to_edit failed")
    apply_skin(character, variant)
    wardrobe = apply_wardrobe(character, variant)
    assets.save_loaded_asset(character, False)
    # 편집 상태를 풀어 둔다(다음 실행·편집기 열기 때 충돌하지 않게).
    subsystem.remove_object_to_edit(character)
    message = f"{TAG} {name} saved preset={variant['preset'].rsplit('/', 1)[1]} wardrobe={wardrobe}"
    if "open" in args:
        message += f" open={unreal.get_editor_subsystem(unreal.AssetEditorSubsystem).open_editor_for_assets([character])}"
    unreal.log(message)
except Exception:
    unreal.log_error(TAG + " " + traceback.format_exc())
