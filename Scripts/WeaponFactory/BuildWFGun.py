# WeaponFactory 부품으로 PADO 플레이어 총 메시를 굽는다(부품 추가·제거·교체는 조립 파일만 고치면 된다).
# 보통은 총 조립 에셋(Content/PADO/Item/WeaponAssembly/DA_WeaponAssembly_*)의 "Build Gun" 버튼으로 실행한다(wf_asset = 에셋 경로).
# 에디터(PIE 아님) 콘솔: py "C:/Unreal Project/NEW_PADO/Scripts/WeaponFactory/BuildWFGun.py"
#   다른 조립 파일: py 콘솔에서 wf_build="C:/.../WFRifle03_Build.json" 를 먼저 지정
#   rifle_pose: true 이고 앞손잡이가 없으면 왼손을 기존 라이플(KS1)과 같은 자리·방향에 둔다(rifle_pose_offset으로 미세 조정, cm 배율 후).
# 조립 파일(JSON):
#   name   : 결과 이름(WFRifle03 → /Game/PADO/Item/Mesh/WFRifle03/SKM_WFRifle03, MI_WFRifle03_*)
#   parts  : 칸별 부품 메시 이름(SK_…, 경로 없이) 또는 null(그 부품 없음).
#            칸: hull(본체, 필수) grip(손잡이) handguard barrel muzzle foregrip(앞손잡이) butt mag_mount mag scope
#   paint  : 모든 부품 첫 재질에 넣을 도색 값(textures/vectors/scalars). null이면 부품 기본 재질.
#   scale  : "auto" = 왼손(KS1 왼손 위치)이 앞손잡이에 오도록 자동, 숫자 = 직접 배율.
#   right_hand : 손잡이 부품 원점 기준 오른손(Grip 소켓) 위치(cm, 배율 전).
#   foregrip_hand : 앞손잡이 원점 기준 왼손 위치(cm, 배율 전). 앞손잡이가 없으면 left_hand_fallback(본체 기준) 사용.
#   lh_rot : 왼손 소켓 회전(roll, pitch, yaw). null이면 KS1 왼손 방향.
# 부품 위치는 부품 소켓 사슬(wf_chain.py) + 예시 BP에서 구한 부품별 보정(WF_PartOffsets.json)으로 정한다.
import unreal as u, json, sys, importlib
HERE = "C:/Unreal Project/NEW_PADO/Scripts/WeaponFactory"
sys.path.insert(0, HERE)
import wf_chain; importlib.reload(wf_chain)
import wf_build; importlib.reload(wf_build)

TAG = "[BuildWFGun]"
B = wf_build.load(globals())   # 총 조립 에셋(wf_asset) 또는 조립 파일(wf_build)
SOCK = json.load(open(HERE + "/WF_PartSockets.json"))
OFFS = json.load(open(HERE + "/WF_PartOffsets.json"))
K = json.load(open("C:/Unreal Project/NEW_PADO/Scripts/WFRifle04_KS1Sockets.json"))
NAME = B["name"]; FOLDER = "/Game/PADO/Item/Mesh/" + NAME; MESH_NAME = "SKM_" + NAME
at = u.AssetToolsHelpers.get_asset_tools(); mel = u.MaterialEditingLibrary; eal = u.EditorAssetLibrary
warnings = []
def warn(m): warnings.append(m); u.log_warning("%s %s" % (TAG, m))

# 부품 이름 → 메시 경로
by_name = {p.split(".")[-1]: p for p in SOCK}
parts = {}
for slot in wf_chain.SLOTS:
    n = B["parts"].get(slot)
    if not n: continue
    if n not in by_name: warn("%s: 부품 %s를 찾지 못해 뺍니다(Content/WeaponFactory/Meshes에 있는지, WF_PartSockets.json을 다시 만들었는지 확인)" % (slot, n)); continue
    parts[slot] = by_name[n]
if "hull" not in parts: raise RuntimeError(TAG + " 본체(hull)가 없습니다")
W = wf_chain.solve(parts, SOCK, OFFS, warn)
for slot in parts:
    if slot not in W: continue
    if parts[slot] not in OFFS and slot != "hull": warn("%s(%s)는 예시 BP 보정값이 없어 소켓 위치만으로 붙입니다(1~4cm 어긋날 수 있음)" % (slot, parts[slot].split(".")[-1]))

