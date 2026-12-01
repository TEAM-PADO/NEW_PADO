# 정조준 도트 조준선 에셋을 만든다(한 번). 에디터 콘솔: py "C:/Unreal Project/NEW_PADO/Scripts/WeaponFactory/MakeRedDot.py"
#   M_PD_RedDot : 빛나는 점(무광·반투명, 깊이 무시 → 조준경 렌즈에 가리지 않음). 값: DotColor, Intensity, DotRadius(판 대비 0~0.5), Hardness
#   SM_PD_RedDotQuad : 판(기본 1.5cm 정사각형, 소켓 X축을 바라보는 면 = 눈 쪽). 1인칭 조준 Trait의 Parts로 Reticle 소켓에 붙인다.
import unreal as u
D = "/Game/PADO/Item/Sight"; MAT = D + "/M_PD_RedDot"; QUAD = D + "/SM_PD_RedDotQuad"
SIZE = globals().get("dot_quad_size", 1.5)
at = u.AssetToolsHelpers.get_asset_tools(); mel = u.MaterialEditingLibrary; eal = u.EditorAssetLibrary

if not eal.does_asset_exist(MAT):
    m = at.create_asset("M_PD_RedDot", D, u.Material, u.MaterialFactoryNew())
    m.set_editor_property("blend_mode", u.BlendMode.BLEND_TRANSLUCENT)
    m.set_editor_property("shading_model", u.MaterialShadingModel.MSM_UNLIT)
    m.set_editor_property("two_sided", True)
    m.set_editor_property("disable_depth_test", True)
    m.set_editor_property("translucency_pass", u.MaterialTranslucencyPass.MTP_AFTER_MOTION_BLUR)   # 빠른 회전 때 모션 블러·잔상으로 번지지 않게
    m.set_editor_property("enable_responsive_aa", True)
    tc = mel.create_material_expression(m, u.MaterialExpressionTextureCoordinate, -900, 0)
    c2 = mel.create_material_expression(m, u.MaterialExpressionConstant2Vector, -900, 120)
    c2.set_editor_property("r", 0.5); c2.set_editor_property("g", 0.5)
    rad = mel.create_material_expression(m, u.MaterialExpressionScalarParameter, -900, 240)
    rad.set_editor_property("parameter_name", "DotRadius"); rad.set_editor_property("default_value", 0.12)
    hard = mel.create_material_expression(m, u.MaterialExpressionScalarParameter, -900, 360)
    hard.set_editor_property("parameter_name", "Hardness"); hard.set_editor_property("default_value", 0.6)
    sm = mel.create_material_expression(m, u.MaterialExpressionSphereMask, -600, 120)
    mel.connect_material_expressions(tc, "", sm, "A"); mel.connect_material_expressions(c2, "", sm, "B")
    mel.connect_material_expressions(rad, "", sm, "Radius"); mel.connect_material_expressions(hard, "", sm, "Hardness")
    col = mel.create_material_expression(m, u.MaterialExpressionVectorParameter, -600, -160)
    col.set_editor_property("parameter_name", "DotColor"); col.set_editor_property("default_value", u.LinearColor(1.0, 0.02, 0.02, 1.0))
    inten = mel.create_material_expression(m, u.MaterialExpressionScalarParameter, -600, -40)
    inten.set_editor_property("parameter_name", "Intensity"); inten.set_editor_property("default_value", 20.0)
    mul = mel.create_material_expression(m, u.MaterialExpressionMultiply, -300, -100)
    mel.connect_material_expressions(col, "", mul, "A"); mel.connect_material_expressions(inten, "", mul, "B")
    mel.connect_material_property(mul, "", u.MaterialProperty.MP_EMISSIVE_COLOR)
    mel.connect_material_property(sm, "", u.MaterialProperty.MP_OPACITY)
    mel.recompile_material(m); eal.save_loaded_asset(m, False)
    u.log("[RedDot] material created")
mat = u.load_asset(MAT)

