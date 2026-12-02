import unreal as u
# 정조준 §21 B: 총별 왼손 손잡이 모양(HandIK.LeftHandGrip). 손가락 자세는 MakeLeftGripPoses.py, 그래프는 Scripts/AddLeftHandGripLayer.py.
# 에디터 콘솔: py "C:/Unreal Project/NEW_PADO/Scripts/WeaponFactory/ApplyLeftGrips.py"
GRIP = {"AssaultRifle": "HANDGUARD", "KS1Custom": "HANDGUARD", "WFRifle03": "VERTICAL", "WFRifle04": "HANDGUARD",
        "WFRifle10": "HANDGUARD", "Shotgun": "PUMP", "Pistol": "PISTOL_SUPPORT", "SniperRifle": "FOREND"}
for n, g in GRIP.items():
    d = u.load_asset("/Game/PADO/Item/Definition/DA_Item_" + n)
    pr = d.get_editor_property("presentation"); ik = pr.get_editor_property("hand_ik")
    ik.set_editor_property("left_hand_grip", getattr(u.PDLeftHandGrip, g))
    pr.set_editor_property("hand_ik", ik); d.set_editor_property("presentation", pr)
    u.EditorAssetLibrary.save_loaded_asset(d, False)
    u.log("[LG] %s -> %s" % (n, g))
