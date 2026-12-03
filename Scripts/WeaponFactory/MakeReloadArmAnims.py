"""정조준 §24: 팩 1인칭 팔 장전 동작을 우리 몸(메타휴먼, SKEL_PADOPlayer)으로 옮긴다.

샷건 한 발씩 장전(시작·한 발·펌프)과 저격총 노리쇠 동작은 3인칭 몸 동작이 없어서, 팩의 1인칭 팔 동작을
왼손 손 모양 때와 같은 방법(팩 마네킹 → UEFN → 메타휴먼, 프로젝트 리타기터 2단)으로 옮긴다.
결과는 /Game/PADO/Player/Anims/Reload/A_PD_<이름> (몸 상체 슬롯 TPSUpperBody로 재생하면 상체만 쓰인다).
중간 결과는 /Game/PADO/Player/Anims/Reload/Retarget (다시 돌리면 지우고 새로 만듦).
에디터 콘솔: py "C:/Unreal Project/NEW_PADO/Scripts/WeaponFactory/MakeReloadArmAnims.py"
"""
import unreal

OUT = '/Game/PADO/Player/Anims/Reload'
TMP = OUT + '/Retarget'
# 결과 이름 -> (팩 1인칭 팔 동작, 팩 데모 마네킹)
ANIMS = {
    'Shotgun_ReloadStart': ('/Game/Shotgun_87/Animations/Arms/A_Reload_First_Shotgun_87', '/Game/Shotgun_87/Demo/Character/SKM_Mannequin'),
    'Shotgun_ReloadLoop': ('/Game/Shotgun_87/Animations/Arms/A_Reload_Loop_Shotgun_87', '/Game/Shotgun_87/Demo/Character/SKM_Mannequin'),
    'Shotgun_ReloadEnd': ('/Game/Shotgun_87/Animations/Arms/A_Reload_End_Shotgun_87', '/Game/Shotgun_87/Demo/Character/SKM_Mannequin'),
    'Sniper_Chamber': ('/Game/AW/Animations/Arms/A_chamber_round_Sniper_Aw', '/Game/AW/Demo/Character/SKM_Mannequin'),
}
RTG1 = '/Game/PADO/AI/Animations/HitReact/Rig/RTG_HitReact_Manny_to_UEFN'
RTG2 = '/Game/PADO/Player/Anims/MHC/Rig/RTG_UEFN_to_MHC'
UEFN = '/Game/PADO/GASP/Characters/UEFN_Mannequin/Meshes/SKM_UEFN_Mannequin'
MHC = '/Game/PADO/MHC/Echo/Body/SKM_MHC_Echo_BodyMesh'
eal = unreal.EditorAssetLibrary
registry = unreal.AssetRegistryHelpers.get_asset_registry()


def data(path):
    return registry.get_asset_by_object_path(path + '.' + path.split('/')[-1])


if eal.does_directory_exist(TMP):
    eal.delete_directory(TMP)
for name, (source, source_mesh) in ANIMS.items():
    copy = '%s/S_%s' % (TMP, name)
    eal.duplicate_asset(source, copy)
    first = unreal.IKRetargetBatchOperation.duplicate_and_retarget(
        [data(copy)], unreal.load_asset(source_mesh), unreal.load_asset(UEFN), unreal.load_asset(RTG1), '', '', '', '_UEFN', TMP, False, False, True)
    second = unreal.IKRetargetBatchOperation.duplicate_and_retarget(
        [first[0]], unreal.load_asset(UEFN), unreal.load_asset(MHC), unreal.load_asset(RTG2), '', '', '', '_MHC', TMP, False, False, True)
    result = '%s/A_PD_%s' % (OUT, name)
    if eal.does_asset_exist(result):
        eal.delete_asset(result)
    eal.duplicate_asset(str(second[0].package_name), result)
    anim = unreal.load_asset(result)
    unreal.log('[RA] %s <- %s: %.2f s, skeleton %s' % (result, source.split('/')[-1], anim.get_play_length(), anim.get_editor_property('skeleton').get_name()))

# 1인칭 팔 동작은 카메라에 맞춰 몸통을 뒤로 젖혀 총이 위로 들린다(2026-12-02 사진).
# 몸통(척추·목·머리)은 그 총의 3인칭 정조준 대기 자세 첫 프레임으로 고정하고 팔 동작만 남긴다.
POSTURE = {
    'Shotgun': '/Game/PADO/Player/Anims/MHC/Weapons/Shotgun/MHC_MF_Shotgun_Idle_ADS',
    'Sniper': '/Game/PADO/Player/Anims/MHC/Weapons/SniperRifle/MHC_MF_SniperRifle_Idle_ADS',
}
AP = unreal.AnimPoseExtensions
LOCAL = unreal.AnimPoseSpaces.LOCAL
for name in ANIMS:
    anim = unreal.load_asset('%s/A_PD_%s' % (OUT, name))
    posture = unreal.load_asset(POSTURE[name.split('_')[0]])
    pose = AP.get_anim_pose_at_time(posture, 0.0, unreal.AnimPoseEvaluationOptions())
    bones = [str(b) for b in AP.get_bone_names(pose) if str(b).startswith(('spine_', 'neck_')) or str(b) == 'head']
    frames = unreal.AnimationLibrary.get_num_frames(anim)
    controller = anim.get_editor_property('controller')
    controller.open_bracket(unreal.Text('keep 3rd person posture'), False)
    for bone in bones:
        t = AP.get_bone_pose(pose, bone, LOCAL)
        controller.set_bone_track_keys(bone, [t.translation] * (frames + 1), [t.rotation] * (frames + 1), [t.scale3d] * (frames + 1), False)
    controller.close_bracket(False)
    unreal.EditorAssetLibrary.save_loaded_asset(anim, False)
    unreal.log('[RA] %s posture from %s (%d bones)' % (name, posture.get_name(), len(bones)))

# 손 IK 끄기 커브(손 컨트롤 릭 CR_PDMetaHumanWeaponHands가 읽음): 동작하는 손이 총 손잡이에 붙잡히지 않게 한다.
# 샷건 장전은 왼손이 장전구로 가고(왼손 손 모양도 같은 커브로 풀림), 저격총 노리쇠는 오른손이 노리쇠를 당긴다.
RELEASE = {'Shotgun': 'DisableLeftHandIK', 'Sniper': 'DisableRightHandIK'}
lib = unreal.AnimationLibrary
for name in ANIMS:
    anim = unreal.load_asset('%s/A_PD_%s' % (OUT, name))
    curve = RELEASE[name.split('_')[0]]
    if not lib.does_curve_exist(anim, curve, unreal.RawCurveTrackTypes.RCT_FLOAT):
        lib.add_curve(anim, curve, unreal.RawCurveTrackTypes.RCT_FLOAT, False)
    length = anim.get_play_length()
    lib.add_float_curve_keys(anim, curve, [0.0, length], [1.0, 1.0])
    unreal.EditorAssetLibrary.save_loaded_asset(anim, False)
    unreal.log('[RA] %s curve %s = 1' % (name, curve))