# 십자 조준선(배율 조준경용): 256 PNG(검은 가는 십자 + 가운데 빨간 점, 투명 배경) → T_PD_Crosshair, 재질 M_PD_Crosshair, 판 SM_PD_CrosshairQuad(2.4cm)
import struct, zlib, os
CT = D + "/T_PD_Crosshair"; CM = D + "/M_PD_Crosshair"; CQ = D + "/SM_PD_CrosshairQuad"
if not eal.does_asset_exist(CT):
    N = 256; c = N / 2.0; rows = bytearray()
    for y in range(N):
        rows.append(0)
        for x in range(N):
            dx, dy = abs(x + 0.5 - c), abs(y + 0.5 - c); r = (dx * dx + dy * dy) ** 0.5
            px = (0, 0, 0, 0)
            if r < 4.5: px = (255, 20, 20, 255)                                   # 가운데 빨간 점
            elif (dx < 1.2 or dy < 1.2) and r > 9 and r < N * 0.48:               # 가는 십자(가운데는 비움)
                px = (5, 5, 5, 255 if (dx < 2.6 and dy > 70) or (dy < 2.6 and dx > 70) or r < 70 else 235)
            elif (dx < 2.6 and dy > 70 and dy < N * 0.48) or (dy < 2.6 and dx > 70 and dx < N * 0.48):  # 바깥쪽은 굵게
                px = (5, 5, 5, 255)
            rows += bytes(px)
    ch = lambda t, d: struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xffffffff)
    png = b"\x89PNG\r\n\x1a\n" + ch(b"IHDR", struct.pack(">IIBBBBB", N, N, 8, 6, 0, 0, 0)) + ch(b"IDAT", zlib.compress(bytes(rows), 6)) + ch(b"IEND", b"")
    tmp = os.path.join(u.Paths.project_saved_dir(), "WFIcon", "T_PD_Crosshair.png").replace("\\", "/"); os.makedirs(os.path.dirname(tmp), exist_ok=True); open(tmp, "wb").write(png)
    task = u.AssetImportTask(); task.filename = tmp; task.destination_path = D; task.destination_name = "T_PD_Crosshair"; task.automated = True; task.replace_existing = True
    at.import_asset_tasks([task]); eal.save_asset(CT, False)
if not eal.does_asset_exist(CM):
    cm = at.create_asset("M_PD_Crosshair", D, u.Material, u.MaterialFactoryNew())
    cm.set_editor_property("blend_mode", u.BlendMode.BLEND_TRANSLUCENT); cm.set_editor_property("shading_model", u.MaterialShadingModel.MSM_UNLIT)
    cm.set_editor_property("two_sided", True); cm.set_editor_property("disable_depth_test", True)
    cm.set_editor_property("translucency_pass", u.MaterialTranslucencyPass.MTP_AFTER_MOTION_BLUR); cm.set_editor_property("enable_responsive_aa", True)
    ts = mel.create_material_expression(cm, u.MaterialExpressionTextureSampleParameter2D, -600, 0)
    ts.set_editor_property("parameter_name", "Reticle"); ts.set_editor_property("texture", u.load_asset(CT))
    ci = mel.create_material_expression(cm, u.MaterialExpressionScalarParameter, -600, 250)
    ci.set_editor_property("parameter_name", "Intensity"); ci.set_editor_property("default_value", 3.0)
    cmul = mel.create_material_expression(cm, u.MaterialExpressionMultiply, -300, 0)
    mel.connect_material_expressions(ts, "RGB", cmul, "A"); mel.connect_material_expressions(ci, "", cmul, "B")
    mel.connect_material_property(cmul, "", u.MaterialProperty.MP_EMISSIVE_COLOR)
    mel.connect_material_property(ts, "A", u.MaterialProperty.MP_OPACITY)
    mel.recompile_material(cm); eal.save_loaded_asset(cm, False)
    u.log("[RedDot] crosshair material created")
