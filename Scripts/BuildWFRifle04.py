# WeaponFactory 예시 4(본체 SK_Hull03)를 PADO 플레이어 소총용 스켈레탈 메시 한 개로 굽는다.
# 에디터(GUI, PIE 아님)에서 실행: 콘솔 `py ".../Scripts/BuildWFRifle04.py"`
# - 부품 배치·재질 값은 WFRifle04_Parts.json(PIE에서 BP_WeaponExample04를 스폰해 뽑은 본체 기준 상대 변환·재질 파라미터).
# - 결과 메시는 본체 스켈레톤(SK_Hull03_Skeleton)을 그대로 써서 Anim_Hull03_shoot(발사 클립)을 재생할 수 있다.
#   본체 외 부품은 본체 루트 본에 고정(가중치 1)한다.
# - 소켓 Grip·LH_Default·LH_Aim·Muzzle을 만든다. PADO는 KS1을 메시 원점(=오른손, 총열 12.4cm 아래)으로 붙이고
#   KS1 메시 축(+Y 앞, +Z 위)이 본체와 같으므로, Grip은 회전 없이 총열 아래 12.4cm에 둔다.
#   왼손 소켓 방향은 KS1 컴포넌트 공간 값(KS1_JSON = PIE에서 뽑은 ks1_comp.json), 위치는 WeaponFactory 왼손 IK 지점.
#   grip_loc(본체 공간)으로 오른손 위치, lh_offset으로 왼손 위치를 바꿀 수 있다.
import unreal as u, json

HERE = "C:/Unreal Project/NEW_PADO/Scripts"
# 부품 배치(PIE에서 BP_WeaponExample04를 스폰해 뽑음)와 KS1 소켓(PIE에서 KS1 메시 컴포넌트 공간으로 뽑음) 자료
PARTS_JSON = globals().get("parts_json") or HERE + "/WFRifle04_Parts.json"
KS1_JSON = globals().get("ks1_json") or HERE + "/WFRifle04_KS1Sockets.json"
FOLDER = "/Game/PADO/Item/Mesh/WFRifle04"
MESH_NAME = "SKM_WFRifle04"
GRIP_LOC = u.Vector(*globals().get("grip_loc", (0.0, -0.6, -9.27)))
LH_OFFSET = u.Vector(*globals().get("lh_offset", (0.0, 0.0, 0.0)))
TAG = "[BuildWFRifle04]"

D = json.load(open(PARTS_JSON)); K = json.load(open(KS1_JSON))
at = u.AssetToolsHelpers.get_asset_tools(); mel = u.MaterialEditingLibrary; eal = u.EditorAssetLibrary

def make_mic(name, entry):
    path = FOLDER + "/" + name
    mi = u.load_asset(path) if eal.does_asset_exist(path) else at.create_asset(name, FOLDER, u.MaterialInstanceConstant, u.MaterialInstanceConstantFactoryNew())
    mel.set_material_instance_parent(mi, u.load_asset(entry["parent"]))
    for k, v in entry.get("scalars", {}).items(): mel.set_material_instance_scalar_parameter_value(mi, k, v)
    for k, v in entry.get("vectors", {}).items(): mel.set_material_instance_vector_parameter_value(mi, k, u.LinearColor(*v))
    for k, v in entry.get("textures", {}).items():
        if v: mel.set_material_instance_texture_parameter_value(mi, k, u.load_asset(v))
    mel.update_material_instance(mi); eal.save_loaded_asset(mi, False)
    return mi

def part_mats(part):
    out = []
    for i, e in enumerate(part["materials"]):
        if e.get("parent"): out.append(make_mic("MI_WFRifle04_%s%s" % (part["comp"], "" if i == 0 else str(i)), e))
        else: out.append(u.load_asset(e["path"]) if e.get("path") else None)
    return out

def copy_mesh(sk):
    m, _ = u.GeometryScript_AssetUtils.copy_mesh_from_skeletal_mesh(sk, u.DynamicMesh(), u.GeometryScriptCopyMeshFromAssetOptions(), u.GeometryScriptMeshReadLOD())
    return m

