"""정조준 §24 B·C: 샷건 한 발씩 장전, 저격총 빈 탄창 장전 뒤 노리쇠 마무리를 탄창 트레이트에 넣는다.

몸 동작은 MakeReloadArmAnims.py가 만든 /Game/PADO/Player/Anims/Reload/A_PD_* (팩 1인칭 팔 동작을 우리 몸으로 옮김).
시간 값은 아래 표에서 바꾼다(기획 확정 전 제안 값). 다시 실행해도 같으면 저장하지 않는다.
에디터 콘솔: py "C:/Unreal Project/NEW_PADO/Scripts/WeaponFactory/ApplyPhasedReloads.py"
"""
import unreal

REL = '/Game/PADO/Player/Anims/Reload/'
# 샷건 한 발씩 장전은 사용자 결정(2026-12-02 "너무 지금 이상해서 그냥 일단 전으로 돌리자")으로 끈다.
# 예전처럼 장전 몽타주로 한 번에 채운다. 다시 켤 때 쓸 값은 SHOTGUN_PER_ROUND에 남겨 둔다(코드 기능은 그대로 있음).
SHOTGUN = {
    'reload_per_round': False,
    'per_round_start_animation': None, 'per_round_loop_animation': None, 'per_round_end_animation': None,
    'per_round_loop_item_animation': None, 'per_round_end_item_animation': None,
}
SHOTGUN_PER_ROUND = {
    'reload_per_round': True,
    'per_round_start_animation': REL + 'A_PD_Shotgun_ReloadStart', 'per_round_start_seconds': 0.4,
    'per_round_loop_animation': REL + 'A_PD_Shotgun_ReloadLoop', 'per_round_loop_seconds': 0.45,
    'per_round_end_animation': REL + 'A_PD_Shotgun_ReloadEnd', 'per_round_end_seconds': 0.5,
    'per_round_loop_item_animation': '/Game/Shotgun_87/Animations/Gun/A_Reload_First_and_Loop',
    'per_round_end_item_animation': '/Game/Shotgun_87/Animations/Gun/A_Reload_End',
}
# 저격총: 마무리 동작이 노리쇠를 맡으므로, 장전 중에 노리쇠를 늦게 당기던 총 동작(A_Sniper_Reload_FromDry_Bolt)은 뺀다.
SNIPER = {
    'empty_finish_animation': REL + 'A_PD_Sniper_Chamber', 'empty_finish_seconds': 1.0,
    'empty_finish_item_animation': '/Game/AW/Animations/Gun/A_chamber_round_Weapon',
    'reload_item_animation_empty': None,
}
# 샷건 손에 든 탄 한 발: 한 발 동작 동안 손에 보인다(Magazine Visual 트레이트, §20 E). 동작 시간 비율.
SHELL_WINDOW = (0.05, 0.55)


def apply(gun_name, values):
    gun = unreal.load_asset('/Game/PADO/Item/Definition/DA_Item_' + gun_name)
    trait = next(t for t in gun.get_editor_property('traits') if t and isinstance(t, unreal.PDItemMagazineTrait))
    changed = []
    for key, value in values.items():
        target = unreal.load_asset(value) if isinstance(value, str) else value
        if trait.get_editor_property(key) != target:
            trait.set_editor_property(key, target)
            changed.append(key)
    if changed:
        gun.modify()
        unreal.EditorAssetLibrary.save_loaded_asset(gun, False)
    unreal.log('[PR] %s changed %s' % (gun_name, changed or 'nothing'))


apply('Shotgun', SHOTGUN)
apply('SniperRifle', SNIPER)

loop = unreal.load_asset(REL + 'A_PD_Shotgun_ReloadLoop')
lib = unreal.AnimationLibrary
if 'MagazineSwap' in [str(t) for t in lib.get_animation_notify_track_names(loop)]:
    lib.remove_animation_notify_events_by_track(loop, 'MagazineSwap')
else:
    lib.add_animation_notify_track(loop, 'MagazineSwap')
length = loop.get_play_length()
lib.add_animation_notify_state_event(loop, 'MagazineSwap', SHELL_WINDOW[0] * length, (SHELL_WINDOW[1] - SHELL_WINDOW[0]) * length,
                                     unreal.load_class(None, '/Script/PADO.PDAnimNotifyState_MagazineSwap'))
unreal.EditorAssetLibrary.save_loaded_asset(loop, False)
unreal.log('[PR] shell in hand %.2f-%.2f s of %.2f s loop' % (SHELL_WINDOW[0] * length, SHELL_WINDOW[1] * length, length))
