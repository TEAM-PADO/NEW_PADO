# 약탈자 엘리트용 화염방사기 시안 모델을 만든다(Geometry Script, 외부 에셋 없음 → 라이선스 문제 없음). 에디터(GUI)에서 실행:
#   콘솔 `py ".../Scripts/CreateRaiderFlamethrower.py" [preview]`
# - SM_RaiderFlamethrower_Gun: 분사기(손잡이·노즐·열 차단 덮개·점화기·아래 연료통·밸브). 기준점 = 손잡이 위, 앞(+X)이 총구.
# - SM_RaiderFlamethrower_Tank: 등에 메는 연료통(큰 통 2 + 압력통 1, 철 띠, 프레임, 밸브, 호스 연결구). 기준점 = 등 가운데, 뒤가 -X.
# - 재질: 카르카스 맵 팩(JustBStudios PostApo) 재질을 쓴다(녹슨 금속·파이프·드럼통·장식 금속). 팩 라이선스는 맵 담당 확인.
# - preview 인자: 열린 맵(L_Test_OTY)에 잠깐 놓고 카메라를 맞춘다(맵 저장 안 함 → 끝나면 discard_to_test_map.py).
# 출력: /Game/PADO/AI/BluePrints/Raider/Flamethrower (다시 실행하면 덮어쓴다)
import sys
import traceback
import unreal

TAG = "[RaiderFlamer]"
FOLDER = "/Game/PADO/AI/BluePrints/Raider/Flamethrower"
MATS = [  # 재질 번호 → 재질
    "/Game/JustBStudios/PostApo/Materials/MI_Metal_Rust_01",   # 0 녹슨 금속
    "/Game/JustBStudios/PostApo/Materials/MI_Pipes",           # 1 어두운 파이프·손잡이·호스
    "/Game/JustBStudios/PostApo/Materials/MI_Barrel",          # 2 드럼통 도색(연료통)
    "/Game/JustBStudios/PostApo/Materials/MI_Metal_Trim",      # 3 밝은 장식 금속(띠·밸브·노즐)
]
P = unreal.GeometryScript_Primitives
assets = unreal.EditorAssetLibrary
# 원기둥·원뿔·캡슐은 기본이 +Z 방향이다. 축별 회전(roll, pitch, yaw).
AXIS_ROT = {"z": unreal.Rotator(0.0, 0.0, 0.0), "x": unreal.Rotator(0.0, -90.0, 0.0), "y": unreal.Rotator(90.0, 0.0, 0.0)}


def opts(mat):
    o = unreal.GeometryScriptPrimitiveOptions()
    o.material_id = mat
    return o


def xf(loc, rot=None):
    return unreal.Transform(unreal.Vector(*loc), rot or unreal.Rotator(0.0, 0.0, 0.0), unreal.Vector(1.0, 1.0, 1.0))


def cyl(mesh, mat, start, axis, radius, length, steps=16, tilt=None):
    rot = AXIS_ROT[axis] if tilt is None else tilt
    P.append_cylinder(mesh, opts(mat), xf(start, rot), radius, length, steps, 0, True, unreal.GeometryScriptPrimitiveOriginMode.BASE)


def cone(mesh, mat, start, axis, r0, r1, length, steps=16):
    P.append_cone(mesh, opts(mat), xf(start, AXIS_ROT[axis]), r0, r1, length, steps, 1, True, unreal.GeometryScriptPrimitiveOriginMode.BASE)


def capsule(mesh, mat, start, axis, radius, length, steps=12):
    P.append_capsule(mesh, opts(mat), xf(start, AXIS_ROT[axis]), radius, length, 4, steps, 0, unreal.GeometryScriptPrimitiveOriginMode.BASE)


def box(mesh, mat, center, size, rot=None):
    P.append_box(mesh, opts(mat), xf(center, rot), size[0], size[1], size[2], 0, 0, 0, unreal.GeometryScriptPrimitiveOriginMode.CENTER)


