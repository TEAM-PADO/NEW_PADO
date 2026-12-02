"""정조준 §22: 라이플 계열 4종의 역할별 밸런스(WF-04는 사용하지 않기로 해 2026-12-02 제외, 원래 값으로 되돌림)(사용자 결정 2026-12-02 "밸런스 저렇게 잡고").

라이플 = 기준, WF-03 = 안정형, WF-10 = 지정사수(반자동), KS1 개조형 = 최상급.
값은 아래 ROLES 표 하나에서 바꾼다. 다시 실행해도 같은 값이면 저장하지 않는다.
라이플(시트 행 있음)은 시트가 관리하지 않는 좌우 반동만 바꾼다(피해·연사·탄창·재장전은 Weapons.csv 그대로).
재장전 시간은 몽타주의 Reload Complete 시각 / 원하는 초 = ReloadSpeed 로 넣는다(ApplyItemData.py와 같은 방식).
에디터 콘솔: py "C:/Unreal Project/NEW_PADO/Scripts/WeaponFactory/ApplyRifleRoles.py"
"""
import unreal

DEF = '/Game/PADO/Item/Definition/DA_Item_'
# None = 그대로 둔다.
ROLES = {
    'AssaultRifle': dict(damage=None, interval=None, mode=None, capacity=None, reload=None, pitch=None, yaw=0.4),
    'WFRifle03': dict(damage=22.0, interval=0.15, mode='Auto', capacity=24, reload=2.6, pitch=0.9, yaw=0.2),
    # WF-10 탄창은 24: 탄약 묶음 = 그 탄을 쓰는 총 중 가장 작은 탄창(UPDItemCatalog::FindBundleSize)이라 20이면 소총 탄 묶음이 20이 된다(2026-12-02 테스트 실패로 확인).
    'WFRifle10': dict(damage=34.0, interval=0.25, mode='Semi', capacity=24, reload=2.6, pitch=1.8, yaw=0.3),
    'KS1Custom': dict(damage=24.0, interval=0.13, mode='Auto', capacity=30, reload=2.2, pitch=1.0, yaw=0.25),
}
MODES = {'Semi': unreal.PDFireMode.SEMI_AUTOMATIC, 'Auto': unreal.PDFireMode.AUTOMATIC}


def trait(asset, cls):
    return next(t for t in asset.get_editor_property('traits') if t and isinstance(t, cls))


def damage_fragment(action):
    for hook in action.get_editor_property('action_hooks'):
        for fragment in hook.get_editor_property('fragments'):
            if fragment and fragment.get_name() == 'PDApplyGameplayEffectFragment_Damage':
                return fragment
    raise RuntimeError(action.get_path_name() + ': no damage fragment')


def get_damage(action):
    for value in damage_fragment(action).get_editor_property('effect_recipe').get_editor_property('set_by_callers'):
        if str(value.get_editor_property('data_tag').get_editor_property('tag_name')) == 'Data.Damage':
            return value.get_editor_property('magnitude')
    return None


def set_damage(action, damage):
    # 배열 안 구조체 칸은 파이썬으로 직접 못 고친다 → 다시 만들어 넣는다(다른 값 유지).
    fragment = damage_fragment(action)
    recipe = fragment.get_editor_property('effect_recipe')
    values = []
    for value in recipe.get_editor_property('set_by_callers'):
        data_tag = value.get_editor_property('data_tag')
        is_damage = str(data_tag.get_editor_property('tag_name')) == 'Data.Damage'
        values.append(unreal.PDSetByCallerValueStruct(data_tag=data_tag, magnitude=damage if is_damage else value.get_editor_property('magnitude')))
    recipe.set_editor_property('set_by_callers', values)
    fragment.set_editor_property('effect_recipe', recipe)


for name, role in ROLES.items():
    asset = unreal.load_asset(DEF + name)
    action = asset.get_editor_property('use_action')
    magazine = trait(asset, unreal.PDItemMagazineTrait)
    recoil = trait(asset, unreal.PDItemRecoilTrait)
    before = (get_damage(action), action.get_editor_property('shot_interval'), str(action.get_editor_property('fire_mode')),
              magazine.get_editor_property('capacity'), round(magazine.get_editor_property('reload_speed'), 4),
              recoil.get_editor_property('pitch_per_shot'), recoil.get_editor_property('yaw_per_shot_max'))
    if role['damage'] is not None:
        set_damage(action, role['damage'])
    if role['interval'] is not None:
        action.set_editor_property('shot_interval', role['interval'])
    if role['mode'] is not None:
        action.set_editor_property('fire_mode', MODES[role['mode']])
    if role['capacity'] is not None:
        magazine.set_editor_property('capacity', role['capacity'])
    if role['reload'] is not None:
        complete = unreal.PDItemAuthoringLibrary.get_reload_complete_time(asset)
        magazine.set_editor_property('reload_speed', complete / role['reload'])
    if role['pitch'] is not None:
        recoil.set_editor_property('pitch_per_shot', role['pitch'])
    if role['yaw'] is not None:
        recoil.set_editor_property('yaw_per_shot_min', -role['yaw'])
        recoil.set_editor_property('yaw_per_shot_max', role['yaw'])
    after = (get_damage(action), action.get_editor_property('shot_interval'), str(action.get_editor_property('fire_mode')),
             magazine.get_editor_property('capacity'), round(magazine.get_editor_property('reload_speed'), 4),
             recoil.get_editor_property('pitch_per_shot'), recoil.get_editor_property('yaw_per_shot_max'))
    if after != before:
        asset.modify()
        unreal.EditorAssetLibrary.save_loaded_asset(asset, False)
    unreal.log('[RR] %s (damage, interval, mode, capacity, reload speed, pitch, yaw) %s -> %s' % (name, before, after))
