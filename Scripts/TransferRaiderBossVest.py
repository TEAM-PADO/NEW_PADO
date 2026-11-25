# 공용 엘리트 조끼(Echo 몸에 맞춘 SKM_Vest_Elite_Echo)를 약탈자 보스 몸으로 옮겨 SKM_RaiderBoss_Vest_Elite를 다시 만든다(약탈자 승인안 §32).
# 에디터(GUI, PIE 아님)에서 실행: 콘솔 `py ".../Scripts/TransferRaiderBossVest.py"`
# - 메타휴먼 몸은 체형이 달라도 정점·삼각형 구조가 같다. 조끼 정점마다 Echo 몸의 가장 가까운 삼각형 위 위치와
#   그 삼각형 기준 떨어진 방향·거리를 재고, 보스 몸의 같은 삼각형에서 같은 방향·거리에 둔다(옷 체형 옮기기).
# - 조끼는 작은 골격용이라 보스에게 붙으면 뼈마다 평행 이동된다 → 그 이동량을 빼서 에셋에 쓴다.
# - 원본 공용 조끼는 읽기만 하고, 보스 전용 조끼 에셋만 저장한다. 코덱스 핏 스크립트·FitRaiderBossVestToBody 결과를 덮어쓴다.
import math
import unreal as u

TAG = "[RaiderBossVestTransfer]"
SOURCE_VEST = "/Game/PADO/Item/Equipment/Tiers/SKM_Vest_Elite_Echo"
SOURCE_BODY = "/Game/PADO/MHC/Echo/Body/SKM_MHC_Echo_BodyMesh"
ROOT = "/Game/PADO/MHC/Raider/BossMuscular/RaiderBossMuscular/"
TARGET_BODY = ROOT + "Body/SKM_MHC_Raider_Muscular_BodyMesh"
TARGET_VEST = ROOT + "Clothing/SKM_RaiderBoss_Vest_Elite"
SMOOTH_RADIUS = globals().get("transfer_smooth_radius", 3.0)   # 삼각형이 바뀌는 곳의 계단을 펴는 반경(cm)
SMOOTH_PASSES = globals().get("transfer_smooth_passes", 2)
DRY_RUN = globals().get("transfer_dry_run", False)

assert not u.get_editor_subsystem(u.UnrealEditorSubsystem).get_game_world(), "PIE를 끄고 실행"
Q, S, BW, L = u.GeometryScript_MeshQueries, u.GeometryScript_MeshSpatial, u.GeometryScript_BoneWeights, u.GeometryScript_List
READ = u.GeometryScriptMeshReadLOD(lod_type=u.GeometryScriptLODType.SOURCE_MODEL, lod_index=0)

def copy(path):
    asset = u.load_asset(path)
    mesh, result = u.GeometryScript_AssetUtils.copy_mesh_from_skeletal_mesh(asset, u.DynamicMesh(), u.GeometryScriptCopyMeshFromAssetOptions(), READ)
    assert result == u.GeometryScriptOutcomePins.SUCCESS, path
    return asset, mesh

def positions(mesh):
    return L.convert_vector_list_to_array(Q.get_all_vertex_positions(mesh, False)[1])

def bone_table(asset):
    modifier = u.SkeletonModifier()
    modifier.set_skeletal_mesh(asset)
    return {str(n): modifier.get_bone_transform(n, True) for n in modifier.get_all_bone_names()}

def translation_delta(from_bones, to_bones):
    out = {}
    for name, a in from_bones.items():
        b = to_bones.get(name)
        if not b: continue
        qa, qb = a.rotation, b.rotation
        assert abs(qa.x * qb.x + qa.y * qb.y + qa.z * qb.z + qa.w * qb.w) > 0.9999, f"{TAG} bone {name} rotations differ"
        out[name] = b.translation - a.translation
    return out

vest_asset, vest = copy(SOURCE_VEST)
src_body_asset, src_body = copy(SOURCE_BODY)
dst_body_asset, dst_body = copy(TARGET_BODY)
target_asset = u.load_asset(TARGET_VEST)
assert Q.get_vertex_count(src_body) == Q.get_vertex_count(dst_body) and Q.get_num_triangle_i_ds(src_body) == Q.get_num_triangle_i_ds(dst_body), "몸 구조가 다름"

vest_bones = bone_table(vest_asset)
to_source = translation_delta(vest_bones, bone_table(src_body_asset))   # 조끼 골격 → Echo 몸 골격
to_target = translation_delta(vest_bones, bone_table(dst_body_asset))   # 조끼 골격 → 보스 몸 골격
index_name = {i: str(b.name) for i, b in enumerate(BW.get_all_bones_info(vest)[1])}
vest_pos = positions(vest)
weights = [[(index_name.get(w.bone_index), w.weight) for w in BW.get_vertex_bone_weights(vest, vid)[1]] for vid in range(len(vest_pos))]
def weighted(table, vid):
    offset = u.Vector(0, 0, 0)
    for name, weight in weights[vid]:
        d = table.get(name)
        if d: offset += d * weight
    return offset

