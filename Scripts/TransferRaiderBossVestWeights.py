# 약탈자 보스 조끼가 몸·셔츠와 같은 방식으로 휘도록, 몸의 스킨 가중치를 조끼로 옮긴다(약탈자 승인안 §40).
# 에디터(GUI, PIE 아님)에서 실행: 콘솔 `py ".../Scripts/TransferRaiderBossVestWeights.py"`
# - 조끼는 척추·쇄골·가슴 13개 뼈만 따라가고, 몸·셔츠는 위팔·광배·견갑 보정 뼈까지 38개 이상을 따라간다.
#   총을 든 자세에서 어깨·가슴이 모이면 셔츠·몸이 조끼 끈 위로 나와 끈이 묻혀 보였다.
# - 조끼 정점마다(보스 참조 자세 위치) 가장 가까운 몸 삼각형의 세 정점 가중치를 무게중심 좌표로 섞는다(상위 MAX_INFLUENCES개).
# - 조끼 골격은 Echo 크기라 뼈마다 평행 이동(delta)으로 보스 몸에 붙는다 → 새 가중치로 저장 위치를 다시 계산해 참조 자세 모양은 그대로 둔다.
# - DRY_RUN = True면 통계만 낸다. 보스 전용 조끼 에셋만 저장한다.
import unreal as u

TAG = "[RaiderBossVestWeights]"
ROOT = "/Game/PADO/MHC/Raider/BossMuscular/RaiderBossMuscular/"
VEST = ROOT + "Clothing/SKM_RaiderBoss_Vest_Elite"
BODY = ROOT + "Body/SKM_MHC_Raider_Muscular_BodyMesh"
MAX_INFLUENCES = globals().get("max_influences", 8)
DRY_RUN = globals().get("weights_dry_run", False)

assert not u.get_editor_subsystem(u.UnrealEditorSubsystem).get_game_world(), "PIE를 끄고 실행"
Q, S, BW, L = u.GeometryScript_MeshQueries, u.GeometryScript_MeshSpatial, u.GeometryScript_BoneWeights, u.GeometryScript_List
READ = u.GeometryScriptMeshReadLOD(lod_type=u.GeometryScriptLODType.SOURCE_MODEL, lod_index=0)
vest_asset, body_asset = u.load_asset(VEST), u.load_asset(BODY)

def copy(asset):
    mesh, result = u.GeometryScript_AssetUtils.copy_mesh_from_skeletal_mesh(asset, u.DynamicMesh(), u.GeometryScriptCopyMeshFromAssetOptions(), READ)
    assert result == u.GeometryScriptOutcomePins.SUCCESS, asset.get_name()
    return mesh

def bones(asset):
    m = u.SkeletonModifier(); m.set_skeletal_mesh(asset)
    return {str(n): m.get_bone_transform(n, True) for n in m.get_all_bone_names()}

vest, body = copy(vest_asset), copy(body_asset)
vest_bones, body_bones = bones(vest_asset), bones(body_asset)
delta = {n: body_bones[n].translation - t.translation for n, t in vest_bones.items() if n in body_bones}
vest_index = {str(b.name): i for i, b in enumerate(BW.get_all_bones_info(vest)[1])}
vest_name = {i: n for n, i in vest_index.items()}
body_name = {i: str(b.name) for i, b in enumerate(BW.get_all_bones_info(body)[1])}

def offset(weights):
    o = u.Vector(0, 0, 0)
    for name, wgt in weights:
        d = delta.get(name)
        if d: o += d * wgt
    return o

stored = L.convert_vector_list_to_array(Q.get_all_vertex_positions(vest, False)[1])
body_bvh = S.build_bvh_for_mesh(body)[1]; opts = u.GeometryScriptSpatialQueryOptions()
body_weights = {}
def weights_of_body_vertex(v):
    if v not in body_weights:
        body_weights[v] = [(body_name[w.bone_index], w.weight) for w in BW.get_vertex_bone_weights(body, v)[1] if w.weight > 0]
    return body_weights[v]

new_pos, changed, far = list(stored), 0, 0
for vid, p in enumerate(stored):
    old = [(vest_name[w.bone_index], w.weight) for w in BW.get_vertex_bone_weights(vest, vid)[1] if w.weight > 0]
    posed = p + offset(old)                                   # 보스 참조 자세 위치
    hit = S.find_nearest_point_on_mesh(body, body_bvh, posed, opts)[1]
    if (posed - hit.position).length() > 15.0: far += 1
    tri = Q.get_triangle_indices(body, hit.triangle_id)[0]
    bary = hit.bary_coords
    mix = {}
    for v, b in ((tri.x, bary.x), (tri.y, bary.y), (tri.z, bary.z)):
        for name, wgt in weights_of_body_vertex(v):
            mix[name] = mix.get(name, 0.0) + wgt * b
    top = sorted(((n, w) for n, w in mix.items() if n in vest_index), key=lambda x: -x[1])[:MAX_INFLUENCES]
    total = sum(w for _, w in top)
    if total <= 0: continue
    top = [(n, w / total) for n, w in top]
    new_pos[vid] = posed - offset(top)
    if not DRY_RUN:
        BW.set_vertex_bone_weights(vest, vid, [u.GeometryScriptBoneWeight(bone_index=vest_index[n], weight=w) for n, w in top])
    changed += 1
used = set()
for vid in range(0, len(stored), 7):
    for w in BW.get_vertex_bone_weights(vest, vid)[1]:
        if w.weight > 0.05: used.add(vest_name[w.bone_index])
u.log("%s vertices=%d reweighted=%d (more than 15cm from body: %d) bones used now %d" % (TAG, len(stored), changed, far, len(used)))
if not DRY_RUN:
    u.GeometryScript_MeshEdits.set_all_mesh_vertex_positions(vest, L.convert_array_to_vector_list(new_pos))
    write_options = u.GeometryScriptCopyMeshToAssetOptions(enable_recompute_normals=False, enable_recompute_tangents=False)
    _, result = u.GeometryScript_AssetUtils.copy_mesh_to_skeletal_mesh(vest, vest_asset, write_options, u.GeometryScriptMeshWriteLOD(lod_index=0))
    assert result == u.GeometryScriptOutcomePins.SUCCESS
    assert u.EditorAssetLibrary.save_loaded_asset(vest_asset, False)
    u.log("%s max stored-position change %.2f cm; saved %s" % (TAG, max((a - b).length() for a, b in zip(stored, new_pos)), vest_asset.get_name()))
