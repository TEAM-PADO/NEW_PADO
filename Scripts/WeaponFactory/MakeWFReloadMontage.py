# 조립 총 재장전 몽타주(탄창 교체)를 만든다. 에디터 콘솔: py "C:/Unreal Project/NEW_PADO/Scripts/WeaponFactory/MakeWFReloadMontage.py"
# 공용 MHC_MM_Rifle_Reload_Montage는 그대로 두고 복제본 AM_WF_Rifle_Reload에 Magazine Swap 노티파이 구간을 넣는다.
# 구간: 왼손이 탄창을 잡아 빼는 순간 ~ 다시 꽂는 순간(Docs/session_tools/wf/reload_timing.py로 잰 값, 몽타주 시각 초).
import unreal as u
SRC = "/Game/PADO/Player/Anims/MHC/Weapons/Rifle/MHC_MM_Rifle_Reload_Montage"
DST = "/Game/PADO/Item/Animation/AM_WF_Rifle_Reload"
OUT_TIME = globals().get("mag_out_time", 0.32); IN_TIME = globals().get("mag_in_time", 1.47)
eal = u.EditorAssetLibrary; abl = u.AnimationLibrary
mon = u.load_asset(DST) if eal.does_asset_exist(DST) else eal.duplicate_asset(SRC, DST)
TRACK = "MagazineSwap"
if TRACK in [str(t) for t in abl.get_animation_notify_track_names(mon)]:
    abl.remove_animation_notify_events_by_track(mon, TRACK)
else:
    abl.add_animation_notify_track(mon, TRACK)
cls = u.load_class(None, "/Script/PADO.PDAnimNotifyState_MagazineSwap")
abl.add_animation_notify_state_event(mon, TRACK, OUT_TIME, IN_TIME - OUT_TIME, cls)
eal.save_loaded_asset(mon, False)
evs = [(str(e.get_editor_property("notify_name")), round(abl.get_anim_notify_event_trigger_time(e), 3), round(abl.get_anim_notify_event_duration(e), 3)) for e in abl.get_animation_notify_events(mon)]
u.log("[ReloadMontage] %s notifies %s" % (mon.get_path_name(), evs))
