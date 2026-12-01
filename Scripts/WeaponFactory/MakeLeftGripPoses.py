import unreal as u
# 정조준 §21 B: 총 손잡이별 왼손 손가락 자세(한 동작)를 플레이어 메타휴먼 몸 골격으로 만든다.
# 에디터 콘솔: py "C:/Unreal Project/NEW_PADO/Scripts/WeaponFactory/MakeLeftGripPoses.py"
# 원본: 각 총 팩의 1인칭 정조준 대기 애니(팩 마네킹 = UE5 마네킹 골격 이름) 첫 프레임.
# 팩 마네킹과 메타휴먼은 손가락 뼈 이름은 같지만 뼈 축이 달라 회전을 그대로 옮기면 손가락이 거꾸로 접힌다(처음 시도에서 확인).
# 그래서 프로젝트의 리타기터로 두 번 옮긴다: 팩(UE5 마네킹) → UEFN(RTG_HitReact_Manny_to_UEFN) → 메타휴먼(RTG_UEFN_to_MHC).
# 결과 첫 프레임의 손가락 뼈 로컬 변환을 /Game/PADO/Player/Anims/Grip/A_PD_LeftGrip_<종류>(2키 시퀀스)에 넣는다.
# 리타깃 중간 결과는 /Game/PADO/Player/Anims/Grip/Retarget 에 남는다(다시 돌리면 지우고 새로 만듦).
TAG = "[LeftGrip]"
BASE = "/Game/PADO/Player/Anims/MHC/Weapons/Rifle/MHC_MM_Rifle_Fire"
OUT = "/Game/PADO/Player/Anims/Grip"; TMP = OUT + "/Retarget"
GRIPS = {
    "Handguard": ("/Game/KS1_Assault_Rifle/Animations/Arms/Grip_Handguard/A_Ads_idle_KS1_Handguard", "/Game/KS1_Assault_Rifle/Demo/Character/SKM_Mannequin"),
    "Vertical": ("/Game/KS1_Assault_Rifle/Animations/Arms/Grip_Vertical/A_Ads_idle_KS1_Vertical", "/Game/KS1_Assault_Rifle/Demo/Character/SKM_Mannequin"),
    "Angled": ("/Game/KS1_Assault_Rifle/Animations/Arms/Grip_Angled/A_Ads_idle_KS1_Angled", "/Game/KS1_Assault_Rifle/Demo/Character/SKM_Mannequin"),
    "Pump": ("/Game/Shotgun_87/Animations/Arms/A_Ads_idle_Shotgun_87", "/Game/Shotgun_87/Demo/Character/SKM_Mannequin"),
    "PistolSupport": ("/Game/Pistol_EA/Animations/Arms/A_Ads_idle_Pistol_EA", "/Game/Pistol_EA/Demo/Character/SKM_Mannequin"),
    "Forend": ("/Game/AW/Animations/Arms/A_Ads_idle_Sniper_Aw", "/Game/AW/Demo/Character/SKM_Mannequin"),
}
RTG1 = "/Game/PADO/AI/Animations/HitReact/Rig/RTG_HitReact_Manny_to_UEFN"
RTG2 = "/Game/PADO/Player/Anims/MHC/Rig/RTG_UEFN_to_MHC"
UEFN = "/Game/PADO/GASP/Characters/UEFN_Mannequin/Meshes/SKM_UEFN_Mannequin"
MHC = "/Game/PADO/MHC/Echo/Body/SKM_MHC_Echo_BodyMesh"
FINGERS = [f % s for s in ("thumb", "index", "middle", "ring", "pinky") for f in ("%s_metacarpal_l", "%s_01_l", "%s_02_l", "%s_03_l")]
eal = u.EditorAssetLibrary; AP = u.AnimPoseExtensions; SP = u.AnimPoseSpaces.LOCAL
reg = u.AssetRegistryHelpers.get_asset_registry()
ad = lambda p: reg.get_asset_by_object_path(p + "." + p.split("/")[-1])
if eal.does_directory_exist(TMP): eal.delete_directory(TMP)
base = u.load_asset(BASE)
mhc_skel = u.load_asset(MHC).skeleton
assert base.get_editor_property("skeleton") == mhc_skel, "grip base sequence must be on the MHC body skeleton"
opts = u.AnimPoseEvaluationOptions()
for name, (src_path, src_mesh) in GRIPS.items():
    copy = "%s/S_%s" % (TMP, name)
    eal.duplicate_asset(src_path, copy)
    r1 = u.IKRetargetBatchOperation.duplicate_and_retarget([ad(copy)], u.load_asset(src_mesh), u.load_asset(UEFN), u.load_asset(RTG1), "", "", "", "_UEFN", TMP, False, False, True)
    p1 = str(r1[0].package_name)
    r2 = u.IKRetargetBatchOperation.duplicate_and_retarget([r1[0]], u.load_asset(UEFN), u.load_asset(MHC), u.load_asset(RTG2), "", "", "", "_MHC", TMP, False, False, True)
    p2 = str(r2[0].package_name)
    mhc_anim = u.load_asset(p2)
    pose = AP.get_anim_pose_at_time(mhc_anim, 0.0, opts)
    names = set(str(b) for b in AP.get_bone_names(pose))
    dst = "%s/A_PD_LeftGrip_%s" % (OUT, name)
    seq = u.load_asset(dst) if eal.does_asset_exist(dst) else eal.duplicate_asset(BASE, dst)
    # 복제 원본(사격)은 가산(메시 공간 회전) 애니다. 그대로 두면 평가 노드가 변화량만 내 손가락이 0 회전으로 접힌다 → 일반 자세로.
    seq.set_editor_property("additive_anim_type", u.AdditiveAnimationType.AAT_NONE)
    seq.set_editor_property("ref_pose_type", u.AdditiveBasePoseType.ABPT_NONE)
    ctrl = seq.get_editor_property("controller")
    ctrl.open_bracket(u.Text("left grip pose"), False)
    ctrl.set_number_of_frames(u.FrameNumber(1), False)
    done = 0
    for b in FINGERS:
        if b not in names: continue
        t = AP.get_bone_pose(pose, b, SP)
        ctrl.set_bone_track_keys(b, [t.translation, t.translation], [t.rotation, t.rotation], [t.scale3d, t.scale3d], False)
        done += 1
    ctrl.close_bracket(False)
    eal.save_loaded_asset(seq, False)
    u.log("%s %s <- %s via %s, %s: %d finger bones" % (TAG, name, src_path.split("/")[-1], p1.split("/")[-1], p2.split("/")[-1], done))
