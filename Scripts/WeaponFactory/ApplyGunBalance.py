import unreal as u
# 정조준 §15·§19: 배율 조준경 흔들림과 숨 참기(정조준 중 Shift)만 넣는다.
# 사격 간격·탄창·반동·피해(피해 효과의 Data.Damage = 기획 시트 Plan/데이터/Weapons.csv의 BaseDamage,
# Scripts/ApplyItemData.py가 넣음)는 건드리지 않는다(사용자 결정 "기획대로").
# (흔들림 도, 걸을 때 배수, 숨 참기 초, 숨 회복 초)
SWAY = {"SniperRifle": (0.35, 2.5, 4.0, 5.0), "WFRifle10": (0.15, 2.0, 4.0, 4.0)}
eal = u.EditorAssetLibrary
for name, (angle, moving, hold, recover) in SWAY.items():
    d = u.load_asset("/Game/PADO/Item/Definition/DA_Item_%s" % name)
    done = False
    for t in d.get_editor_property("traits"):
        if isinstance(t, u.PDItemFirstPersonAimTrait):
            t.set_editor_property("scope_sway_angle", angle); t.set_editor_property("moving_sway_multiplier", moving)
            t.set_editor_property("hold_breath_seconds", hold); t.set_editor_property("breath_recover_seconds", recover)
            done = True
    eal.save_loaded_asset(d, False)
    u.log("[GB] %s sway %.2f (moving x%.1f) hold breath %.1fs recover %.1fs %s" % (name, angle, moving, hold, recover, "ok" if done else "NO AIM TRAIT"))
