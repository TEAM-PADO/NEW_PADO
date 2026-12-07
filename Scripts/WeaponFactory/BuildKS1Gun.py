# KS1 총에 KS1 부품을 붙여 PADO 플레이어 총 메시를 굽는다(총 조립 에셋의 바탕 종류 = KS1일 때 "Build Gun" 버튼이 실행).
# - 부품(StaticMesh)은 KS1 블루프린트처럼 자기 소켓에 상대 변환 0으로 붙는다 → 소켓 위치에 합치고 그 소켓의 뼈에 가중치를 준다
#   (탄창은 Magazine 뼈 아래라 KS1 총 애니·탄창 교체가 그대로 동작).
# - KS1 메시의 소켓을 모두 옮기고, 조준경이 있으면 Sight·Reticle·SightRear(+배율이면 ScopeLens), 총구 부품이 있으면 그 끝에 Muzzle,
#   탄창이 있으면 MagPivot 소켓과 손 탄창 SM_<이름>_Mag(탄창+뚜껑+탄)를 만든다.
import unreal as u, sys, importlib
HERE = "C:/Unreal Project/NEW_PADO/Scripts/WeaponFactory"
sys.path.insert(0, HERE)
import wf_chain; importlib.reload(wf_chain)
import wf_build; importlib.reload(wf_build)

TAG = "[BuildKS1Gun]"
B = wf_build.load(globals()); K1 = B.get("ks1") or {}
NAME = B["name"]; FOLDER = "/Game/PADO/Item/Mesh/" + NAME; MESH_NAME = "SKM_" + NAME
KS = "/Game/KS1_Assault_Rifle/Meshes/"
eal = u.EditorAssetLibrary; cx = wf_chain.cx
base = u.load_asset(KS + "SKM_KS1_AssaultRifle")
I = lambda: u.Transform(u.Vector(0, 0, 0), u.Rotator(0, 0, 0), u.Vector(1, 1, 1))

parts = []   # (부품 메시 이름, 소켓, 역할)
opt = K1.get("optic", "NONE")
if opt == "RED_DOT": parts.append(("SM_Red_Dot_V1", "Red_Dot_ScopeSocket", "optic"))
elif opt == "LPVO": parts.append(("SM_LpvoGen1", "Lpvo_ScopeSocket", "optic"))
elif opt == "THERMAL": parts += [("SM_Thermal_Optic", "Thermal_OpticSocket", "optic"), ("SM_Thermal_Optic_Mount", "Thermal_Optic_MountSocket", "")]
mz = K1.get("muzzle", "NONE")
if mz == "COMPENSATOR": parts.append(("SM_Comp_KS1", "CompensatorSocket", "muzzle"))
elif mz == "SUPPRESSOR": parts.append(("SM_Sup_KS1", "SuppressorSocket", "muzzle"))
fg = K1.get("foregrip", "NONE")
if fg == "VERTICAL": parts += [("SM_Vertical_Foregrip_KS1", "Vertical_ForegripSocket", "vgrip"), ("SM_Mount_KS1", "Mount_ForegripSocket", "")]
elif fg == "ANGLED": parts.append(("SM_Angled_Foregrip_KS1", "Angled_ForegripSocket", "agrip"))
if K1.get("light"): parts += [("SM_p600_Light", "LightSocket", ""), ("SM_Mount_KS1", "Mount_LightSocket", "")]
if K1.get("iron_sights"): parts += [("SM_FrontSight_KS1", "Front_SightSocket", ""), ("SM_FrontSight_Mount_KS1", "Front_Sight_MountSocket", ""),
                                     ("SM_RearSight_KS1", "Rear_SightSocket", ""), ("SM_RearSight_Mount_KS1", "Rear_Sight_MountSocket", "")]
if K1.get("magazine", True): parts += [("SM_Mag_V1", "MagazineSocket", "mag"), ("SM_Mag_Lid_V1", "Mag_LidSocket", "mag"), ("SM_Bullet_Mag", "Bullet_magSocket", "mag")]

mesh, _ = u.GeometryScript_AssetUtils.copy_mesh_from_skeletal_mesh(base, u.DynamicMesh(), u.GeometryScriptCopyMeshFromAssetOptions(), u.GeometryScriptMeshReadLOD())
mats = [s.get_editor_property("material_interface") for s in base.get_editor_property("materials")]
root = u.GeometryScript_BoneWeights.get_root_bone_name(mesh)
if isinstance(root, tuple): root = [x for x in root if isinstance(x, (u.Name, str))][-1]
_, _, root_info = u.GeometryScript_BoneWeights.get_bone_info(mesh, root)