def ring(mesh, mat, center, axis, major, minor):
    revolve = unreal.GeometryScriptRevolveOptions()
    P.append_torus(mesh, opts(mat), xf(center, AXIS_ROT[axis]), revolve, major, minor, 20, 6, unreal.GeometryScriptPrimitiveOriginMode.CENTER)


def build_gun(mesh):
    z = 5.0  # 총열 높이(손잡이 위 기준점에서)
    box(mesh, 0, (7.0, 0.0, z), (24.0, 5.0, 7.5))                                   # 몸통
    box(mesh, 3, (7.0, 0.0, z + 4.2), (16.0, 2.0, 1.2))                             # 윗면 덧댄 판
    box(mesh, 1, (1.0, 0.0, -3.5), (4.0, 3.2, 11.0), unreal.Rotator(0.0, 15.0, 0.0))  # 뒤 손잡이(살짝 기울임)
    box(mesh, 3, (6.5, 0.0, -0.8), (6.0, 0.8, 0.8))                                 # 방아쇠 울
    cyl(mesh, 1, (19.0, 0.0, z), "x", 2.0, 62.0)                                    # 분사관
    cyl(mesh, 0, (50.0, 0.0, z), "x", 4.3, 28.0, 18)                                # 열 차단 덮개
    for x in (52.0, 64.0, 76.0):
        ring(mesh, 3, (x, 0.0, z), "x", 4.4, 0.55)                                  # 덮개 고정 띠
    cone(mesh, 3, (81.0, 0.0, z), "x", 2.6, 1.7, 6.0)                               # 노즐
    cyl(mesh, 3, (68.0, 0.0, z - 4.0), "x", 0.7, 14.0, 10)                          # 점화기 관
    box(mesh, 0, (66.0, 0.0, z - 4.0), (5.0, 2.6, 3.0))                             # 점화기 상자
    cyl(mesh, 1, (31.0, 0.0, z - 1.5), "z", 1.6, 1.0)                               # 앞 손잡이 받침
    cyl(mesh, 1, (31.0, 0.0, z - 12.0), "z", 1.7, 10.5)                             # 앞 손잡이
    capsule(mesh, 2, (4.0, 0.0, z - 6.5), "x", 3.4, 16.0)                           # 아래 연료통
    ring(mesh, 3, (9.0, 0.0, z - 6.5), "x", 3.6, 0.5)
    ring(mesh, 3, (17.0, 0.0, z - 6.5), "x", 3.6, 0.5)
    cyl(mesh, 3, (12.0, 0.0, z + 3.7), "z", 0.6, 3.5, 8)                            # 밸브 축
    ring(mesh, 3, (12.0, 0.0, z + 7.4), "z", 1.9, 0.45)                             # 밸브 손잡이
    cyl(mesh, 1, (-5.0, 0.0, z - 1.0), "x", 1.6, 2.0)                               # 뒤 호스 연결구
    # 짧은 호스 토막(아래·뒤로 휘어짐): 원기둥 이어 붙이기
    pts = [(-5.0, 0.0, z - 1.0), (-9.0, 0.0, z - 3.0), (-12.0, 0.0, z - 7.0), (-13.5, 0.0, z - 12.0), (-14.0, 0.0, z - 18.0)]
    for a, b in zip(pts, pts[1:]):
        d = unreal.Vector(b[0] - a[0], b[1] - a[1], b[2] - a[2])
        rot = unreal.MathLibrary.make_rot_from_z(d.normal())
        cyl(mesh, 1, a, "z", 1.5, d.length() + 0.6, 12, rot)