src_pos, dst_pos = positions(src_body), positions(dst_body)
tris = {}
def triangle(mesh_key, mesh, tid):
    key = (mesh_key, tid)
    if key not in tris:
        tris[key] = Q.get_triangle_indices(mesh, tid)[0]
    return tris[key]

# 정점 법선(면적 가중) — 삼각형 안에서 부드럽게 보간해 방향 기준으로 쓴다.
def vertex_normals(mesh, pos):
    normals = [u.Vector(0, 0, 0) for _ in pos]
    for tid in range(Q.get_num_triangle_i_ds(mesh)):
        t, valid = Q.get_triangle_indices(mesh, tid)
        if not valid: continue
        a, b, c = pos[t.x], pos[t.y], pos[t.z]
        n = (b - a).cross(c - a)
        for i in (t.x, t.y, t.z): normals[i] += n
    return [n.normal() if n.length() > 1e-8 else u.Vector(0, 0, 1) for n in normals]
src_n, dst_n = vertex_normals(src_body, src_pos), vertex_normals(dst_body, dst_pos)

def frame(pos, normals, t, bary):
    a, b, c = pos[t.x], pos[t.y], pos[t.z]
    point = a * bary.x + b * bary.y + c * bary.z
    n = (normals[t.x] * bary.x + normals[t.y] * bary.y + normals[t.z] * bary.z).normal()
    e1 = (b - a); e1 = (e1 - n * e1.dot(n)).normal()
    e2 = n.cross(e1)
    return point, e1, e2, n

options = u.GeometryScriptSpatialQueryOptions()
src_bvh = S.build_bvh_for_mesh(src_body)[1]
moved = []
for vid, p in enumerate(vest_pos):
    on_source = p + weighted(to_source, vid)                    # Echo 캐릭터가 입었을 때의 위치
    hit = S.find_nearest_point_on_mesh(src_body, src_bvh, on_source, options)[1]
    t = triangle("s", src_body, hit.triangle_id)
    q, e1, e2, n = frame(src_pos, src_n, t, hit.bary_coords)
    o = on_source - q
    local = (o.dot(e1), o.dot(e2), o.dot(n))
    q2, f1, f2, m = frame(dst_pos, dst_n, t, hit.bary_coords)
    on_target = q2 + f1 * local[0] + f2 * local[1] + m * local[2]  # 보스가 입었을 때 있어야 할 위치
    moved.append(on_target - weighted(to_target, vid))              # 에셋(조끼 골격) 좌표

# 삼각형이 바뀌는 곳의 계단을 이웃 평균으로 편다(이동량만 평균 → 파우치·끈 모양 유지).
delta = [b - a for a, b in zip(vest_pos, moved)]
cell = SMOOTH_RADIUS
grid = {}
for vid, p in enumerate(vest_pos):
    grid.setdefault((int(math.floor(p.x / cell)), int(math.floor(p.y / cell)), int(math.floor(p.z / cell))), []).append(vid)
neighbor_lists = []
r2 = SMOOTH_RADIUS * SMOOTH_RADIUS
for vid, p in enumerate(vest_pos):
    cx, cy, cz = int(math.floor(p.x / cell)), int(math.floor(p.y / cell)), int(math.floor(p.z / cell))
    near = []
    for dx in (-1, 0, 1):
        for dy in (-1, 0, 1):
            for dz in (-1, 0, 1):
                for other in grid.get((cx + dx, cy + dy, cz + dz), ()):
                    qv = vest_pos[other]
                    if (qv.x - p.x) ** 2 + (qv.y - p.y) ** 2 + (qv.z - p.z) ** 2 <= r2: near.append(other)
    neighbor_lists.append(near)
for _ in range(SMOOTH_PASSES):
    delta = [sum((delta[o] for o in near), u.Vector(0, 0, 0)) / max(len(near), 1) for near in neighbor_lists]
final = [p + d for p, d in zip(vest_pos, delta)]
u.log("%s vertices=%d mean move=%.2f max move=%.2f cm" % (TAG, len(final), sum(d.length() for d in delta) / len(delta), max(d.length() for d in delta)))

if not DRY_RUN:
    u.GeometryScript_MeshEdits.set_all_mesh_vertex_positions(vest, L.convert_array_to_vector_list(final))
    write_options = u.GeometryScriptCopyMeshToAssetOptions(enable_recompute_normals=True, enable_recompute_tangents=True)
    _, result = u.GeometryScript_AssetUtils.copy_mesh_to_skeletal_mesh(vest, target_asset, write_options, u.GeometryScriptMeshWriteLOD(lod_index=0))
    assert result == u.GeometryScriptOutcomePins.SUCCESS
    assert target_asset.skeleton == vest_asset.skeleton
    assert u.EditorAssetLibrary.save_loaded_asset(target_asset, False)
    u.log("%s saved %s" % (TAG, target_asset.get_name()))