# 손 위치(본체 공간, 배율 전)
def part_point(slot, local):
    return wf_chain.cx(u.Transform(u.Vector(*local), u.Rotator(0, 0, 0), u.Vector(1, 1, 1)), W[slot]).translation
rh = part_point("grip", B["right_hand"]) if "grip" in W else u.Vector(*B.get("right_hand_fallback", [0, 0, -9]))
ks_lh = u.Vector(*K["LH_Default"]["loc"]); ks_grip = u.Vector(*K["Grip"]["loc"])
rifle_pose = "foregrip" not in W and B.get("rifle_pose")
if "foregrip" in W: lh = part_point("foregrip", B["foregrip_hand"])
elif not rifle_pose: lh = u.Vector(*B["left_hand_fallback"])
if rifle_pose and B["scale"] == "auto": warn("앞손잡이가 없어 자동 배율을 쓸 수 없습니다. 1.0으로 굽습니다(배율을 직접 넣으세요)")
S = (ks_lh.y / (lh.y - rh.y)) if B["scale"] == "auto" and not rifle_pose else (1.0 if B["scale"] == "auto" else float(B["scale"]))
fit = u.Vector(0, 0, 0)
HAND_INTO_HANDGUARD = 7.0   # KS1처럼 손덮개가 시작되는 곳에서 이만큼 앞을 쥔다(cm, 배율 후)
if rifle_pose and "handguard" in W:
    # 앞뒤 자동 맞춤: 우리 총은 본체 길이가 KS1과 달라 KS1과 같은 거리면 탄창 위를 쥔다 → 손덮개 시작점(본체에 붙는 점) 기준으로 맞춘다
    hg = W["handguard"].translation
    fit.y = ((hg.y - rh.y) * S + HAND_INTO_HANDGUARD) - (ks_lh.y - ks_grip.y)
if rifle_pose:   # 기존 라이플(KS1)과 같은 왼손 자세: 오른손 기준 KS1과 같은 상대 위치(배율 후) + 자동 맞춤 + 미세 조정
    lh = rh + (ks_lh - ks_grip + fit + u.Vector(*B.get("rifle_pose_offset", [0, 0, 0]))) * (1.0 / S)
u.log("%s parts=%s scale=%.3f right hand=%s left hand=%s" % (TAG, {k: v.split(".")[-1] for k, v in parts.items() if k in W}, S, rh, lh))

# 재질: 부품 첫 재질에 도색 값을 넣은 MIC, 나머지 칸은 원래 재질
def make_mic(name, parent, paint):
    path = FOLDER + "/" + name
    mi = u.load_asset(path) if eal.does_asset_exist(path) else at.create_asset(name, FOLDER, u.MaterialInstanceConstant, u.MaterialInstanceConstantFactoryNew())
    mel.set_material_instance_parent(mi, parent)
    mel.clear_all_material_instance_parameters(mi)
    for k, v in paint.get("scalars", {}).items(): mel.set_material_instance_scalar_parameter_value(mi, k, v)
    for k, v in paint.get("vectors", {}).items(): mel.set_material_instance_vector_parameter_value(mi, k, u.LinearColor(*v))
    for k, v in paint.get("textures", {}).items():
        if v: mel.set_material_instance_texture_parameter_value(mi, k, u.load_asset(v))
    mel.update_material_instance(mi); eal.save_loaded_asset(mi, False)
    return mi
LENS_MAT = "/Game/PADO/Item/Sight/M_PD_SightLens"   # MakeRedDot.py가 만든 조준경 유리
def part_mats(slot, sk):
    out = []
    for i, sm in enumerate(sk.get_editor_property("materials")):
        base = sm.get_editor_property("material_interface")
        if slot == "scope" and i >= 1 and eal.does_asset_exist(LENS_MAT):   # 조준경 렌즈 칸(WeaponFactory 렌즈 재질은 불투명해 앞이 안 보임)
            out.append(u.load_asset(LENS_MAT)); continue
        if slot == "foregrip" and i == 0 and B.get("foregrip_color") and base:   # 앞손잡이만 무늬 없이 단색(도색 색을 같은 색으로 덮음)
            c = B["foregrip_color"]
            out.append(make_mic("MI_%s_foregrip" % NAME, base, {"vectors": {"Paint_Tint": c, "PlasticTint": c}, "scalars": {"PaintClamp": 1.0},
                                                                 "textures": {"Tile": "/Engine/EngineResources/Black.Black"}})); continue
        out.append(make_mic("MI_%s_%s" % (NAME, slot), base, B["paint"]) if i == 0 and B.get("paint") and base else base)
    return out

