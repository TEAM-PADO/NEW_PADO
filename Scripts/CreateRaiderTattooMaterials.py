# 약탈자 잡몹 얼굴 문신 재질을 만든다(승인안: Docs/약탈자 프로토타입 작업 승인안.md). 에디터(GUI)에서 실행:
#   콘솔 `py ".../Scripts/CreateRaiderTattooMaterials.py"`
# 1) 문신 마스크 6장(SourceArt/Raider/Tattoo/T_RaiderTattoo_0N_Mask.png, Scripts/GenerateRaiderTattoos.ps1)을 가져온다.
# 2) 메타휴먼 구운 피부 재질(엔진 M_skin_unified_baked)의 복사본 M_RaiderSkin_Tattoo에 문신 칸을 더한다.
#    재질 속성을 풀어(Break) 기본색만 '문신 색'과 섞고(마스크 R × 문신 진하기) 다시 묶는다(Make). 엔진 원본·팀 공용 재질은 건드리지 않는다.
#    추가 파라미터: Tattoo Mask(텍스처), Tattoo Color(색), Tattoo Opacity(0이면 문신 없음).
# 3) 잡몹 얼굴 재질 인스턴스(High 조립: LOD1, LOD3, LOD5~7)를 문신별로 복사해 새 재질 아래로 옮기고 문신 값을 넣는다.
# 마스크·마스터 재질은 있으면 다시 쓰고, 재질 인스턴스 사본은 조립이 바뀔 수 있어 매번 새로 만든다.
import os
import traceback
import unreal

TAG = "[RaiderTattoo]"
FOLDER = "/Game/PADO/AI/BluePrints/Raider/Tattoo"
SRC_BASE = "/MetaHumanCharacter/Lookdev_UHM/Skin/Materials/M_skin_unified_baked"
SRC_LOD_MI = "/MetaHumanCharacter/Lookdev_UHM/Skin/Materials/Baked/MI_Head_Baked_LOD0_VT"
GRUNT_FACE = "/Game/PADO/MHC/Raider/Grunt/RaiderGrunt/Face/Materials"
MASK_DIR = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()), "SourceArt", "Raider", "Tattoo")
# 문신별 색(선형): 사용자 결정(2026-11-24)으로 6종 모두 같은 검정 잉크색.
COLORS = [(0.012, 0.011, 0.010)] * 6
OPACITY = 1.0
assets = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary


def import_masks():
    tasks = []
    for i in range(1, 7):
        task = unreal.AssetImportTask()
        task.filename = os.path.join(MASK_DIR, f"T_RaiderTattoo_0{i}_Mask.png")
        task.destination_path = FOLDER
        task.destination_name = f"T_RaiderTattoo_0{i}_Mask"
        task.replace_existing = True
        task.automated = True
        task.save = False
        tasks.append(task)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks(tasks)
    masks = []
    for i in range(1, 7):
        tex = assets.load_asset(f"{FOLDER}/T_RaiderTattoo_0{i}_Mask")
        tex.set_editor_property("srgb", False)
        tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_MASKS)
        assets.save_loaded_asset(tex, False)
        masks.append(tex)
    return masks


def make_master(default_mask):
    path = f"{FOLDER}/M_RaiderSkin_Tattoo"
    if not assets.does_asset_exist(path):
        assets.duplicate_asset(SRC_BASE, path)
    mat = assets.load_asset(path)
    if "Tattoo Opacity" in [str(n) for n in mel.get_scalar_parameter_names(mat)]:
        return mat, "exists"
    prop = unreal.MaterialProperty.MP_MATERIAL_ATTRIBUTES
    src = mel.get_material_property_input_node(mat, prop)
    src_out = mel.get_material_property_input_node_output_name(mat, prop)
    x, y = mel.get_material_expression_node_position(src) if src else (0, 0)
    brk = mel.create_material_expression(mat, unreal.MaterialExpressionBreakMaterialAttributes, x + 300, y)
    mk = mel.create_material_expression(mat, unreal.MaterialExpressionMakeMaterialAttributes, x + 900, y)
    ok = mel.connect_material_expressions(src, src_out, brk, mel.get_material_expression_input_names(brk)[0])
    outs = [str(n) for n in mel.get_material_expression_output_names(brk)]
    ins = [str(n) for n in mel.get_material_expression_input_names(mk)]
    linked, missing = 0, []
    for name in outs:
        if name == "BaseColor":
            continue
        if name in ins and mel.connect_material_expressions(brk, name, mk, name):
            linked += 1
        else:
            missing.append(name)
    mask = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSampleParameter2D, x + 300, y + 500)
    mask.set_editor_property("parameter_name", "Tattoo Mask")
    mask.set_editor_property("texture", default_mask)
    mask.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_MASKS)
    color = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, x + 300, y + 750)
    color.set_editor_property("parameter_name", "Tattoo Color")
    color.set_editor_property("default_value", unreal.LinearColor(*COLORS[0], 1.0))
    opacity = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, x + 300, y + 900)
    opacity.set_editor_property("parameter_name", "Tattoo Opacity")
    opacity.set_editor_property("default_value", 0.0)
    for expr in (mask, color, opacity):
        expr.set_editor_property("group", "Tattoo")
    mul = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, x + 600, y + 600)
    lerp = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, x + 700, y + 300)
    links = [
        mel.connect_material_expressions(mask, "R", mul, "A"),
        mel.connect_material_expressions(opacity, "", mul, "B"),
        mel.connect_material_expressions(brk, "BaseColor", lerp, "A"),
        mel.connect_material_expressions(color, "", lerp, "B"),
        mel.connect_material_expressions(mul, "", lerp, "Alpha"),
        mel.connect_material_expressions(lerp, "", mk, "BaseColor"),
        mel.connect_material_property(mk, "", prop),
    ]
    mel.recompile_material(mat)
    assets.save_loaded_asset(mat, False)
    return mat, f"src={src.get_name() if src else None}:{src_out} break_in={ok} linked={linked} missing={missing} links={links}"


