import unreal as u
# 정조준 §20(사용자 승인 2026-12-01 "A~D 승인, E는 ②"): 총별 3인칭 꺼내기·손 탄창 표현·빈 탄창 장전 총 동작(데이터만).
# 에디터 콘솔: py "C:/Unreal Project/NEW_PADO/Scripts/WeaponFactory/ApplyGunAnims.py"
# 실행 전 정의 원본을 Saved/Backup_Unsaved/gun_anims_before_20261201 에 복사한다(이미 있으면 덮지 않음).
# A. 꺼내기: 긴 총은 소총 꺼내기(MHC_MM_Rifle_Equip_Montage). 권총은 권총 꺼내기 그대로.
# B. 손 탄창: 라이플·저격총 = AM_WF_Rifle_Reload(탄창 교체 구간 0.32~1.47초) + Magazine Visual,
#    권총 = 권총 장전 몽타주 복제 AM_PD_Pistol_Reload(구간 PISTOL_OUT~PISTOL_IN) + Magazine Visual. 공용 원본 몽타주는 그대로.
#    손 위치(HandOffset)는 Docs/session_tools/wf/calib_hand_mag.py로 따로 잰다(여기서는 있던 값 유지).
# C. 빈 탄창 장전: 팩의 from_dry 총 동작에서 탄창·탄 뼈를 뺀 복사본(노리쇠·슬라이드만 남음)을 ReloadItemAnimationEmpty로.
import os, shutil
eal = u.EditorAssetLibrary; abl = u.AnimationLibrary
DEFS = "/Game/PADO/Item/Definition/DA_Item_%s"
ANIM = "/Game/PADO/Item/Animation"
RIFLE_EQUIP = "/Game/PADO/Player/Anims/MHC/Weapons/Rifle/MHC_MM_Rifle_Equip_Montage"
RIFLE_SWAP = ANIM + "/AM_WF_Rifle_Reload"
PISTOL_SRC = "/Game/PADO/Player/Anims/MHC/Weapons/Pistol/MHC_MM_Pistol_Reload_Montage"
PISTOL_SWAP = ANIM + "/AM_PD_Pistol_Reload"
# 권총 구간: 왼손이 손잡이 밑 탄창을 잡아 빼는 0.22초 ~ 다시 꽂고 떠나기 직전 1.37초(Docs/session_tools/wf/calib_hand_mag.py 거리 기록)
PISTOL_OUT = 0.22; PISTOL_IN = 1.37
LONG = ["AssaultRifle", "KS1Custom", "WFRifle03", "WFRifle04", "WFRifle10", "Shotgun", "SniperRifle"]
VISUAL = {   # 총: (장전 몽타주, 손 탄창 메시, 총의 탄창 뼈)
    "AssaultRifle": (RIFLE_SWAP, "/Game/KS1_Assault_Rifle/Meshes/SM_Mag_V1", "Magazine"),
    "SniperRifle": (RIFLE_SWAP, "/Game/AW/Meshes/SM_Magazine_Aw", "Magazine"),
    "Pistol": (PISTOL_SWAP, "/Game/Pistol_EA/Meshes/SM_93_Mag", "Magazine"),
    # 산탄총(사용자 결정 2026-12-01 "산탄 한 발 보이기"): 탄창이 없어 총에서 숨길 뼈가 없다(없는 이름 → 숨기지 않음).
    # 탄창 교체 구간 동안 왼손에 산탄 한 발만 보인다.
    "Shotgun": (RIFLE_SWAP, "/Game/Shotgun_87/Meshes/SM_Bullet_1987", "NoMagazine"),
}
EMPTY = {   # 총: (원본 빈 탄창 장전 총 동작, 만들 복사본)
    "AssaultRifle": ("/Game/KS1_Assault_Rifle/Animations/Gun/IronSight_Open/A_Reload_from_dry_IronSight_Open", ANIM + "/A_KS1_Reload_FromDry_Bolt"),
    "KS1Custom": ("/Game/KS1_Assault_Rifle/Animations/Gun/IronSight_Open/A_Reload_from_dry_IronSight_Open", ANIM + "/A_KS1_Reload_FromDry_Bolt"),
    "Pistol": ("/Game/Pistol_EA/Animations/Gun/A_Reload_from_dry_weapon", ANIM + "/A_Pistol_Reload_FromDry_Slide"),
}
bkdir = os.path.join(u.Paths.project_saved_dir(), "Backup_Unsaved", "gun_anims_before_20261201"); os.makedirs(bkdir, exist_ok=True)
for n in set(LONG) | set(VISUAL) | set(EMPTY):
    src = os.path.join(u.Paths.project_content_dir(), "PADO", "Item", "Definition", "DA_Item_%s.uasset" % n)
    if os.path.exists(src) and not os.path.exists(os.path.join(bkdir, os.path.basename(src))): shutil.copy2(src, bkdir)