def copy_mesh(sk):
    m, _ = u.GeometryScript_AssetUtils.copy_mesh_from_skeletal_mesh(sk, u.DynamicMesh(), u.GeometryScriptCopyMeshFromAssetOptions(), u.GeometryScriptMeshReadLOD())
    return m

MAG_BONE = "SOCKET_MagMnt"
hull_sk = u.load_asset(parts["hull"])
mesh = copy_mesh(hull_sk); mats = part_mats("hull", hull_sk)
root = u.GeometryScript_BoneWeights.get_root_bone_name(mesh)
if isinstance(root, tuple): root = [x for x in root if isinstance(x, (u.Name, str))][-1]
_, ok, root_info = u.GeometryScript_BoneWeights.get_bone_info(mesh, root)
bw = u.GeometryScriptBoneWeight(); bw.bone_index = root_info.index; bw.weight = 1.0
for slot, path in parts.items():
    if slot == "hull" or slot not in W: continue
    sk = u.load_asset(path); pm = copy_mesh(sk)
    u.GeometryScript_BoneWeights.copy_bones_from_mesh(mesh, pm)
    u.GeometryScript_BoneWeights.mesh_create_bone_weights(pm)
    w_ = bw
    if slot == "mag":   # 탄창은 탄창 장착점 뼈에 붙인다(재장전 때 그 뼈만 숨겨 탄창을 뺀 모습)
        _, okm, mag_info = u.GeometryScript_BoneWeights.get_bone_info(mesh, MAG_BONE)
        if okm: w_ = u.GeometryScriptBoneWeight(); w_.bone_index = mag_info.index; w_.weight = 1.0
        else: warn("본체 스켈레톤에 %s 뼈가 없어 탄창을 루트에 붙입니다(탄창 교체 안 보임)" % MAG_BONE)
    u.GeometryScript_BoneWeights.set_all_vertex_bone_weights(pm, [w_])     # 본체 외 부품은 루트 본에 고정(탄창 제외)
    mesh, mats = u.GeometryScript_MeshEdits.append_mesh_with_materials(mesh, mats, pm, part_mats(slot, sk), W[slot])
if abs(S - 1.0) > 1e-4:
    u.GeometryScript_MeshTransforms.scale_mesh(mesh, u.Vector(S, S, S), u.Vector(0, 0, 0))

if rifle_pose:
    # 높이 자동 맞춤: KS1 손덮개 아래면은 Grip보다 KS1_HANDGUARD_BOTTOM 위. 우리 손덮개 아래면(왼손 앞뒤 자리 단면)과의 차이만큼 왼손을 올리거나 내린다.
    KS1_HANDGUARD_BOTTOM = 9.98   # Docs/session_tools/wf/slice_probe.py로 잰 값(cm)
    r = u.GeometryScript_MeshQueries.get_all_vertex_positions(mesh, False)
    pts = [x for x in r if isinstance(x, u.GeometryScriptVectorList)][0].convert_vector_list_to_array()
    ty = lh.y * S; gz = rh.z * S
    # 좌우 자동 맞춤: KS1 손덮개는 반폭 KS1_HANDGUARD_HALF, 왼손은 +x 옆면 쪽. 우리 손덮개 +x 옆면이 더 바깥이면 그만큼 옮겨 손바닥이 옆면을 감싸게 한다.
    KS1_HANDGUARD_HALF = 2.40
    sp = [p for p in pts if abs(p.y - ty) < 1.5 and abs(p.x) < 6 and p.z > gz + 2]
    if sp:
        fit.z = (min(p.z for p in sp) - gz) - KS1_HANDGUARD_BOTTOM
        fit.x = (max(p.x for p in sp) - rh.x * S) - KS1_HANDGUARD_HALF
        lh = lh + u.Vector(fit.x / S, 0, fit.z / S)
    else: warn("왼손 자리에서 손덮개를 찾지 못해 높이·좌우를 자동으로 맞추지 못했습니다(Rifle Pose Offset으로 조절)")
    u.log("%s rifle pose auto fit: forward %+.1f cm, side %+.1f cm, height %+.1f cm (+ Rifle Pose Offset %s)" % (TAG, fit.y, fit.x, fit.z, B.get("rifle_pose_offset")))
