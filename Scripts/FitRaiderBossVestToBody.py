# 약탈자 보스 전용 조끼를 보스 몸·셔츠 바깥으로 밀어 맞춘다(약탈자 승인안 §31).
# 에디터(GUI, PIE 아님)에서 실행: 콘솔 `py ".../Scripts/FitRaiderBossVestToBody.py"`
# - 조끼는 작은 골격용이라 보스에게 붙으면 뼈마다 평행 이동만 된다. 보스 참조 자세에서 조끼 정점마다
#   "셔츠 두께 + 여유 - 몸까지 거리"를 재고, 모자란 만큼 몸 바깥 방향으로 민다(당기지는 않음).
# - 판·끈 두께가 유지되도록 반경 안에서 최댓값으로 넓힌 뒤 평균 낸 양을 쓴다.
# - DRY_RUN = True면 재기만 한다. 다시 실행하면 남은 겹침만 고친다. 보스 전용 조끼 에셋만 저장한다.
import math
import unreal as u

TAG = "[RaiderBossVestFit]"
ROOT = "/Game/PADO/MHC/Raider/BossMuscular/RaiderBossMuscular/"
VEST = ROOT + "Clothing/SKM_RaiderBoss_Vest_Elite"
BODY = ROOT + "Body/SKM_MHC_Raider_Muscular_BodyMesh"
SHIRT = ROOT + "Clothing/SKM_RaiderBoss_Shirt"
MARGIN = globals().get("fit_margin", 0.8)      # 셔츠 위 여유(cm)
RADIUS = globals().get("fit_radius", 5.0)      # 두께 유지용 이웃 반경(cm)
DRY_RUN = globals().get("fit_dry_run", False)

assert not u.get_editor_subsystem(u.UnrealEditorSubsystem).get_game_world(), "PIE를 끄고 실행"
Q, S, BW = u.GeometryScript_MeshQueries, u.GeometryScript_MeshSpatial, u.GeometryScript_BoneWeights
vest_asset, body_asset, shirt_asset = u.load_asset(VEST), u.load_asset(BODY), u.load_asset(SHIRT)
READ = u.GeometryScriptMeshReadLOD(lod_type=u.GeometryScriptLODType.SOURCE_MODEL, lod_index=0)

def copy(asset):
    mesh, result = u.GeometryScript_AssetUtils.copy_mesh_from_skeletal_mesh(asset, u.DynamicMesh(), u.GeometryScriptCopyMeshFromAssetOptions(), READ)
    assert result == u.GeometryScriptOutcomePins.SUCCESS, asset.get_name()
    return mesh

def positions(mesh):
    return u.GeometryScript_List.convert_vector_list_to_array(Q.get_all_vertex_positions(mesh, False)[1])

def bone_translations(asset):
    modifier = u.SkeletonModifier()
    modifier.set_skeletal_mesh(asset)
    return {str(n): modifier.get_bone_transform(n, True) for n in modifier.get_all_bone_names()}

vest, body, shirt = copy(vest_asset), copy(body_asset), copy(shirt_asset)
vest_bones, body_bones = bone_translations(vest_asset), bone_translations(body_asset)
delta = {}
for name, tv in vest_bones.items():
    tb = body_bones.get(name)
    if not tb: continue
    a, b = tv.rotation, tb.rotation
    assert abs(a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w) > 0.9999, f"{TAG} bone {name} rotations differ"
    delta[name] = tb.translation - tv.translation
index_name = {i: str(b.name) for i, b in enumerate(BW.get_all_bones_info(vest)[1])}

# 보스 참조 자세에서의 조끼 정점 위치
vest_pos = positions(vest)
posed = []
for vid, p in enumerate(vest_pos):
    offset = u.Vector(0, 0, 0)
    for weight in BW.get_vertex_bone_weights(vest, vid)[1]:
        d = delta.get(index_name.get(weight.bone_index))
        if d: offset += d * weight.weight
    posed.append(p + offset)

