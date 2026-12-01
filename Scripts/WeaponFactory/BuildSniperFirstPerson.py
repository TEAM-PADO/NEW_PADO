# 저격총(DA_Item_SniperRifle, AW 팩 SKM_AW) 1인칭 조준경 정조준 설정. 정조준 작업 승인안 §8(4배 승인 2026-11-30).
# 에디터(PIE 아님) 콘솔: py "C:/Unreal Project/NEW_PADO/Scripts/WeaponFactory/BuildSniperFirstPerson.py"
# 다시 돌려도 같은 결과:
# - SKM_AW에 메시 소켓 Sight·Reticle·SightRear·ScopeLens(이 스크립트가 만든 것만 지우고 다시 만듦, 골격 소켓은 건드리지 않음)
#   위치 = 조준경 SM_8x(ScopeSocket에 붙음)의 렌즈(재질 M_Lens) 중 뒤쪽(접안) 렌즈 중심. 총 앞 = +Y.
# - 렌즈 원판 /Game/PADO/Item/Mesh/SniperRifle/SM_Sniper_ScopeLens(확대 장면을 그림)
# - 정의에 1인칭 조준 특성: AW 데모 마네킹 팔 + AW 저격총 조준 동작, 부품 SM_8x·조준선 판, 배율 4, 렌즈 화각 18, 전환 속도 3.0
# 2026-11-30 추가: 3인칭에도 조준경이 보이게, AW 원본(SKM_AW)은 그대로 두고 조준경을 합친 우리 메시 SKM_SniperRifle을 만든다
#   (원본 복제 → 소켓·재질 이어받기, 기하만 원본 + SM_8x(Scope 뼈 가중치)로 교체). 위 소켓도 이 메시에 만들고, 정의 외형을 이 메시로.
#   1인칭 조준 부품에서 SM_8x는 뺀다(총 메시에 이미 있음).
import unreal as u
TAG = "[BuildSniperFP]"
SRC = "/Game/AW/Meshes/SKM_AW"; SCOPE = "/Game/AW/Meshes/SM_8x"; DEF = "/Game/PADO/Item/Definition/DA_Item_SniperRifle"
FOLDER = "/Game/PADO/Item/Mesh/SniperRifle"; LENS = FOLDER + "/SM_Sniper_ScopeLens"
GUN = FOLDER + "/SKM_SniperRifle"
AW = "/Game/AW/Animations"
MAG = 4.0            # 승인 배율
SCOPE_VIEW_FOV = 16.0  # 렌즈 화각(정조준 §11: FirstPersonScale 1.0 기준 렌즈가 16:9 화면 높이 약 65%, PIE 사진 측정)
AIM_IN_SPEED = 3.0
EYE_RELIEF = 31.0   # 접안 렌즈~눈. 렌즈(r1.6 cm)가 16:9 화면 높이 약 55%가 되도록(PIE 사진 측정: 25 cm면 약 69%). 너무 가까우면 근접 잘림
eal = u.EditorAssetLibrary
src = u.load_asset(SRC); scope = u.load_asset(SCOPE)

# 1) ScopeSocket 위치(총 컴포넌트 공간): 원본으로 임시 액터를 띄워 읽고 지운다(맵 저장 안 함).
eas = u.get_editor_subsystem(u.EditorActorSubsystem)
tmp = eas.spawn_actor_from_class(u.SkeletalMeshActor, u.Vector(0, 0, 0), u.Rotator(0, 0, 0), True)
tc = tmp.skeletal_mesh_component; tc.set_skeletal_mesh_asset(src)
scope_cs = tc.get_socket_transform("ScopeSocket", u.RelativeTransformSpace.RTS_COMPONENT)
root_cs = tc.get_socket_transform("Root", u.RelativeTransformSpace.RTS_COMPONENT)
eas.destroy_actor(tmp)

