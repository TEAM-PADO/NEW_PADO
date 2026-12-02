# 정조준 §12 1-A: 3인칭 사격 때 총 메시 동작(노리쇠·슬라이드·볼트)을 발사 묶음 OnExecuteStart에 붙인다.
# 에디터(PIE 아님) 콘솔: py "C:/Unreal Project/NEW_PADO/Scripts/WeaponFactory/ApplyGunFireAnims.py"
# 다시 돌려도 같은 결과: 기존 Play Item Mesh Animation 조각을 지우고 아래 동작으로 하나만 둔다.
# KS1 개조형·조립 소총 3종은 CreateWFGunItem.py가, 샷건은 기존 값 그대로라 여기서 다루지 않는다.
import unreal as u
TAG = "[ApplyGunFireAnims]"
eal = u.EditorAssetLibrary
ANIMS = {
    "DA_Item_AssaultRifle": "/Game/KS1_Assault_Rifle/Animations/Gun/IronSight_Open/A_Fire_Auto_IronSight_Open",
    "DA_Item_Pistol": "/Game/Pistol_EA/Animations/Gun/A_Fire_Hip_Weapon",
    "DA_Item_SniperRifle": "/Game/AW/Animations/Gun/A_chamber_round_Weapon",
}
for name, anim in ANIMS.items():
    d = u.load_asset("/Game/PADO/Item/Definition/" + name)
    mesh = d.get_editor_property("presentation").get_editor_property("skeletal_mesh")
    a = u.load_asset(anim)
    if not a or not mesh or a.get_editor_property("skeleton") != mesh.get_editor_property("skeleton"):
        u.log_warning("%s %s: 동작 %s가 없거나 총 골격과 다릅니다 — 건너뜀" % (TAG, name, anim)); continue
    ua = d.get_editor_property("use_action")
    hooks = ua.get_editor_property("action_hooks")
    first = hooks[0]
    frs = [f for f in first.get_editor_property("fragments") if not isinstance(f, u.PDPlayItemMeshAnimationFragment)]
    frag = u.new_object(u.PDPlayItemMeshAnimationFragment, ua); frag.set_editor_property("animation", a); frs.append(frag)
    hooks[0] = u.PDActionHookStruct(hook_tag=first.get_editor_property("hook_tag"), fragments=frs)
    ua.set_editor_property("action_hooks", hooks)
    eal.save_loaded_asset(d, False)
    u.log("%s %s <- %s (%.2fs)" % (TAG, name, anim.split("/")[-1], a.get_play_length()))

# 정조준 §12 1-B(장전 때 총 메시 동작)는 넣지 않는다: 팩의 보통 장전 총 동작은 탄창만 움직이고(약 62~66cm),
# 우리 캐릭터 손과 위치가 달라 탄창이 공중에서 따로 움직인다. 기능(탄창 특성 Reload Item Animation)은 코드에 남겨 둠.