# 소켓 위치: KS1 메시를 편집 레벨 원점에 잠깐 띄워 엔진이 계산한 소켓 변환(컴포넌트 공간, 기본 자세)을 읽는다.
eas = u.get_editor_subsystem(u.EditorActorSubsystem)
probe = eas.spawn_actor_from_class(u.SkeletalMeshActor, u.Vector(0, 0, -100000))
probe.skeletal_mesh_component.set_skeletal_mesh_asset(base)
SOCK_W = {}
for i in range(base.num_sockets()):
    s = base.get_socket_by_index(i); sn = str(s.socket_name)
    SOCK_W[sn] = (probe.skeletal_mesh_component.get_socket_transform(sn, u.RelativeTransformSpace.RTS_COMPONENT), str(s.get_editor_property("bone_name")))
eas.destroy_actor(probe)

def socket_world(sname):
    if sname not in SOCK_W: return None, None
    t, bone = SOCK_W[sname]
    _, ok, bi = u.GeometryScript_BoneWeights.get_bone_info(mesh, bone)
    return u.Transform(t.translation, t.rotation.rotator(), u.Vector(1, 1, 1)), (bi.index if ok else root_info.index)

# 재질: KS1 블루프린트가 부품 컴포넌트에 덮어쓴 재질(워터마크 없는 판)을 쓴다. 없으면 메시 기본 재질.
BP_MATS = {}
_bp = u.load_asset("/Game/KS1_Assault_Rifle/Blueprint/BP_KS1_AssaultRifle")
_sub = u.get_engine_subsystem(u.SubobjectDataSubsystem)
for _h in _sub.k2_gather_subobject_data_for_blueprint(_bp):
    _o = u.SubobjectDataBlueprintFunctionLibrary.get_object(u.SubobjectDataBlueprintFunctionLibrary.get_data(_h))
    if isinstance(_o, u.StaticMeshComponent) and _o.get_editor_property("static_mesh"):
        _m = _o.get_editor_property("static_mesh")
        BP_MATS.setdefault(_m.get_name(), [_o.get_material(i) for i in range(_o.get_num_materials())])

def sm_mesh(name):
    sm = u.load_asset(KS + name)
    pm, _ = u.GeometryScript_AssetUtils.copy_mesh_from_static_mesh(sm, u.DynamicMesh(), u.GeometryScriptCopyMeshFromAssetOptions(), u.GeometryScriptMeshReadLOD())
    base_mats = [m.get_editor_property("material_interface") for m in sm.get_editor_property("static_materials")]
    bp_mats = BP_MATS.get(name)
    mats_ = [bp_mats[i] if bp_mats and i < len(bp_mats) and bp_mats[i] else base_mats[i] for i in range(len(base_mats))]
    # 블루프린트가 덮어쓰지 않는 탄창·뚜껑·손잡이는 팩 기본(회색) 재질이라 탄 색 총에서 깨져 보인다. 탄 색 인스턴스로 맞춘다.
    TAN = "/Game/KS1_Assault_Rifle/Materials/Material_Instances/Tan/"
    tan_swap = {"M_Mag_V1": "MI_Mag_V1_Tan", "M_Mag_V1_Opacity": "MI_Mag_V1_Tan", "M_ForeGrip_V1": "MI_ForeGrip_V1_Tan"}
    mats_ = [u.load_asset(TAN + tan_swap[m.get_name()]) if m and m.get_name() in tan_swap else m for m in mats_]
    # 조준경의 조준선 판·유리·렌즈 칸은 투명 유리로(창 안이 막혀 보이지 않게). 조준선은 우리 도트/십자, 배율은 렌즈 속 확대가 맡는다.
    lens_mat = u.load_asset("/Game/PADO/Item/Sight/M_PD_SightLens")
    slot_names = [str(m.get_editor_property("material_slot_name")) for m in sm.get_editor_property("static_materials")]
    for i, sn in enumerate(slot_names):
        if lens_mat and any(k in sn for k in ("Croshairs", "Opacity_RedDot", "Lens")): mats_[i] = lens_mat
    return sm, pm, mats_

