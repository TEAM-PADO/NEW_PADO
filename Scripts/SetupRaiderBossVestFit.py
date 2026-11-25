# 약탈자 보스가 공용 엘리트 조끼를 입을 때 커진 몸에 맞춘 전용 메시를 입게 한다(약탈자 승인안 §30).
# 에디터(GUI)에서 실행: 콘솔 `py ".../Scripts/SetupRaiderBossVestFit.py"`
# - DA_Item_Vest_Elite → Equipment Visual → Body Skeletal Meshes에 "보스 몸 → 보스 전용 조끼" 한 줄만 넣고 그 에셋만 저장한다.
# - 다른 몸(Frigate 등) 줄과 기본 메시는 그대로 둔다. 이미 들어 있으면 아무것도 저장하지 않는다.
import unreal

TAG = "[RaiderBossVest]"
ITEM = "/Game/PADO/Item/Definition/Equipment/DA_Item_Vest_Elite"
BODY = "/Game/PADO/MHC/Raider/BossMuscular/RaiderBossMuscular/Body/SKM_MHC_Raider_Muscular_BodyMesh"
VEST = "/Game/PADO/MHC/Raider/BossMuscular/RaiderBossMuscular/Clothing/SKM_RaiderBoss_Vest_Elite"

item = unreal.load_asset(ITEM)
body = unreal.load_asset(BODY)
vest = unreal.load_asset(VEST)
if not item or not body or not vest:
    raise RuntimeError(f"{TAG} missing asset: item={item} body={body} vest={vest}")
visual = next((t for t in item.get_editor_property("traits") if isinstance(t, unreal.PDItemEquipmentVisualTrait)), None)
if not visual:
    raise RuntimeError(f"{TAG} no equipment visual trait on {ITEM}")

meshes = visual.get_editor_property("body_skeletal_meshes")
current = meshes.get(body)
if current == vest:
    unreal.log(f"{TAG} already set: {body.get_name()} -> {vest.get_name()}")
else:
    meshes[body] = vest
    item.modify()
    visual.modify()
    visual.set_editor_property("body_skeletal_meshes", meshes)
    unreal.EditorAssetLibrary.save_loaded_asset(item, False)
    unreal.log(f"{TAG} {body.get_name()} -> {vest.get_name()} (was {current}); saved {item.get_name()}")
unreal.log(f"{TAG} entries={ {k.get_name(): v.get_name() for k, v in visual.get_editor_property('body_skeletal_meshes').items()} }")