def instance(path, source, parent):
    """source를 복사해 parent 아래로 옮긴다. 부모를 바꾸면 기능 스위치(구운 텍스처·가상 텍스처 사용 등) 값이 초기화되므로
    source의 실제 스위치 값을 다시 넣는다(빠지면 피부 텍스처 대신 기본 회색이 나온다)."""
    # 조립을 다시 하면 원본 재질 인스턴스의 텍스처가 바뀌므로 매번 새로 복사한다.
    if assets.does_asset_exist(path):
        assets.delete_asset(path)
    assets.duplicate_asset(source, path)
    mi = assets.load_asset(path)
    mel.set_material_instance_parent(mi, parent)
    src = assets.load_asset(source)
    for name in mel.get_static_switch_parameter_names(src.get_base_material()):
        mel.set_material_instance_static_switch_parameter_value(mi, name, mel.get_material_instance_static_switch_parameter_value(src, name))
    mel.update_material_instance(mi)
    return mi


try:
    masks = import_masks()
    master, graph = make_master(masks[0])
    unreal.log(f"{TAG} master {master.get_name()} {graph}")
    # 조립(High) 얼굴 피부 재질 사슬: 엔진 MI_Head_Baked_LOD0_VT ← LOD1 ← LOD3 ← LOD5~7.
    # 같은 사슬을 복사해 맨 위만 새 재질로 바꾸고, 문신 값은 LOD1 복사본에 넣어 아래 단계가 물려받게 한다.
    for old in ("MI_RaiderSkin_Baked_LOD2_VT",):  # Medium 조립 때 쓰던 사본
        if assets.does_asset_exist(f"{FOLDER}/{old}"):
            assets.delete_asset(f"{FOLDER}/{old}")
    lod_parent = instance(f"{FOLDER}/MI_RaiderSkin_Baked_LOD0_VT", SRC_LOD_MI, master)
    assets.save_loaded_asset(lod_parent, False)
    made = []
    for i in range(1, 7):
        mi1 = instance(f"{FOLDER}/MI_RaiderGrunt_Face_LOD1_Tattoo0{i}", f"{GRUNT_FACE}/MI_Face_Skin_Baked_LOD1_VT", lod_parent)
        mel.set_material_instance_texture_parameter_value(mi1, "Tattoo Mask", masks[i - 1])
        mel.set_material_instance_vector_parameter_value(mi1, "Tattoo Color", unreal.LinearColor(*COLORS[i - 1], 1.0))
        mel.set_material_instance_scalar_parameter_value(mi1, "Tattoo Opacity", OPACITY)
        mel.update_material_instance(mi1)
        assets.save_loaded_asset(mi1, False)
        mi3 = instance(f"{FOLDER}/MI_RaiderGrunt_Face_LOD3_Tattoo0{i}", f"{GRUNT_FACE}/MI_Face_Skin_Baked_LOD3_VT", mi1)
        assets.save_loaded_asset(mi3, False)
        mi57 = instance(f"{FOLDER}/MI_RaiderGrunt_Face_LOD57_Tattoo0{i}", f"{GRUNT_FACE}/MI_Face_Skin_Baked_LOD5to7_VT", mi3)
        assets.save_loaded_asset(mi57, False)
        made.append(mi1.get_name())
    unreal.log(f"{TAG} done instances={made}")
except Exception:
    unreal.log_error(TAG + " " + traceback.format_exc())