# 권총 탄창 교체 몽타주(복제 + Magazine Swap 구간)
mon = u.load_asset(PISTOL_SWAP) if eal.does_asset_exist(PISTOL_SWAP) else eal.duplicate_asset(PISTOL_SRC, PISTOL_SWAP)
if "MagazineSwap" in [str(t) for t in abl.get_animation_notify_track_names(mon)]: abl.remove_animation_notify_events_by_track(mon, "MagazineSwap")
else: abl.add_animation_notify_track(mon, "MagazineSwap")
abl.add_animation_notify_state_event(mon, "MagazineSwap", PISTOL_OUT, PISTOL_IN - PISTOL_OUT, u.load_class(None, "/Script/PADO.PDAnimNotifyState_MagazineSwap"))
eal.save_loaded_asset(mon, False)
# 빈 탄창 장전 복사본: 탄창·탄 뼈 트랙을 뺀다(팩 팔 동작에 맞춘 탄창 이동이라 우리 손과 안 맞음, §12 1-B)
made = {}
for n, (src, dst) in EMPTY.items():
    if dst in made: continue
    if eal.does_asset_exist(dst): eal.delete_asset(dst)
    a = eal.duplicate_asset(src, dst)
    names = [str(b) for b in a.get_editor_property("skeleton").get_reference_pose().get_bone_names()]
    for b in names:
        if any(k in b for k in ("Magazine", "Mag_", "Bullet")): abl.remove_bone_animation(a, b, False, False)
    abl.finalize_bone_animation(a) if hasattr(abl, "finalize_bone_animation") else None
    eal.save_loaded_asset(a, False); made[dst] = a
# D. 1인칭 정조준 사격 반동 동작(뒤로 cm, 총구 듦 도): 화면 속 총만 움직이고 조준 방향·탄착은 그대로.
KICK = {"KS1Custom": (1.2, 0.8), "WFRifle03": (1.2, 0.8), "WFRifle04": (1.5, 1.0), "WFRifle10": (2.0, 1.5),
        "Pistol": (2.0, 3.0), "Shotgun": (4.0, 4.0), "SniperRifle": (3.0, 2.0)}
for n, (back, pitch) in KICK.items():
    d = u.load_asset(DEFS % n)
    fps = [t for t in d.get_editor_property("traits") if isinstance(t, u.PDItemFirstPersonAimTrait)]
    for t in fps: t.set_editor_property("fire_kick_back", back); t.set_editor_property("fire_kick_pitch", pitch)
    eal.save_loaded_asset(d, False)
    u.log("[GA] %s fire kick %.1f cm / %.1f deg %s" % (n, back, pitch, "ok" if fps else "NO FIRST PERSON AIM"))
for n in sorted(set(LONG) | set(VISUAL) | set(EMPTY)):
    d = u.load_asset(DEFS % n); notes = []
    traits = list(d.get_editor_property("traits"))
    for t in traits:
        cn = t.get_class().get_name()
        if cn == "PDItemDrawTrait" and n in LONG:
            t.set_editor_property("draw_montage", u.load_asset(RIFLE_EQUIP)); notes.append("draw=rifle")
        if cn == "PDItemMagazineTrait":
            if n in VISUAL: t.set_editor_property("reload_montage", u.load_asset(VISUAL[n][0])); notes.append("reload=" + VISUAL[n][0].split("/")[-1])
            if n in EMPTY:
                gm = d.get_editor_property("presentation").get_editor_property("skeletal_mesh")
                anim = made[EMPTY[n][1]]
                if gm and gm.skeleton == anim.get_editor_property("skeleton"):
                    t.set_editor_property("reload_item_animation_empty", anim); notes.append("empty=" + anim.get_name())
                else: notes.append("empty skipped (other skeleton)")
    if n in VISUAL:
        vis = [t for t in traits if t.get_class().get_name() == "PDItemMagazineVisualTrait"]
        v = vis[0] if vis else u.new_object(u.PDItemMagazineVisualTrait, d)
        v.set_editor_property("hand_magazine_mesh", u.load_asset(VISUAL[n][1])); v.set_editor_property("magazine_bone_name", VISUAL[n][2])
        v.set_editor_property("hand_socket_name", "hand_l")
        if not vis: traits.append(v)
        notes.append("visual=" + VISUAL[n][1].split("/")[-1])
    d.set_editor_property("traits", traits)
    eal.save_loaded_asset(d, False)
    u.log("[GA] %s: %s" % (n, ", ".join(notes)))