# 1-b) 조준경 합친 메시: 원본 기하 + SM_8x(Scope 뼈 가중치 1, ScopeSocket 위치). 처음엔 원본을 복제해 소켓·재질을 이어받는다.
if not eal.does_asset_exist(GUN): eal.duplicate_asset(SRC, GUN)
gun = u.load_asset(GUN)
gm, _ = u.GeometryScript_AssetUtils.copy_mesh_from_skeletal_mesh(src, u.DynamicMesh(), u.GeometryScriptCopyMeshFromAssetOptions(), u.GeometryScriptMeshReadLOD())
gmats = [s.get_editor_property("material_interface") for s in src.get_editor_property("materials")]
sm_dm, _ = u.GeometryScript_AssetUtils.copy_mesh_from_static_mesh(scope, u.DynamicMesh(), u.GeometryScriptCopyMeshFromAssetOptions(), u.GeometryScriptMeshReadLOD())
smats = [m.get_editor_property("material_interface") for m in scope.get_editor_property("static_materials")]
_, ok, scope_bone = u.GeometryScript_BoneWeights.get_bone_info(gm, "Scope")
u.GeometryScript_BoneWeights.copy_bones_from_mesh(gm, sm_dm)
u.GeometryScript_BoneWeights.mesh_create_bone_weights(sm_dm)
bw = u.GeometryScriptBoneWeight(); bw.bone_index = scope_bone.index if ok else 0; bw.weight = 1.0
u.GeometryScript_BoneWeights.set_all_vertex_bone_weights(sm_dm, [bw])
gm, gmats = u.GeometryScript_MeshEdits.append_mesh_with_materials(gm, gmats, sm_dm, smats, u.Transform(scope_cs.translation, scope_cs.rotation.rotator(), u.Vector(1, 1, 1)))
copts = u.GeometryScriptCopyMeshToAssetOptions(); copts.replace_materials = True; copts.new_materials = gmats
u.GeometryScript_AssetUtils.copy_mesh_to_skeletal_mesh(gm, gun, copts, u.GeometryScriptMeshWriteLOD())
eal.save_loaded_asset(gun, False)
u.log("%s %s = %s + %s (Scope bone ok %s, materials %d)" % (TAG, GUN.split("/")[-1], SRC.split("/")[-1], SCOPE.split("/")[-1], ok, len(gmats)))

# 2) 렌즈 삼각형 → 총 공간. 뒤쪽(작은 Y) 렌즈 = 접안 렌즈.
mats = [str(m.get_editor_property("material_slot_name")) for m in scope.get_editor_property("static_materials")]
lens_id = next(i for i, n in enumerate(mats) if "Lens" in n)
dm, _ = u.GeometryScript_AssetUtils.copy_mesh_from_static_mesh(scope, u.DynamicMesh(), u.GeometryScriptCopyMeshFromAssetOptions(), u.GeometryScriptMeshReadLOD())
lr = u.GeometryScript_Materials.get_triangles_by_material_id(dm, lens_id)
tris = list([x for x in lr if isinstance(x, u.GeometryScriptIndexList)][0].convert_index_list_to_array())
pts = [u.MathLibrary.transform_location(scope_cs, v) for t in tris for v in u.GeometryScript_MeshQueries.get_triangle_positions(dm, t) if isinstance(v, u.Vector)]
if not pts: raise RuntimeError("%s 조준경 렌즈 삼각형이 없습니다" % TAG)
ymid = (min(p.y for p in pts) + max(p.y for p in pts)) / 2
rear_lens = [p for p in pts if p.y <= ymid] or pts
cx = sum(p.x for p in rear_lens) / len(rear_lens); cz = sum(p.z for p in rear_lens) / len(rear_lens)
lens_y = min(p.y for p in rear_lens)
lrad = max(((p.x - cx) ** 2 + (p.z - cz) ** 2) ** 0.5 for p in rear_lens)
bb = scope.get_bounding_box()
scope_rear_y = u.MathLibrary.transform_location(scope_cs, u.Vector(0, bb.min.y, 0)).y
fwd = u.Rotator(roll=0, pitch=0, yaw=90)   # 소켓 X축 = 총 앞(+Y)
sight = u.Vector(cx, lens_y, cz)
targets = {
    "Sight": u.Transform(sight, fwd, u.Vector(1, 1, 1)),
    "Reticle": u.Transform(u.Vector(cx, lens_y - 0.3, cz), fwd, u.Vector(1, 1, 1)),   # 렌즈 원판(−0.15)보다 눈 쪽: 가려지지 않게
    "SightRear": u.Transform(u.Vector(cx, scope_rear_y, cz), fwd, u.Vector(1, 1, 1)),
    "ScopeLens": u.Transform(u.Vector(cx, lens_y - 0.15, cz), fwd, u.Vector(1, 1, 1)),
}
u.log("%s scope socket %s, eyepiece lens center (%.2f, %.2f, %.2f) r %.2f, scope rear y %.2f" % (TAG, scope_cs.translation, cx, lens_y, cz, lrad, scope_rear_y))

# 3) 렌즈 원판
ldm = u.DynamicMesh()
u.GeometryScript_Primitives.append_disc(ldm, u.GeometryScriptPrimitiveOptions(), u.Transform(u.Vector(0, 0, 0), u.Rotator(roll=0, pitch=90, yaw=0), u.Vector(1, 1, 1)), lrad * 0.97, 48, 0, 0.0, 360.0, 0.0)
if eal.does_asset_exist(LENS):
    lsm = u.load_asset(LENS); u.GeometryScript_AssetUtils.copy_mesh_to_static_mesh(ldm, lsm, u.GeometryScriptCopyMeshToAssetOptions(), u.GeometryScriptMeshWriteLOD())
