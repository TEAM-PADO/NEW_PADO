"""총별 약탈자 장비 프리셋(DA_Raider_<이름>)을 만든다/갱신한다.

DA_Raider_Rifle(dev, 탄약 보충 정책 포함)을 복제해 첫 무기만 바꾸고, 예비탄은 그 총의 시작 탄종 × 한 탄창으로 맞춘다.
총 탄창 크기를 바꾼 뒤 다시 실행하면 예비탄 수량도 따라 맞춰진다. 적에게 지정하는 것은 이 스크립트가 하지 않는다.
에디터 콘솔: py "C:/Unreal Project/NEW_PADO/Scripts/WeaponFactory/MakeRaiderGunPresets.py"
"""
import unreal

SRC = '/Game/PADO/AI/BluePrints/Raider/DA_Raider_Rifle'
OUT = '/Game/PADO/AI/BluePrints/Raider/DA_Raider_'
AMMO = '/Game/PADO/Item/Definition/Ammo/'
# 프리셋 이름 -> 총 정의 이름
PRESETS = {'KS1': 'KS1Custom', 'WF03': 'WFRifle03', 'WF10': 'WFRifle10'}
eal = unreal.EditorAssetLibrary

for preset_name, gun_name in PRESETS.items():
    gun = unreal.load_asset('/Game/PADO/Item/Definition/DA_Item_' + gun_name)
    magazine = next(t for t in gun.get_editor_property('traits') if t and isinstance(t, unreal.PDItemMagazineTrait))
    capacity = magazine.get_editor_property('capacity')
    ammo_id = str(magazine.get_editor_property('starting_ammo_item_id').get_editor_property('tag_name'))
    path = OUT + preset_name
    preset = unreal.load_asset(path) if eal.does_asset_exist(path) else eal.duplicate_asset(SRC, path)
    preset.set_editor_property('primary_weapon', gun)
    items = []
    for item in preset.get_editor_property('starting_items'):
        definition = item.get_editor_property('definition')
        if definition and str(definition.get_editor_property('item_id').get_editor_property('tag_name')).startswith('Item.Id.Ammo.'):
            # 그 총의 시작 탄종으로 바꾼다(라이플 계열은 소총 일반탄).
            if str(definition.get_editor_property('item_id').get_editor_property('tag_name')) != ammo_id:
                raise RuntimeError('%s: preset ammo %s differs from gun starting ammo %s' % (path, definition.get_name(), ammo_id))
            item.set_editor_property('quantity', capacity)
        items.append(item)
    preset.set_editor_property('starting_items', items)
    eal.save_loaded_asset(preset, False)
    unreal.log('[RP] %s: %s, reserve %s' % (path.split('/')[-1], gun.get_name(),
               [(i.get_editor_property('definition').get_name(), i.get_editor_property('quantity')) for i in preset.get_editor_property('starting_items')]))