# 렌즈 속 확대 재질: 확대 장면(ScopeTexture, 실행 중 렌더 타깃) + 원형 잘라내기 + 가장자리 어둡게. 렌즈 원판(BuildWFGun.py)에 입힌다.
PM = D + "/M_PD_ScopePIP"
if not eal.does_asset_exist(PM):
    pm = at.create_asset("M_PD_ScopePIP", D, u.Material, u.MaterialFactoryNew())
    pm.set_editor_property("blend_mode", u.BlendMode.BLEND_MASKED); pm.set_editor_property("shading_model", u.MaterialShadingModel.MSM_UNLIT)
    pm.set_editor_property("two_sided", True)
    tx = mel.create_material_expression(pm, u.MaterialExpressionTextureSampleParameter2D, -700, 0)
    tx.set_editor_property("parameter_name", "ScopeTexture"); tx.set_editor_property("texture", u.load_asset("/Engine/EngineResources/Black"))
    tc2 = mel.create_material_expression(pm, u.MaterialExpressionTextureCoordinate, -1000, 300)
    cc = mel.create_material_expression(pm, u.MaterialExpressionConstant2Vector, -1000, 420); cc.set_editor_property("r", 0.5); cc.set_editor_property("g", 0.5)
    # 렌즈 원판(append_disc를 세운 것)은 U가 위쪽, V가 오른쪽이라 확대 화면 좌표 = (V, 1-U)로 돌려 읽는다
    mr = mel.create_material_expression(pm, u.MaterialExpressionComponentMask, -1250, 100); mr.set_editor_property("r", True); mr.set_editor_property("g", False); mr.set_editor_property("b", False); mr.set_editor_property("a", False)
    mg2 = mel.create_material_expression(pm, u.MaterialExpressionComponentMask, -1250, 200); mg2.set_editor_property("r", False); mg2.set_editor_property("g", True); mg2.set_editor_property("b", False); mg2.set_editor_property("a", False)
    mel.connect_material_expressions(tc2, "", mr, ""); mel.connect_material_expressions(tc2, "", mg2, "")
    om = mel.create_material_expression(pm, u.MaterialExpressionOneMinus, -1100, 100); mel.connect_material_expressions(mr, "", om, "")
    ap = mel.create_material_expression(pm, u.MaterialExpressionAppendVector, -950, 150); mel.connect_material_expressions(mg2, "", ap, "A"); mel.connect_material_expressions(om, "", ap, "B")
    mel.connect_material_expressions(ap, "", tx, "UVs")
    rim = mel.create_material_expression(pm, u.MaterialExpressionSphereMask, -700, 300)
    mel.connect_material_expressions(tc2, "", rim, "A"); mel.connect_material_expressions(cc, "", rim, "B")
    rr = mel.create_material_expression(pm, u.MaterialExpressionConstant, -1000, 540); rr.set_editor_property("r", 0.5)
    rh = mel.create_material_expression(pm, u.MaterialExpressionConstant, -1000, 640); rh.set_editor_property("r", 0.8)
    mel.connect_material_expressions(rr, "", rim, "Radius"); mel.connect_material_expressions(rh, "", rim, "Hardness")
    cut = mel.create_material_expression(pm, u.MaterialExpressionSphereMask, -700, 520)
    mel.connect_material_expressions(tc2, "", cut, "A"); mel.connect_material_expressions(cc, "", cut, "B")
    rc = mel.create_material_expression(pm, u.MaterialExpressionConstant, -1000, 760); rc.set_editor_property("r", 0.5)
    hc = mel.create_material_expression(pm, u.MaterialExpressionConstant, -1000, 860); hc.set_editor_property("r", 1.0)
    mel.connect_material_expressions(rc, "", cut, "Radius"); mel.connect_material_expressions(hc, "", cut, "Hardness")
    br = mel.create_material_expression(pm, u.MaterialExpressionScalarParameter, -700, -200); br.set_editor_property("parameter_name", "Brightness"); br.set_editor_property("default_value", 1.0)
    # 캡처는 톤매핑 전 HDR 장면 색이라 그대로 쓴다(지수 1). 화면 톤매핑을 한 번만 거쳐 렌즈 밖과 색이 맞는다
    gm_ = mel.create_material_expression(pm, u.MaterialExpressionConstant, -700, -320); gm_.set_editor_property("r", 1.0)
    pw = mel.create_material_expression(pm, u.MaterialExpressionPower, -550, 0); mel.connect_material_expressions(tx, "RGB", pw, "Base"); mel.connect_material_expressions(gm_, "", pw, "Exp")
    m1 = mel.create_material_expression(pm, u.MaterialExpressionMultiply, -400, 0); mel.connect_material_expressions(pw, "", m1, "A"); mel.connect_material_expressions(rim, "", m1, "B")
    m2 = mel.create_material_expression(pm, u.MaterialExpressionMultiply, -200, 0); mel.connect_material_expressions(m1, "", m2, "A"); mel.connect_material_expressions(br, "", m2, "B")
    mel.connect_material_property(m2, "", u.MaterialProperty.MP_EMISSIVE_COLOR)
    mel.connect_material_property(cut, "", u.MaterialProperty.MP_OPACITY_MASK)
    mel.recompile_material(pm); eal.save_loaded_asset(pm, False)
    u.log("[RedDot] scope PIP material created")

