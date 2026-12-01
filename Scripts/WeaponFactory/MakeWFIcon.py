# 구운 총(SKM_<이름>)을 옆에서 찍어 인벤토리 아이콘 T_Icon_<이름>(1024, 투명 배경, 총구 오른쪽)을 만든다.
# 보통은 총 조립 에셋의 "Capture Icon" 버튼으로 실행한다. 에디터(PIE 아님)에서만 동작한다.
# 열린 레벨 먼 곳(하늘 높이, 그림자 받지 않게)에 총과 직교 카메라를 잠깐 놓고 찍은 뒤 지운다(레벨 저장은 하지 않음).
#   1) 최종 색(톤매핑된 색)  2) 장면 색 HDR의 알파(=1-불투명도) → 둘을 합쳐 PNG로 쓰고 텍스처로 가져온다.
import unreal as u, sys, importlib, struct, zlib, os
HERE = "C:/Unreal Project/NEW_PADO/Scripts/WeaponFactory"
sys.path.insert(0, HERE)
import wf_build; importlib.reload(wf_build)
TAG = "[MakeWFIcon]"
B = wf_build.load(globals())
NAME = B["name"]; MESH = "/Game/PADO/Item/Mesh/%s/SKM_%s" % (NAME, NAME)
ICON_DIR = "/Game/PADO/UI/Inventory/Texture/ItemIcons"; ICON = "T_Icon_" + NAME
N = 1024; FILL = 0.80                     # 가로로 총이 차지하는 비율(기존 아이콘과 비슷하게)
eal = u.EditorAssetLibrary
mesh = u.load_asset(MESH)
if mesh is None: raise RuntimeError("%s %s가 없습니다. 먼저 총을 구우세요" % (TAG, MESH))
world = u.get_editor_subsystem(u.UnrealEditorSubsystem).get_editor_world()
eas = u.get_editor_subsystem(u.EditorActorSubsystem)
BASE = u.Vector(0, 0, 200000)

for old in eas.get_all_level_actors():   # 전에 실패해 남은 촬영용 액터 정리
    if abs(old.get_actor_location().z) > 150000 and isinstance(old, (u.SkeletalMeshActor, u.SceneCapture2D, u.PointLight)): eas.destroy_actor(old)
bb = mesh.get_bounds()                    # 메시 공간 바운드
center = BASE + bb.origin; length = bb.box_extent.y * 2; height = bb.box_extent.z * 2
gun = eas.spawn_actor_from_class(u.SkeletalMeshActor, BASE)
smc = gun.skeletal_mesh_component; smc.set_skeletal_mesh_asset(mesh)
cap_actor = eas.spawn_actor_from_class(u.SceneCapture2D, center - u.Vector(500, 0, 0), u.Rotator(0, 0, 0))
cap = cap_actor.capture_component2d
# 촬영용 조명(레벨 해 방향과 상관없이 보이는 면을 밝힌다): 정면 위 주광 + 뒤쪽 보조광
LIGHTS = [(u.Vector(-300, -80, 160), globals().get("icon_key", 60000.0)), (u.Vector(-250, 120, -60), globals().get("icon_fill", 20000.0)), (u.Vector(250, 0, 150), globals().get("icon_rim", 15000.0))]
lights = []
for off, inten in LIGHTS:
    l = eas.spawn_actor_from_class(u.PointLight, center + off); lc = l.point_light_component
    lc.set_editor_property("intensity_units", u.LightUnits.UNITLESS); lc.set_intensity(inten)
    lc.set_attenuation_radius(1500.0); lc.set_cast_shadows(False); lights.append(l)
def setup():
    cap.set_editor_property("projection_type", u.CameraProjectionMode.ORTHOGRAPHIC)
    cap.set_editor_property("ortho_width", max(length / FILL, height / FILL))
    cap.set_editor_property("primitive_render_mode", u.SceneCapturePrimitiveRenderMode.PRM_USE_SHOW_ONLY_LIST)
    cap.show_only_actor_components(gun, False)
    cap.set_editor_property("capture_every_frame", False); cap.set_editor_property("capture_on_movement", False)
    pp = cap.get_editor_property("post_process_settings")   # 노출 고정(배경이 비어 자동 노출이 튀지 않게)
    pp.set_editor_property("override_auto_exposure_method", True); pp.set_editor_property("auto_exposure_method", u.AutoExposureMethod.AEM_MANUAL)
    pp.set_editor_property("override_auto_exposure_bias", True); pp.set_editor_property("auto_exposure_bias", globals().get("icon_exposure", 0.0))
    pp.set_editor_property("override_auto_exposure_apply_physical_camera_exposure", True); pp.set_editor_property("auto_exposure_apply_physical_camera_exposure", False)
    cap.set_editor_property("post_process_settings", pp); cap.set_editor_property("post_process_blend_weight", 1.0)
def shot(source, fmt):
    rt = u.RenderingLibrary.create_render_target2d(world, N, N, fmt, u.LinearColor(0, 0, 0, 0))
    cap.set_editor_property("texture_target", rt); cap.set_editor_property("capture_source", source)
    cap.capture_scene()
    return rt
try:
    setup()
    rt_col = shot(u.SceneCaptureSource.SCS_FINAL_COLOR_LDR, u.TextureRenderTargetFormat.RTF_RGBA8)
    col = u.RenderingLibrary.read_render_target(world, rt_col, False)          # Color 목록(0~255)
    rt_a = shot(u.SceneCaptureSource.SCS_SCENE_COLOR_HDR, u.TextureRenderTargetFormat.RTF_RGBA16F)
    hdr = u.RenderingLibrary.read_render_target_raw(world, rt_a, False)         # LinearColor 목록, a = 1 - 불투명도
finally:
    for a in [cap_actor, gun] + lights: eas.destroy_actor(a)

# PNG(RGBA8) 직접 쓰기
rows = bytearray()
for y in range(N):
    rows.append(0)
    base = y * N
    for x in range(N):
        c = col[base + x]; a = 1.0 - max(0.0, min(1.0, hdr[base + x].a))
        A = int(round(a * 255))
        rows += bytes((c.r if A else 0, c.g if A else 0, c.b if A else 0, A))
def chunk(t, d): return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xffffffff)
png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", N, N, 8, 6, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(bytes(rows), 6)) + chunk(b"IEND", b"")
tmp = os.path.join(u.Paths.project_saved_dir(), "WFIcon", ICON + ".png").replace("\\", "/")
os.makedirs(os.path.dirname(tmp), exist_ok=True); open(tmp, "wb").write(png)

task = u.AssetImportTask(); task.filename = tmp; task.destination_path = ICON_DIR; task.destination_name = ICON
task.automated = True; task.replace_existing = True; task.save = False
u.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
tex = u.load_asset(ICON_DIR + "/" + ICON)
ref = u.load_asset(ICON_DIR + "/T_Icon_AssaultRifle")    # 기존 아이콘과 같은 텍스처 설정
for p in ("compression_settings", "lod_group", "mip_gen_settings", "srgb", "never_stream"):
    try: tex.set_editor_property(p, ref.get_editor_property(p))
    except Exception: pass
eal.save_loaded_asset(tex, False)
opaque = sum(1 for i in range(0, N * N, 97) if hdr[i].a < 0.5)
u.log("%s %s saved (%dx%d, ortho %.1f cm, covered %.0f%% of samples) png=%s" % (TAG, tex.get_path_name(), N, N, cap.get_editor_property("ortho_width") if False else max(length / FILL, height / FILL), 100.0 * opaque / len(range(0, N * N, 97)), tmp))