else:
    lo = u.GeometryScriptCreateNewStaticMeshAssetOptions(); lo.enable_collision = False
    lsm, _ = u.GeometryScript_NewAssetUtils.create_new_static_mesh_asset_from_mesh(ldm, LENS, lo)
eal.save_loaded_asset(lsm, False)

# 4) 소켓: 이 스크립트가 만든 메시 소켓만 지우고 다시 만든다(remove_socket은 같은 이름 골격 소켓도 지우므로 확인).
smes = u.get_editor_subsystem(u.SkeletalMeshEditorSubsystem)
root_inv = root_cs.inverse()
for n in targets:
    found = [gun.get_socket_by_index(i) for i in range(gun.num_sockets()) if str(gun.get_socket_by_index(i).socket_name) == n]
    if any(s.get_outer() != gun for s in found):
        u.log_warning("%s 소켓 %s가 골격에도 있어 건드리지 않습니다" % (TAG, n)); continue
    for _ in range(len(found)): smes.remove_socket(gun, n)
for sname, t in targets.items():
    local = t * root_inv
    s = u.SkeletalMeshSocket(outer=gun)
    s.set_socket_parent(gun, "Root")
    s.set_socket_local_transform(u.Transform(local.translation, local.rotation.rotator(), u.Vector(1, 1, 1)))
    gun.add_socket(s, False)
    smes.rename_socket(gun, s.socket_name, sname)
eal.save_loaded_asset(gun, False)

# 5) 1인칭 조준 특성
d = u.load_asset(DEF)
traits = [t for t in d.get_editor_property("traits") if not isinstance(t, u.PDItemFirstPersonAimTrait)]
fp = u.new_object(u.PDItemFirstPersonAimTrait, d)
rig = u.load_asset("/Game/AW/Demo/Character/SKM_Mannequin")
fp.set_editor_property("rig_mesh", rig)
fp.set_editor_property("rig_weapon_socket_name", "weapon_rSocket")
fp.set_editor_property("idle_animation", u.load_asset(AW + "/Arms/A_Ads_idle_Sniper_Aw"))
fp.set_editor_property("move_animation", u.load_asset(AW + "/Arms/A_Ads_walk_Sniper_Aw"))
fp.set_editor_property("fire_animation", u.load_asset(AW + "/Arms/A_Ads_Fire_Sniper_Aw"))
fp.set_editor_property("gun_fire_animation", u.load_asset(AW + "/Gun/A_chamber_round_Weapon"))   # 쏜 뒤 볼트 당김(정조준 §12 1-A)
fp.set_editor_property("first_person_muzzle_flash", u.load_asset("/Game/MuzzleFlash/MuzzleFlash/Niagara/NS_MuzzleFlash2"))
fp.set_editor_property("parts", [u.PDFirstPersonAimPart(mesh=u.load_asset("/Game/PADO/Item/Sight/SM_PD_CrosshairQuad"), socket_name="Reticle")])   # 조준경은 총 메시에 합쳐져 있다
fp.set_editor_property("sight_socket_name", "Sight")
fp.set_editor_property("sight_distance", abs(lens_y - scope_rear_y) + EYE_RELIEF)
fp.set_editor_property("scope_magnification", MAG)
fp.set_editor_property("scope_lens_mesh", lsm)
fp.set_editor_property("scope_lens_socket_name", "ScopeLens")
fp.set_editor_property("scope_lens_material", u.load_asset("/Game/PADO/Item/Sight/M_PD_ScopePIP"))
fp.set_editor_property("scope_texture_size", 1024)
fp.set_editor_property("first_person_field_of_view_override", SCOPE_VIEW_FOV)
fp.set_editor_property("aim_field_of_view", 0.0)
fp.set_editor_property("aim_view_blend_speed", AIM_IN_SPEED)
traits.append(fp)
d.set_editor_property("traits", traits)
pr = d.get_editor_property("presentation"); pr.set_editor_property("skeletal_mesh", gun); d.set_editor_property("presentation", pr)   # 외형 = 조준경 합친 메시
eal.save_loaded_asset(d, False)
u.log("%s done: x%.1f, sight distance %.1f cm, lens r %.2f, %s" % (TAG, MAG, fp.get_editor_property("sight_distance"), lrad * 0.97, d.get_path_name()))