options = u.GeometryScriptSpatialQueryOptions()
body_bvh, shirt_bvh = S.build_bvh_for_mesh(body)[1], S.build_bvh_for_mesh(shirt)[1]
def signed_body(p):
    hit = S.find_nearest_point_on_mesh(body, body_bvh, p, options)[1]
    normal = Q.get_triangle_face_normal(body, hit.triangle_id)[0]
    return (p - hit.position).dot(normal), normal

need, normal = [0.0] * len(posed), [None] * len(posed)
for vid, p in enumerate(posed):
    s, n = signed_body(p)
    shirt_point = S.find_nearest_point_on_mesh(shirt, shirt_bvh, p, options)[1].position
    shirt_offset, _ = signed_body(shirt_point)
    need[vid] = max(0.0, max(shirt_offset, 0.0) + MARGIN - s)
    normal[vid] = n
inside = [v for v in range(len(posed)) if need[v] > 0.05]
u.log("%s vertices=%d overlapping=%d max=%.2f cm (margin %.1f, radius %.1f)" % (TAG, len(posed), len(inside), max(need), MARGIN, RADIUS))

if inside and not DRY_RUN:
    # 이웃 찾기용 격자
    cell = RADIUS
    grid = {}
    for vid, p in enumerate(posed):
        grid.setdefault((int(math.floor(p.x / cell)), int(math.floor(p.y / cell)), int(math.floor(p.z / cell))), []).append(vid)
    def neighbors(p):
        cx, cy, cz = int(math.floor(p.x / cell)), int(math.floor(p.y / cell)), int(math.floor(p.z / cell))
        r2 = RADIUS * RADIUS
        for dx in (-1, 0, 1):
            for dy in (-1, 0, 1):
                for dz in (-1, 0, 1):
                    for other in grid.get((cx + dx, cy + dy, cz + dz), ()):
                        q = posed[other]
                        if (q.x - p.x) ** 2 + (q.y - p.y) ** 2 + (q.z - p.z) ** 2 <= r2:
                            yield other
    # 1) 반경 안 최댓값으로 넓힌다(판의 안쪽·바깥쪽 면이 같이 움직이게).
    dilated, dilated_dir = [0.0] * len(posed), [None] * len(posed)
    for vid in sorted(inside, key=lambda v: need[v]):
        for other in neighbors(posed[vid]):
            if need[vid] >= dilated[other]:
                dilated[other], dilated_dir[other] = need[vid], normal[vid]
    # 2) 반경 안 평균으로 부드럽게(경계에서 계단이 생기지 않게). 평균은 원래 필요량보다 작아지지 않는다.
    moved = 0
    new_pos = list(vest_pos)
    for vid, p in enumerate(posed):
        if dilated[vid] <= 0.0: continue
        total, count, direction = 0.0, 0, u.Vector(0, 0, 0)
        for other in neighbors(p):
            total += dilated[other]; count += 1
            if dilated_dir[other]: direction += dilated_dir[other] * dilated[other]
        amount = total / max(count, 1)
        if direction.length() < 1e-4: continue
        new_pos[vid] = vest_pos[vid] + direction.normal() * amount
        moved += 1
    u.GeometryScript_MeshEdits.set_all_mesh_vertex_positions(vest, u.GeometryScript_List.convert_array_to_vector_list(new_pos))
    write_options = u.GeometryScriptCopyMeshToAssetOptions(enable_recompute_normals=True, enable_recompute_tangents=True)
    _, result = u.GeometryScript_AssetUtils.copy_mesh_to_skeletal_mesh(vest, vest_asset, write_options, u.GeometryScriptMeshWriteLOD(lod_index=0))
    assert result == u.GeometryScriptOutcomePins.SUCCESS
    assert u.EditorAssetLibrary.save_loaded_asset(vest_asset, False)
    u.log("%s moved=%d max push=%.2f cm; saved %s" % (TAG, moved, max((a - b).length() for a, b in zip(vest_pos, new_pos)), vest_asset.get_name()))
