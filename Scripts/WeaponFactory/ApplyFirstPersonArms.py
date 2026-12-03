"""정조준 §23: 1인칭 정조준 총(권총·샷건·KS1·WF-03·WF-10·스나이퍼)에 우리 캐릭터와 같은 장갑·전투복 팔을 보이게 한다.

1인칭 조준 트레이트의 RigVisualMeshes에 MF 밀리터리 번들 원본(우리 Echo 장갑·상의의 원본, 같은 재질)을 넣는다.
비우면 예전처럼 팔 없이 총만 보인다. 다시 실행해도 같으면 저장하지 않는다.
에디터 콘솔: py "C:/Unreal Project/NEW_PADO/Scripts/WeaponFactory/ApplyFirstPersonArms.py"
"""
import unreal

ARMS = ['/Game/MF_Military_MegaBundle/Mesh/Female/Arms_Modules/F_Arms_Gloves_Tactical/SKM_F_Arms_Gloves_Tactical_bege',
        '/Game/MF_Military_MegaBundle/Mesh/Female/Clothes_Modules/Shirt_Combat/SKM_F_Shirt_Combat_Bege']
GUNS = ['Pistol', 'Shotgun', 'KS1Custom', 'WFRifle03', 'WFRifle10', 'SniperRifle']
# 정찰 소총(WF-10)은 팔을 보이지 않는다(사용자 2026-12-02: 화면을 신경 쓰이게 함).
NO_ARMS = ['WFRifle10']
# 권총은 팔을 앞으로 뻗어 상의 몸통·어깨가 카메라 앞을 가린다(2026-12-02 사진) → 장갑만.
GUN_ARMS = {'Pistol': ARMS[:1]}

for name in GUNS:
    asset = unreal.load_asset('/Game/PADO/Item/Definition/DA_Item_' + name)
    trait = next(t for t in asset.get_editor_property('traits') if t and isinstance(t, unreal.PDItemFirstPersonAimTrait))
    meshes = [] if name in NO_ARMS else [unreal.load_asset(p) for p in GUN_ARMS.get(name, ARMS)]
    before = [m.get_name() for m in trait.get_editor_property('rig_visual_meshes') if m]
    if before != [m.get_name() for m in meshes]:
        trait.set_editor_property('rig_visual_meshes', meshes)
        asset.modify()
        unreal.EditorAssetLibrary.save_loaded_asset(asset, False)
    unreal.log('[FA] %s arms %s -> %s' % (name, before, [m.get_name() for m in trait.get_editor_property('rig_visual_meshes')]))