def slot_points(pm, sm, keyword, nearest_rear=False):
    """부품 공간에서 재질 칸 이름에 keyword가 든 삼각형 꼭짓점들"""
    names = [str(m.get_editor_property("material_slot_name")) for m in sm.get_editor_property("static_materials")]
    idx = next((i for i, n in enumerate(names) if keyword in n), None)
    if idx is None: return []
    r = u.GeometryScript_Materials.get_triangles_by_material_id(pm, idx)
    tris = list([x for x in r if isinstance(x, u.GeometryScriptIndexList)][0].convert_index_list_to_array())
    pts = [v for t in tris for v in u.GeometryScript_MeshQueries.get_triangle_positions(pm, t) if isinstance(v, u.Vector)]
    if nearest_rear and pts:
        y0 = min(p.y for p in pts); pts = [p for p in pts if p.y < y0 + 0.6]
    return pts

centroid = lambda pts: u.Vector(sum(p.x for p in pts) / len(pts), sum(p.y for p in pts) / len(pts), sum(p.z for p in pts) / len(pts))
targets = {}; fwd = u.Rotator(roll=0, pitch=0, yaw=90)
hand = None
# KS1 도트 소켓은 LPVO 앞쪽 위에 얹는 보조 조준경 자리(레일보다 약 6cm 위, 앞 21.5cm)다. 도트만 달면 레일(높이 약 16cm)로 내리고
# 실제 소총처럼 리시버 위(LPVO 자리, 앞 12.6cm)로 뒤로 옮긴다(사용자 결정 2026-11-30).
RAIL_DROP = {"SM_Red_Dot_V1": u.Vector(0, -8.9, -6.2)}
for name, sname, role in parts:
    w, bone = socket_world(sname)
    if w is None: u.log_warning("%s 소켓 %s가 없어 %s를 뺍니다" % (TAG, sname, name)); continue
    if name in RAIL_DROP: w = u.Transform(w.translation + RAIL_DROP[name], w.rotation.rotator(), u.Vector(1, 1, 1))
    sm, pm, smats = sm_mesh(name)
    if role == "optic":   # 조준선 재질 칸 중심 = 광축, 부품 뒤끝 = SightRear, 배율이면 뒤 렌즈 = ScopeLens
        cp = slot_points(pm, sm, "Croshairs")
        b = sm.get_bounds()
        axis = centroid(cp) if cp else u.Vector(b.origin.x, b.origin.y, b.origin.z + b.box_extent.z * 0.5)
        tf = lambda v: cx(u.Transform(v, u.Rotator(0, 0, 0), u.Vector(1, 1, 1)), w).translation
        targets["Sight"] = u.Transform(tf(axis), fwd, u.Vector(1, 1, 1)); targets["Reticle"] = targets["Sight"]
        targets["SightRear"] = u.Transform(tf(u.Vector(axis.x, b.origin.y - b.box_extent.y, axis.z)), fwd, u.Vector(1, 1, 1))
        lens = slot_points(pm, sm, "Lens", nearest_rear=True) if opt == "LPVO" else []
        if lens:
            lc = centroid(lens); lrad = max(((p.x - lc.x) ** 2 + (p.z - lc.z) ** 2) ** 0.5 for p in lens)
            targets["ScopeLens"] = u.Transform(tf(u.Vector(lc.x, min(p.y for p in lens) - 0.15, lc.z)), fwd, u.Vector(1, 1, 1))
            ldm = u.DynamicMesh()
            u.GeometryScript_Primitives.append_disc(ldm, u.GeometryScriptPrimitiveOptions(), u.Transform(u.Vector(0, 0, 0), u.Rotator(roll=0, pitch=90, yaw=0), u.Vector(1, 1, 1)), lrad * 0.97, 48, 0, 0.0, 360.0, 0.0)
            lpath = FOLDER + "/SM_%s_ScopeLens" % NAME
            if eal.does_asset_exist(lpath):
                lsm = u.load_asset(lpath); u.GeometryScript_AssetUtils.copy_mesh_to_static_mesh(ldm, lsm, u.GeometryScriptCopyMeshToAssetOptions(), u.GeometryScriptMeshWriteLOD())
            else:
                lo = u.GeometryScriptCreateNewStaticMeshAssetOptions(); lo.enable_collision = False
                lsm, _ = u.GeometryScript_NewAssetUtils.create_new_static_mesh_asset_from_mesh(ldm, lpath, lo)
            eal.save_loaded_asset(lsm, False)
        u.log("%s optic %s sight %s lens=%s" % (TAG, name, targets["Sight"].translation, bool(lens)))
    if role == "vgrip":   # 수직 앞손잡이: 왼손을 손잡이 가운데로(조립 소총 앞손잡이와 같은 손 위치·방향 규칙). 메시 소켓이 스켈레톤 소켓보다 먼저 쓰인다.
        hand_local = u.Vector(*B.get("ks1_vgrip_hand", [2.6, -0.3, -6.0]))
        hp = cx(u.Transform(hand_local, u.Rotator(0, 0, 0), u.Vector(1, 1, 1)), w).translation
        add = u.Transform(u.Vector(0, 0, 0), u.Rotator(*B.get("lh_rot_add", [0, 90, 30])), u.Vector(1, 1, 1))
        for ln in ("LH_Default", "LH_Aim"):
            ks_rot = SOCK_W[ln][0].rotation.rotator() if ln in SOCK_W else u.Rotator(0, 0, 0)
            targets[ln] = u.Transform(hp, cx(u.Transform(u.Vector(0, 0, 0), ks_rot, u.Vector(1, 1, 1)), add).rotation.rotator(), u.Vector(1, 1, 1))
    if role == "agrip":   # 각진 앞손잡이: 기존 라이플 왼손 자세(LH_Default·LH_Aim)를 손잡이 뒤 경사면으로 옮긴다(총 기준 cm, x 좌우·y 앞뒤·z 위아래)
        # 기본 (1, -3.5, -3) = 손바닥이 손잡이 뒤 경사면을 받치는 자세(2026-11-30 PIE 사진으로 맞춤). 조립 에셋 Rifle Pose Offset을 더해 미세 조정.
        off = u.Vector(*(globals().get("agrip_offset") or [1.0, -3.5, -3.0])) + u.Vector(*(B.get("rifle_pose_offset") or [0, 0, 0]))
        add = u.Transform(u.Vector(0, 0, 0), u.Rotator(*(globals().get("agrip_rot") or B.get("ks1_agrip_hand_rotation") or [0, 0, 0])), u.Vector(1, 1, 1))
        for ln in ("LH_Default", "LH_Aim"):
            if ln in SOCK_W:
                st = SOCK_W[ln][0]
                targets[ln] = u.Transform(st.translation + off, cx(u.Transform(u.Vector(0, 0, 0), st.rotation.rotator(), u.Vector(1, 1, 1)), add).rotation.rotator(), u.Vector(1, 1, 1))
        u.log("%s angled grip left hand offset %s" % (TAG, off))
    if role == "muzzle":   # 총구 부품 앞 끝 가운데
        b = sm.get_bounds()
        targets["Muzzle"] = u.Transform(cx(u.Transform(u.Vector(b.origin.x, b.origin.y + b.box_extent.y, b.origin.z), u.Rotator(0, 0, 0), u.Vector(1, 1, 1)), w).translation, w.rotation.rotator(), u.Vector(1, 1, 1))
    if role == "mag":   # 손 탄창: MagazineSocket 기준으로 탄창·뚜껑·탄을 모은다
        if sname == "MagazineSocket":
            hand = (w, [(pm, smats, I())]); targets["MagPivot"] = u.Transform(w.translation, w.rotation.rotator(), u.Vector(1, 1, 1))
        elif hand:
            hand[1].append((sm_mesh(name)[1], smats, cx(w, hand[0].inverse())))
    u.GeometryScript_BoneWeights.copy_bones_from_mesh(mesh, pm)
    u.GeometryScript_BoneWeights.mesh_create_bone_weights(pm)
    bw = u.GeometryScriptBoneWeight(); bw.bone_index = bone; bw.weight = 1.0
    u.GeometryScript_BoneWeights.set_all_vertex_bone_weights(pm, [bw])
    mesh, mats = u.GeometryScript_MeshEdits.append_mesh_with_materials(mesh, mats, pm, smats, w)