path = FOLDER + "/" + MESH_NAME
if eal.does_asset_exist(path):
    new = u.load_asset(path)
    opts = u.GeometryScriptCopyMeshToAssetOptions(); opts.replace_materials = True; opts.new_materials = mats
    _, outcome = u.GeometryScript_AssetUtils.copy_mesh_to_skeletal_mesh(mesh, new, opts, u.GeometryScriptMeshWriteLOD())
else:
    opts = u.GeometryScriptCreateNewSkeletalMeshAssetOptions()
    opts.materials = {u.Name("M%d" % i): m for i, m in enumerate(mats)}
    new, outcome = u.GeometryScript_NewAssetUtils.create_new_skeletal_mesh_asset_from_mesh(mesh, hull_sk.skeleton, path, opts)
u.log("%s mesh %s (%s), %d materials" % (TAG, new.get_path_name() if new else None, outcome, len(mats)))

# 소켓(배율 적용): Grip = 오른손(회전 없음, KS1과 축이 같다), LH_Default/LH_Aim = 왼손, Muzzle = 총구 끝
def ks(n): k = K[n]; return u.Transform(u.Vector(*k["loc"]), u.Rotator(*k["rot"]), u.Vector(1, 1, 1))
lh_rot = u.Rotator(*B["lh_rot"]) if B.get("lh_rot") else ks("LH_Default").rotation.rotator()
aim_rot = u.Rotator(*B["lh_rot_aim"]) if B.get("lh_rot_aim") else ks("LH_Aim").rotation.rotator()
# lh_rot_add: 왼손을 총 공간에서 더 돌린다(앞손잡이처럼 세로로 잡을 때). 두 왼손 소켓에 같이 적용.
add = u.Transform(u.Vector(0, 0, 0), u.Rotator(*(B.get("lh_rot_add", [0, 0, 0]) if "foregrip" in W else [0, 0, 0])), u.Vector(1, 1, 1))
lh_rot = wf_chain.cx(u.Transform(u.Vector(0, 0, 0), lh_rot, u.Vector(1, 1, 1)), add).rotation.rotator()
aim_rot = wf_chain.cx(u.Transform(u.Vector(0, 0, 0), aim_rot, u.Vector(1, 1, 1)), add).rotation.rotator()
# 조준 때 왼손 위치: 앞손잡이가 있으면 같은 자리, 없으면 KS1처럼 앞·위로 옮긴다
aim_delta = u.Vector(0, 0, 0) if "foregrip" in W else u.Vector(*K["LH_Aim"]["loc"]) - ks_lh
if "muzzle" in W and "MuzzleFX" in SOCK[parts["muzzle"]]: mz = wf_chain.cx(wf_chain.T(SOCK[parts["muzzle"]]["MuzzleFX"]), W["muzzle"]).translation
elif "barrel" in W and "MuzzleMnt" in SOCK[parts["barrel"]]: mz = wf_chain.cx(wf_chain.T(SOCK[parts["barrel"]]["MuzzleMnt"]), W["barrel"]).translation
else: mz = u.Vector(0, 40, 0); warn("총구 위치를 정할 부품이 없어 임시 위치를 씁니다")
targets = {
    "Grip": u.Transform(rh * S, u.Rotator(0, 0, 0), u.Vector(1, 1, 1)),
    "LH_Default": u.Transform(lh * S, lh_rot, u.Vector(1, 1, 1)),
    "LH_Aim": u.Transform(lh * S + aim_delta, aim_rot, u.Vector(1, 1, 1)),
    "Muzzle": u.Transform(mz * S, ks("Muzzle").rotation.rotator(), u.Vector(1, 1, 1)),
}
# 정조준(1인칭) 조준기: 조준경 광축 위 점에 Sight(X축 = 총 앞, 1인칭 조준이 화면 가운데에 맞춘다), 같은 자리에 Reticle(도트를 붙임),
# 조준경 뒤끝 광축에 SightRear(눈-조준기 거리 계산용). 조준경이 없으면 만들지 않는다(1인칭 조준 꺼짐).
if "scope" in W:
    ss = SOCK[parts["scope"]]; sn = next((n for n in ("AimPoint", "ScopeCameraMnt") if n in ss), None)
    sb = u.load_asset(parts["scope"]).get_bounds()
    axis = u.Vector(*ss[sn]["loc"]) if sn else None
    if axis is None:   # 눈 소켓이 없으면 렌즈(재질 칸 1) 삼각형 꼭짓점 중심 = 광축
        lm, _ = u.GeometryScript_AssetUtils.copy_mesh_from_skeletal_mesh(u.load_asset(parts["scope"]), u.DynamicMesh(), u.GeometryScriptCopyMeshFromAssetOptions(), u.GeometryScriptMeshReadLOD())
        lr = u.GeometryScript_Materials.get_triangles_by_material_id(lm, 1)
        tris = list([x for x in lr if isinstance(x, u.GeometryScriptIndexList)][0].convert_index_list_to_array())
        lp = [v for t in tris for v in u.GeometryScript_MeshQueries.get_triangle_positions(lm, t) if isinstance(v, u.Vector)]
        if lp:
            axis = u.Vector(sum(p.x for p in lp) / len(lp), sum(p.y for p in lp) / len(lp), sum(p.z for p in lp) / len(lp))
            u.log("%s scope %s has no eye socket; using lens center %s" % (TAG, parts["scope"].split(".")[-1], axis))
        else:
            axis = u.Vector(sb.origin.x, sb.origin.y, sb.origin.z + sb.box_extent.z)
            warn("조준경 %s에 눈 소켓·렌즈가 없어 윗면 가운데를 조준기로 씁니다" % parts["scope"].split(".")[-1])
    rear = u.Vector(axis.x, sb.origin.y - sb.box_extent.y, axis.z)
    fwd = u.Rotator(roll=0, pitch=0, yaw=90)
    sight = wf_chain.cx(u.Transform(axis, u.Rotator(0, 0, 0), u.Vector(1, 1, 1)), W["scope"]).translation * S
    targets["Sight"] = u.Transform(sight, fwd, u.Vector(1, 1, 1))
    targets["Reticle"] = u.Transform(sight, fwd, u.Vector(1, 1, 1))
    targets["SightRear"] = u.Transform(wf_chain.cx(u.Transform(rear, u.Rotator(0, 0, 0), u.Vector(1, 1, 1)), W["scope"]).translation * S, fwd, u.Vector(1, 1, 1))
    u.log("%s sight %s (scope socket %s), rear %.1f cm behind" % (TAG, sight, sn, (sight - targets["SightRear"].translation).length()))
    # 렌즈 속 확대(배율 조준경): 렌즈(재질 칸 1) 중심·반지름으로 ScopeLens 소켓과 렌즈 원판 SM_<이름>_ScopeLens(확대 장면을 그림)
    if not sn and lp:
        lc = axis; lrad = max(((p.x - lc.x) ** 2 + (p.z - lc.z) ** 2) ** 0.5 for p in lp)
        lens_pt = wf_chain.cx(u.Transform(u.Vector(lc.x, min(p.y for p in lp) - 0.15, lc.z), u.Rotator(0, 0, 0), u.Vector(1, 1, 1)), W["scope"]).translation * S
        targets["ScopeLens"] = u.Transform(lens_pt, fwd, u.Vector(1, 1, 1))
        ldm = u.DynamicMesh()
        u.GeometryScript_Primitives.append_disc(ldm, u.GeometryScriptPrimitiveOptions(), u.Transform(u.Vector(0, 0, 0), u.Rotator(roll=0, pitch=90, yaw=0), u.Vector(1, 1, 1)), lrad * S * 0.97, 48, 0, 0.0, 360.0, 0.0)
        lpath = FOLDER + "/SM_%s_ScopeLens" % NAME
        if eal.does_asset_exist(lpath):
            lsm = u.load_asset(lpath); u.GeometryScript_AssetUtils.copy_mesh_to_static_mesh(ldm, lsm, u.GeometryScriptCopyMeshToAssetOptions(), u.GeometryScriptMeshWriteLOD())
        else:
            lo = u.GeometryScriptCreateNewStaticMeshAssetOptions(); lo.enable_collision = False
            lsm, _ = u.GeometryScript_NewAssetUtils.create_new_static_mesh_asset_from_mesh(ldm, lpath, lo)
        eal.save_loaded_asset(lsm, False)
        u.log("%s scope lens radius %.2f cm (scaled), socket ScopeLens %s" % (TAG, lrad * S, lens_pt))
