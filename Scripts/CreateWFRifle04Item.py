# WeaponFactory 소총 시제품 아이템 정의(DA_Item_WFRifle04)를 KS1 소총 정의를 복제해 만든다.
# 에디터(GUI, PIE 아님)에서 실행: 콘솔 `py ".../Scripts/CreateWFRifle04Item.py"`
# - 반동(PDItemRecoilTrait)·집탄(사용 행동의 PDAimLineTraceTargeting)·탄창은 인스턴스 복제라 KS1과 따로 조정된다.
# - 외형: SKM_WFRifle04(BuildWFRifle04.py), 자세 AssaultRifle, 손 IK는 KS1 값 그대로.
# - 발사 시 총 메시에 Anim_Hull03_shoot을 재생한다(발사 시작 묶음에 Play Item Mesh Animation 추가).
import unreal as u

TAG = "[CreateWFRifle04Item]"
SRC = "/Game/PADO/Item/Definition/DA_Item_AssaultRifle"
DST = "/Game/PADO/Item/Definition/DA_Item_WFRifle04"
MESH = "/Game/PADO/Item/Mesh/WFRifle04/SKM_WFRifle04"
SHOOT = "/Game/WeaponFactory/Meshes/Hull/Hull03/Anim_Hull03_shoot"
eal = u.EditorAssetLibrary

d = u.load_asset(DST) if eal.does_asset_exist(DST) else eal.duplicate_asset(SRC, DST)
tag = u.GameplayTag(); tag.import_text('(TagName="Item.Id.Weapon.WFRifle04")')
d.set_editor_property("item_id", tag)
d.set_editor_property("display_name", u.Text("WF-04 소총"))
p = d.get_editor_property("presentation")
p.set_editor_property("skeletal_mesh", u.load_asset(MESH)); p.set_editor_property("static_mesh", None)
p.set_editor_property("grip_socket_name", "Grip")
d.set_editor_property("presentation", p)

ua = d.get_editor_property("use_action")
hooks = ua.get_editor_property("action_hooks")
anim = u.load_asset(SHOOT)
first = hooks[0]   # 발사 시작 묶음(탄 소모·발사 큐·소음)
frs = list(first.get_editor_property("fragments"))
frs = [f for f in frs if not isinstance(f, u.PDPlayItemMeshAnimationFragment)]
frag = u.new_object(u.PDPlayItemMeshAnimationFragment, ua)
frag.set_editor_property("animation", anim)
frs.append(frag)
# 구조체 필드는 인스턴스 편집이 막혀 있어 새 구조체로 바꿔 넣는다.
hooks[0] = u.PDActionHookStruct(hook_tag=first.get_editor_property("hook_tag"), fragments=frs)
ua.set_editor_property("action_hooks", hooks)
eal.save_loaded_asset(d, False)
u.log("%s %s id=%s mesh=%s hook0=%s" % (TAG, d.get_path_name(), d.get_editor_property("item_id").export_text() if hasattr(u.GameplayTag, "export_text") else "", d.get_editor_property("presentation").get_editor_property("skeletal_mesh").get_name(), [f.get_class().get_name() for f in d.get_editor_property("use_action").get_editor_property("action_hooks")[0].get_editor_property("fragments")]))
