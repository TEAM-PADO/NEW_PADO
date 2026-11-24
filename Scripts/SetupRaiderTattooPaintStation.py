# 문신을 얼굴 위에 직접 그리는 작업용 레벨을 만든다(승인안: Docs/약탈자 프로토타입 작업 승인안.md §23).
# 에디터(GUI)에서 실행: 콘솔 `py ".../Scripts/SetupRaiderTattooPaintStation.py"` → L_RaiderTattooPaint가 열린다.
# - 문신 1~6 재질을 입힌 일반 약탈자 얼굴 6개(LOD0 고정, 라벨 Tattoo01~06)와 조명만 둔다. 게임 맵·약탈자 BP는 바꾸지 않는다.
# - 그리기: 모드를 Mesh Paint → 텍스처 페인트로 바꾸고 얼굴을 고른 뒤, 칠할 텍스처를 T_RaiderTattoo_0N_Mask로 고른다.
#   흰색 = 문신, 검정 = 지우기(마스크는 R 채널만 쓴다). 칠한 마스크는 문신의 LOD1·LOD3·LOD57 재질에 모두 반영된다.
# - 레벨이 이미 있으면 지우지 않고 그냥 연다.
import unreal

TAG = "[RaiderTattooPaint]"
LEVEL = "/Game/PADO/AI/BluePrints/Raider/Tattoo/L_RaiderTattooPaint"
FACE = "/Game/PADO/MHC/Raider/Grunt/RaiderGrunt/Face/SKM_MHC_RaiderGrunt_FaceMesh"
FOLDER = "/Game/PADO/AI/BluePrints/Raider/Tattoo"
SLOTS = {"head_LOD1_shader_shader": "LOD1", "head_LOD3_shader_shader": "LOD3", "head_LOD57_shader_shader": "LOD57"}
COUNT = 6
SPACING = 60.0  # 얼굴 간격(cm)
FACE_HEIGHT = 165.0  # 얼굴 메시는 발밑 기준이라 얼굴이 이 높이쯤에 온다

levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
editor = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)


def spawn(cls, location, rotation=unreal.Rotator(0.0, 0.0, 0.0), label=None):
    actor = actors.spawn_actor_from_class(cls, location, rotation)
    if label:
        actor.set_actor_label(label)
    return actor


if unreal.EditorAssetLibrary.does_asset_exist(LEVEL):
    levels.load_level(LEVEL)
    unreal.log(f"{TAG} opened existing {LEVEL}")
else:
    if not levels.new_level(LEVEL):
        raise RuntimeError(f"{TAG} could not create {LEVEL}")
    face_mesh = unreal.load_asset(FACE)
    # 조명: 정면 위에서 비추는 방향광 + 하늘(실시간 하늘빛)
    sun = spawn(unreal.DirectionalLight, unreal.Vector(0, 0, 400), unreal.Rotator(roll=0.0, pitch=-35.0, yaw=200.0), "Sun")
    sun.light_component.set_intensity(6.0)
    spawn(unreal.SkyAtmosphere, unreal.Vector(0, 0, 0), label="SkyAtmosphere")
    sky = spawn(unreal.SkyLight, unreal.Vector(0, 0, 300), label="SkyLight")
    sky.light_component.set_editor_property("real_time_capture", True)
    sky.light_component.set_editor_property("mobility", unreal.ComponentMobility.MOVABLE)
    for number in range(1, COUNT + 1):
        y = ((COUNT + 1) / 2.0 - number) * SPACING  # 카메라(+X)에서 볼 때 왼쪽부터 01
        # 메타휴먼 메시는 +Y를 바라보므로 -90도 돌려 +X(카메라 쪽)를 보게 한다.
        head = spawn(unreal.SkeletalMeshActor, unreal.Vector(0, y, 0), unreal.Rotator(roll=0.0, pitch=0.0, yaw=-90.0), f"Tattoo{number:02d}")
        mesh = head.skeletal_mesh_component
        mesh.set_skeletal_mesh_asset(face_mesh)
        for slot, lod in SLOTS.items():
            mesh.set_material_by_name(slot, unreal.load_asset(f"{FOLDER}/MI_RaiderGrunt_Face_{lod}_Tattoo{number:02d}"))
        mesh.set_forced_lod(1)  # 1 = LOD0 고정(가장 자세한 얼굴)
        # 번호는 머리 위에(편집기 아이콘이 얼굴을 가리지 않게 충분히 띄운다), 하늘에 묻히지 않게 진한 색
        text = spawn(unreal.TextRenderActor, unreal.Vector(0, y, FACE_HEIGHT + 55), unreal.Rotator(roll=0.0, pitch=0.0, yaw=180.0), f"Label{number:02d}")
        text.text_render.set_text(f"{number:02d}")
        text.text_render.set_editor_property("horizontal_alignment", unreal.HorizTextAligment.EHTA_CENTER)
        text.text_render.set_editor_property("world_size", 16.0)
        text.text_render.set_text_render_color(unreal.Color(r=20, g=20, b=20, a=255))
    levels.save_current_level()
    unreal.log(f"{TAG} created {LEVEL} with {COUNT} faces")

editor.set_level_viewport_camera_info(unreal.Vector(260, 0, FACE_HEIGHT), unreal.Rotator(roll=0.0, pitch=0.0, yaw=180.0))