# 손에 들 탄창(재장전 탄창 교체): 탄창 부품만 배율을 넣어 구운 StaticMesh, 원점 = 탄창 부품 원점. 총에서의 자리는 MagPivot 소켓.
if "mag" in W:
    mag_sk = u.load_asset(parts["mag"]); hmesh = copy_mesh(mag_sk)
    if abs(S - 1.0) > 1e-4: u.GeometryScript_MeshTransforms.scale_mesh(hmesh, u.Vector(S, S, S), u.Vector(0, 0, 0))
    hpath = FOLDER + "/SM_%s_Mag" % NAME
    hm_mats = part_mats("mag", mag_sk)
    if eal.does_asset_exist(hpath):
        hsm = u.load_asset(hpath)
        u.GeometryScript_AssetUtils.copy_mesh_to_static_mesh(hmesh, hsm, u.GeometryScriptCopyMeshToAssetOptions(), u.GeometryScriptMeshWriteLOD())
    else:
        ho = u.GeometryScriptCreateNewStaticMeshAssetOptions(); ho.enable_collision = False
        hsm, _ = u.GeometryScript_NewAssetUtils.create_new_static_mesh_asset_from_mesh(hmesh, hpath, ho)
    for i, mm in enumerate(hm_mats): hsm.set_material(i, mm)
    eal.save_loaded_asset(hsm, False)
    targets["MagPivot"] = u.Transform(W["mag"].translation * S, W["mag"].rotation.rotator(), u.Vector(1, 1, 1))