path = FOLDER + "/" + MESH_NAME
if eal.does_asset_exist(path):
    new = u.load_asset(path)
    opts = u.GeometryScriptCopyMeshToAssetOptions(); opts.replace_materials = True; opts.new_materials = mats
    _, outcome = u.GeometryScript_AssetUtils.copy_mesh_to_skeletal_mesh(mesh, new, opts, u.GeometryScriptMeshWriteLOD())
else:
    opts = u.GeometryScriptCreateNewSkeletalMeshAssetOptions()
    opts.materials = {u.Name("M%d" % i): m for i, m in enumerate(mats)}
    new, outcome = u.GeometryScript_NewAssetUtils.create_new_skeletal_mesh_asset_from_mesh(mesh, base.skeleton, path, opts)

# 손 탄창 메시
if hand:
    hdm, hm = u.DynamicMesh(), []
    for pm_, sm_mats, t in hand[1]:
        hdm, hm = u.GeometryScript_MeshEdits.append_mesh_with_materials(hdm, hm, pm_, sm_mats, t)
    hpath = FOLDER + "/SM_%s_Mag" % NAME
    if eal.does_asset_exist(hpath):
        hsm = u.load_asset(hpath); u.GeometryScript_AssetUtils.copy_mesh_to_static_mesh(hdm, hsm, u.GeometryScriptCopyMeshToAssetOptions(), u.GeometryScriptMeshWriteLOD())
    else:
        ho = u.GeometryScriptCreateNewStaticMeshAssetOptions(); ho.enable_collision = False
        hsm, _ = u.GeometryScript_NewAssetUtils.create_new_static_mesh_asset_from_mesh(hdm, hpath, ho)
    for i, m in enumerate(hm): hsm.set_material(i, m)
    eal.save_loaded_asset(hsm, False)

