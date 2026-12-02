"""BP_PADOPlayer에 정조준·견착 카메라 설정을 다시 넣는다(정조준 승인안 §3·§6·§11·§18·§21 A).

다른 브랜치 병합으로 BP_PADOPlayer가 통째로 바뀌어도, 그 사람의 변경(머리 메시·카메라 회전 지연 등)은 두고
아래 값만 다시 넣는다. 이미 같은 값이면 바꾸지 않는다. 바뀐 게 있을 때만 컴파일·저장한다.
  - 견착 카메라 ShoulderedCameraPose: 팔 길이 160, 위치 (0, 85, 55), 시야각 72
  - 1인칭 조준 컴포넌트(FirstPersonAim): SightAlignSpeed 30, SwapAlpha 0.6, ViewBlendSpeed 6, FirstPersonScale 1.0
  - 카메라가 몸에 가까우면 몸을 투명하게 하는 CameraFade(UPDCameraFadeComponent, 값은 C++ 기본값) 컴포넌트가 없으면 추가

에디터(GUI) 콘솔: py "C:/Unreal Project/NEW_PADO/Scripts/RestorePlayerAimCamera.py"
다른 BP에 시험할 때: py "C:/Unreal Project/NEW_PADO/Scripts/RestorePlayerAimCamera.py" /Game/경로/BP_이름
"""
import sys

import unreal

TARGET = sys.argv[1] if len(sys.argv) > 1 else '/Game/PADO/Player/BP_PADOPlayer'
SHOULDERED = 'ArmLength=160.000000,SocketOffset=(X=0.000000,Y=85.000000,Z=55.000000),FieldOfView=72.000000'
AIM = {'sight_align_speed': 30.0, 'swap_alpha': 0.6, 'view_blend_speed': 6.0, 'first_person_scale': 1.0}
FADE_NAME = 'CameraFade'
TAG = '[RestorePlayer]'


def handles(bp):
    subsystem = unreal.get_engine_subsystem(unreal.SubobjectDataSubsystem)
    return subsystem, subsystem.k2_gather_subobject_data_for_blueprint(bp)


def subobjects(bp):
    lib = unreal.SubobjectDataBlueprintFunctionLibrary
    _, found = handles(bp)
    out = []
    for handle in found:
        data = lib.get_data(handle)
        obj = lib.get_object(data)
        if obj:
            out.append((handle, str(lib.get_variable_name(data)), obj))
    return out


bp = unreal.load_asset(TARGET)
if not bp:
    raise RuntimeError(TAG + ' not found: ' + TARGET)
changes = []

# 1. 견착 카메라
cdo = unreal.get_default_object(bp.generated_class())
pose = cdo.get_editor_property('shouldered_camera_pose')
if pose.export_text() != '(' + SHOULDERED + ')':
    pose.import_text('(' + SHOULDERED + ')')
    cdo.set_editor_property('shouldered_camera_pose', pose)
    changes.append('shouldered camera pose')

# 2. 1인칭 조준 컴포넌트 값
aim = next((obj for _, _, obj in subobjects(bp) if isinstance(obj, unreal.PDFirstPersonAimComponent)), None)
if not aim:
    raise RuntimeError(TAG + ' no First Person Aim component in ' + TARGET)
for key, value in AIM.items():
    if abs(aim.get_editor_property(key) - value) > 1e-4:
        aim.set_editor_property(key, value)
        changes.append(key)

# 3. CameraFade 컴포넌트
if not any(isinstance(obj, unreal.PDCameraFadeComponent) for _, _, obj in subobjects(bp)):
    subsystem, found = handles(bp)
    root = found[0]
    params = unreal.AddNewSubobjectParams(parent_handle=root, new_class=unreal.PDCameraFadeComponent, blueprint_context=bp)
    handle, fail = subsystem.add_new_subobject(params)
    if not fail.is_empty():
        raise RuntimeError(TAG + ' could not add CameraFade: ' + str(fail))
    subsystem.rename_subobject_member_variable(bp, handle, unreal.Name(FADE_NAME))
    changes.append('CameraFade component')

if changes:
    unreal.BlueprintEditorLibrary.compile_blueprint(bp)
    unreal.EditorAssetLibrary.save_loaded_asset(bp, False)

# 결과 확인(다시 읽기)
cdo = unreal.get_default_object(bp.generated_class())
aim = next((obj for _, _, obj in subobjects(bp) if isinstance(obj, unreal.PDFirstPersonAimComponent)), None)
fade = [name for _, name, obj in subobjects(bp) if isinstance(obj, unreal.PDCameraFadeComponent)]
unreal.log('%s %s changed %s | shouldered %s | aim %s | fade %s' % (
    TAG, TARGET, changes or 'nothing', cdo.get_editor_property('shouldered_camera_pose').export_text(),
    {k: round(aim.get_editor_property(k), 3) for k in AIM}, fade))