root_inv = root_info.world_transform.inverse()
smes = u.get_editor_subsystem(u.SkeletalMeshEditorSubsystem)
# 지난번에 이 스크립트가 만든 소켓만 지운다. 본체 스켈레톤의 소켓(MagMnt 등)은 다른 부품·총과 공유되므로 절대 건드리지 않는다.
OUR_SOCKETS = {"Grip", "LH_Default", "LH_Aim", "Muzzle", "Sight", "Reticle", "SightRear", "ScopeLens", "MagPivot"}
# remove_socket은 같은 이름의 스켈레톤 소켓도 지우므로, 메시 소유 소켓만 있고 스켈레톤에 같은 이름이 없을 때만 지운다.
for n in OUR_SOCKETS:
    found = [new.get_socket_by_index(i) for i in range(new.num_sockets()) if str(new.get_socket_by_index(i).socket_name) == n]
    if any(s.get_outer() != new for s in found):
        u.log_warning("[BuildWFGun] 소켓 %s가 스켈레톤에도 있어 지우지 않습니다(스켈레톤 보호)" % n); continue
    for _ in range(len(found)):
        smes.remove_socket(new, n)
for sname, t in targets.items():
    local = wf_chain.cx(t, root_inv)
    s = u.SkeletalMeshSocket(outer=new)          # 소켓 이름·본은 파이썬에서 읽기 전용 → 추가 후 본 지정·이름 변경
    s.set_socket_parent(new, root)
    s.set_socket_local_transform(u.Transform(local.translation, local.rotation.rotator(), u.Vector(1, 1, 1)))
    new.add_socket(s, False)
    smes.rename_socket(new, s.socket_name, sname)
eal.save_loaded_asset(new, False)
b = new.get_bounds().box_extent
u.log("%s saved; size %.1f x %.1f cm (length x height); right->left hand %.1f cm; warnings=%d" % (TAG, b.y * 2, b.z * 2, (lh - rh).length() * S, len(warnings)))