# 소켓: KS1 소켓은 KS1 스켈레톤에 있어 같은 스켈레톤을 쓰는 이 메시도 그대로 쓴다(복사·삭제 금지 — 지우면 원본 KS1 소켓이 사라진다).
# 이 스크립트가 만드는 소켓(Sight 등, 메시 전용)만 지우고 다시 만든다.
smes = u.get_editor_subsystem(u.SkeletalMeshEditorSubsystem)
OUR_SOCKETS = {"Muzzle", "Sight", "Reticle", "SightRear", "ScopeLens", "MagPivot", "LH_Default", "LH_Aim"}
# LH_Default·LH_Aim은 KS1 스켈레톤에도 있다. 목록에 두 번 나오면(메시 것 + 스켈레톤 것) 메시 것만 지우고, 한 번이면 스켈레톤 것이라 둔다.
base_names = {str(base.get_socket_by_index(i).socket_name) for i in range(base.num_sockets())}
# 주의: SkeletalMeshEditorSubsystem.remove_socket은 메시 소켓과 함께 **같은 이름의 스켈레톤 소켓도 지운다**(공용 KS1 스켈레톤 손상).
# 그래서 메시 소유(outer = 이 메시) 소켓만, 같은 이름의 스켈레톤 소켓이 없을 때만 지운다. 중복이 쌓였으면 모두 지운다.
def _socks(n):
    return [new.get_socket_by_index(i) for i in range(new.num_sockets()) if str(new.get_socket_by_index(i).socket_name) == n]
for n in OUR_SOCKETS:
    found = _socks(n)
    if any(s.get_outer() != new for s in found):
        u.log_warning("%s 소켓 %s가 스켈레톤에도 있어 지우지 않습니다(스켈레톤 보호)" % (TAG, n)); continue
    for _ in range(len(found)):
        smes.remove_socket(new, n)
def add_socket(sname, bone, local):
    s = u.SkeletalMeshSocket(outer=new); s.set_socket_parent(new, bone)
    s.set_socket_local_transform(u.Transform(local.translation, local.rotation.rotator(), u.Vector(1, 1, 1)))
    new.add_socket(s, False); smes.rename_socket(new, s.socket_name, sname)
root_inv = root_info.world_transform.inverse()
for sn, t in targets.items():
    add_socket(sn, root, cx(t, root_inv))
eal.save_loaded_asset(new, False)
bb = new.get_bounds().box_extent
u.log("%s %s saved (%s); parts=%s size %.1f x %.1f cm; sockets=%d" % (TAG, new.get_path_name(), outcome, [p[0] for p in parts], bb.y * 2, bb.z * 2, new.num_sockets()))