def build_tank(mesh):
    for y in (-10.5, 10.5):
        capsule(mesh, 2, (-12.0, y, 4.0), "z", 9.0, 40.0, 16)                       # 큰 연료통 2
        for zz in (14.0, 34.0):
            ring(mesh, 3, (-12.0, y, zz), "z", 9.25, 0.7)                           # 철 띠
        cyl(mesh, 3, (-12.0, y, 61.5), "z", 1.2, 4.0, 10)                           # 밸브 축
        ring(mesh, 3, (-12.0, y, 66.0), "z", 2.6, 0.55)                             # 밸브 손잡이
    capsule(mesh, 0, (-24.0, 0.0, 10.0), "z", 4.8, 32.0, 14)                        # 가운데 압력통(뒤쪽)
    ring(mesh, 3, (-24.0, 0.0, 26.0), "z", 5.0, 0.5)
    cyl(mesh, 1, (-12.0, -12.0, 58.0), "y", 1.4, 24.0, 12)                          # 두 통을 잇는 윗관
    for y in (-14.0, 14.0):
        box(mesh, 1, (-2.0, y, 32.0), (2.5, 2.5, 64.0))                             # 등판 프레임 세로대
    for zz in (8.0, 32.0, 56.0):
        box(mesh, 1, (-2.0, 0.0, zz), (2.5, 30.0, 2.5))                             # 가로대
    box(mesh, 0, (-1.0, 0.0, 32.0), (1.0, 24.0, 40.0))                              # 등판
    cyl(mesh, 1, (-12.0, 10.5, -6.0), "z", 1.7, 6.0)                                # 아래 호스 출구


def make_asset(name, builder):
    mesh = unreal.DynamicMesh()
    builder(mesh)
    unreal.GeometryScript_UVs.set_mesh_u_vs_from_box_projection(mesh, 0, xf((0.0, 0.0, 0.0)), unreal.GeometryScriptMeshSelection(), 2)
    unreal.GeometryScript_Normals.compute_split_normals(mesh, unreal.GeometryScriptSplitNormalsOptions(), unreal.GeometryScriptCalculateNormalsOptions())
    path = f"{FOLDER}/{name}"
    if assets.does_asset_exist(path):
        assets.delete_asset(path)
    options = unreal.GeometryScriptCreateNewStaticMeshAssetOptions()
    options.enable_recompute_normals = False
    options.enable_recompute_tangents = True
    options.enable_nanite = False
    sm, outcome = unreal.GeometryScript_NewAssetUtils.create_new_static_mesh_asset_from_mesh(mesh, path, options)
    for i, mat_path in enumerate(MATS):
        mat = assets.load_asset(mat_path)
        if mat and i < len(sm.get_editor_property("static_materials")):
            sm.set_material(i, mat)
    assets.save_loaded_asset(sm, False)
    box_min, box_max = sm.get_bounding_box().min, sm.get_bounding_box().max
    unreal.log(f"{TAG} {name} outcome={outcome} tris={sm.get_num_triangles(0)} slots={len(sm.get_editor_property('static_materials'))} "
               f"bounds=({box_min.x:.0f},{box_min.y:.0f},{box_min.z:.0f})~({box_max.x:.0f},{box_max.y:.0f},{box_max.z:.0f})")
    return sm


def preview(gun, tank):
    actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    base = unreal.Vector(-4500.0, 0.0, 0.0)
    g = actors.spawn_actor_from_class(unreal.StaticMeshActor, base + unreal.Vector(0.0, -25.0, 110.0), unreal.Rotator(0.0, 0.0, 0.0))
    g.static_mesh_component.set_static_mesh(gun)
    g.set_actor_label("TEMP_Flamer_Gun")
    t = actors.spawn_actor_from_class(unreal.StaticMeshActor, base + unreal.Vector(0.0, 45.0, 60.0), unreal.Rotator(0.0, 0.0, 90.0))
    t.static_mesh_component.set_static_mesh(tank)
    t.set_actor_label("TEMP_Flamer_Tank")
    unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).set_level_viewport_camera_info(
        base + unreal.Vector(55.0, 150.0, 145.0), unreal.Rotator(0.0, -18.0, -115.0))
    unreal.get_editor_subsystem(unreal.LevelEditorSubsystem).editor_invalidate_viewports()


try:
    gun = make_asset("SM_RaiderFlamethrower_Gun", build_gun)
    tank = make_asset("SM_RaiderFlamethrower_Tank", build_tank)
    if "preview" in sys.argv[1:]:
        preview(gun, tank)
    unreal.log(f"{TAG} done")
except Exception:
    unreal.log_error(TAG + " " + traceback.format_exc())