parts = {p["comp"]: p for p in D["parts"]}
hull_sk = u.load_asset(parts["Hull"]["mesh"])
mesh = copy_mesh(hull_sk)
mats = part_mats(parts["Hull"])
root = u.GeometryScript_BoneWeights.get_root_bone_name(mesh)
if isinstance(root, tuple): root = [x for x in root if isinstance(x, (u.Name, str))][-1]
_, ok, root_info = u.GeometryScript_BoneWeights.get_bone_info(mesh, root)
bw = u.GeometryScriptBoneWeight(); bw.bone_index = root_info.index; bw.weight = 1.0
for name, p in parts.items():
    if name == "Hull": continue
    pm = copy_mesh(u.load_asset(p["mesh"]))
    u.GeometryScript_BoneWeights.copy_bones_from_mesh(mesh, pm)
    u.GeometryScript_BoneWeights.mesh_create_bone_weights(pm)
    u.GeometryScript_BoneWeights.set_all_vertex_bone_weights(pm, [bw])
    xf = u.Transform(u.Vector(*p["loc"]), u.Rotator(*p["rot"]), u.Vector(*p["scale"]))
    mesh, mats = u.GeometryScript_MeshEdits.append_mesh_with_materials(mesh, mats, pm, part_mats(p), xf)
u.log("%s merged %d parts, %d materials, root %s" % (TAG, len(parts), len(mats), root))

path = FOLDER + "/" + MESH_NAME
if eal.does_asset_exist(path):
    # 이미 있으면 지우지 않고 메시만 바꾼다(열려 있거나 참조된 에셋을 지우면 엔진이 경고한다).
    new = u.load_asset(path)
    _, outcome = u.GeometryScript_AssetUtils.copy_mesh_to_skeletal_mesh(mesh, new, u.GeometryScriptCopyMeshToAssetOptions(), u.GeometryScriptMeshWriteLOD())
else:
    opts = u.GeometryScriptCreateNewSkeletalMeshAssetOptions()
    opts.materials = {u.Name("M%d" % i): m for i, m in enumerate(mats)}
    new, outcome = u.GeometryScript_NewAssetUtils.create_new_skeletal_mesh_asset_from_mesh(mesh, hull_sk.skeleton, path, opts)
u.log("%s created %s (%s)" % (TAG, new.get_path_name() if new else None, outcome))

# 소켓: 본체 공간 → 루트 본 공간
root_inv = root_info.world_transform.inverse()
G = u.Transform(GRIP_LOC, u.Rotator(0.0, 0.0, 0.0), u.Vector(1, 1, 1))   # KS1 메시 공간 → 본체 공간(축이 같아 이동만)
def ks(name): k = K[name]; return u.Transform(u.Vector(*k["loc"]), u.Rotator(*k["rot"]), u.Vector(1, 1, 1))
ik = u.Vector(*D["ik"]["loc"]) + LH_OFFSET
aim_delta = u.Vector(*K["LH_Aim"]["loc"]) - u.Vector(*K["LH_Default"]["loc"])
targets = {
    "Grip": G,
    "LH_Default": u.MathLibrary.compose_transforms(ks("LH_Default"), G),
    "LH_Aim": u.MathLibrary.compose_transforms(ks("LH_Aim"), G),
    "Muzzle": u.MathLibrary.compose_transforms(ks("Muzzle"), G),
}
targets["LH_Default"].translation = ik
targets["LH_Aim"].translation = ik + G.rotation.rotate_vector(aim_delta)
targets["Muzzle"].translation = u.Vector(*D["muzzle"]["loc"])
smes = u.get_editor_subsystem(u.SkeletalMeshEditorSubsystem)
for old in [str(new.get_socket_by_index(i).socket_name) for i in range(new.num_sockets())]:
    smes.remove_socket(new, old)
for sname, t in targets.items():
    local = u.MathLibrary.compose_transforms(t, root_inv)
    # 소켓 이름·본은 파이썬에서 읽기 전용: 이름 없는 소켓을 하나 추가하고 바로 본 지정·이름 변경을 한다.
    s = u.SkeletalMeshSocket(outer=new)
    s.set_socket_parent(new, root)
    s.set_socket_local_transform(u.Transform(local.translation, local.rotation.rotator(), u.Vector(1, 1, 1)))
    new.add_socket(s, False)
    smes.rename_socket(new, s.socket_name, sname)
eal.save_loaded_asset(new, False)
u.log("%s sockets %s, grip at %s; saved" % (TAG, list(targets.keys()), GRIP_LOC))