cdm = u.DynamicMesh()
u.GeometryScript_Primitives.append_rectangle_xy(cdm, u.GeometryScriptPrimitiveOptions(), u.Transform(u.Vector(0, 0, 0), u.Rotator(roll=0, pitch=90, yaw=0), u.Vector(1, 1, 1)), 2.4, 2.4, 0, 0)
if eal.does_asset_exist(CQ):
    cq = u.load_asset(CQ); u.GeometryScript_AssetUtils.copy_mesh_to_static_mesh(cdm, cq, u.GeometryScriptCopyMeshToAssetOptions(), u.GeometryScriptMeshWriteLOD())
else:
    o2 = u.GeometryScriptCreateNewStaticMeshAssetOptions(); o2.enable_collision = False
    cq, _ = u.GeometryScript_NewAssetUtils.create_new_static_mesh_asset_from_mesh(cdm, CQ, o2)
cq.set_material(0, u.load_asset(CM)); eal.save_loaded_asset(cq, False)

# 조준경 렌즈 유리:거의 투명한 옅은 색(무광·반투명). BuildWFGun.py가 조준경 렌즈 칸에 넣는다.
LENS = D + "/M_PD_SightLens"
if not eal.does_asset_exist(LENS):
    g = at.create_asset("M_PD_SightLens", D, u.Material, u.MaterialFactoryNew())
    g.set_editor_property("blend_mode", u.BlendMode.BLEND_TRANSLUCENT)
    g.set_editor_property("shading_model", u.MaterialShadingModel.MSM_UNLIT)
    g.set_editor_property("two_sided", True)
    tint = mel.create_material_expression(g, u.MaterialExpressionVectorParameter, -500, 0)
    tint.set_editor_property("parameter_name", "LensTint"); tint.set_editor_property("default_value", u.LinearColor(0.35, 0.55, 0.5, 1.0))
    op = mel.create_material_expression(g, u.MaterialExpressionScalarParameter, -500, 200)
    op.set_editor_property("parameter_name", "LensOpacity"); op.set_editor_property("default_value", 0.06)
    mel.connect_material_property(tint, "", u.MaterialProperty.MP_EMISSIVE_COLOR)
    mel.connect_material_property(op, "", u.MaterialProperty.MP_OPACITY)
    mel.recompile_material(g); eal.save_loaded_asset(g, False)
    u.log("[RedDot] lens material created")

dm = u.DynamicMesh()
# XY 평면(법선 +Z)을 Y축으로 90도 돌려 법선이 X축(소켓 앞뒤)이 되게 한다
xf = u.Transform(u.Vector(0, 0, 0), u.Rotator(roll=0, pitch=90, yaw=0), u.Vector(1, 1, 1))
u.GeometryScript_Primitives.append_rectangle_xy(dm, u.GeometryScriptPrimitiveOptions(), xf, SIZE, SIZE, 0, 0)
if eal.does_asset_exist(QUAD):
    sm_asset = u.load_asset(QUAD)
    u.GeometryScript_AssetUtils.copy_mesh_to_static_mesh(dm, sm_asset, u.GeometryScriptCopyMeshToAssetOptions(), u.GeometryScriptMeshWriteLOD())
else:
    opts = u.GeometryScriptCreateNewStaticMeshAssetOptions(); opts.enable_collision = False
    sm_asset, outcome = u.GeometryScript_NewAssetUtils.create_new_static_mesh_asset_from_mesh(dm, QUAD, opts)
sm_asset.set_material(0, mat)
eal.save_loaded_asset(sm_asset, False)
b = sm_asset.get_bounds()
u.log("[RedDot] %s size %.2f cm, bounds extent %s" % (sm_asset.get_path_name(), SIZE, b.box_extent))
