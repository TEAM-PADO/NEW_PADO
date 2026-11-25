# 약탈자 보스 화염방사기: 왼손으로 총 아래 가스통을 쥔다(약탈자 승인안 §37).
# 에디터(GUI, PIE 아님)에서 실행: 콘솔 `py ".../Scripts/SetRaiderBossLeftGripCanister.py"`.
# - LeftHandGrip = 왼손 손바닥 중심(총 로컬). 왼손 뼈 회전 = LeftHandGrip 회전(공용 리그가 손뼈를 손바닥에서 손가락 반대쪽 4cm에 둠).
# - 왼손 뼈 축: X = 손가락 방향, Z = 검지→새끼, 손바닥은 -Y 쪽.
# - 가스통: 총 로컬 중심축 (0, -13.4), 세로(Z 약 -1 ~ -12.5), 반지름 약 4cm. 총 로컬 +X = 보스 왼쪽, +Y = 총구 쪽, +Z = 위.
# - 망치 쥐기: 손바닥은 가스통 왼쪽 뒤에 붙고 손가락은 앞으로 감아 돈다, 검지가 위.
import unreal as u

TAG = "[RaiderBossLeftGripCanister]"
PALM = u.Vector(*globals().get("palm", (5.6, -13.4, -6.5)))
FINGERS = u.Vector(*globals().get("fingers", (-0.1, 1.0, 0.15)))     # 손가락 방향(총 로컬)
DOWN = u.Vector(0.0, 0.0, -1.0)                                       # 검지→새끼

rot = u.MathLibrary.make_rot_from_xz(FINGERS.normal(), DOWN)
boss = u.load_asset("/Game/PADO/AI/BluePrints/Raider/BP_PDRaiderBoss")
sub = u.get_engine_subsystem(u.SubobjectDataSubsystem)
for h in sub.k2_gather_subobject_data_for_blueprint(boss):
    o = u.SubobjectDataBlueprintFunctionLibrary.get_object(sub.k2_find_subobject_data_from_handle(h))
    if o and o.get_name().replace("_GEN_VARIABLE", "") == "LeftHandGrip":
        o.set_editor_property("relative_location", PALM)
        o.set_editor_property("relative_rotation", rot)
        u.BlueprintEditorLibrary.compile_blueprint(boss)
        u.EditorAssetLibrary.save_loaded_asset(boss, False)
        u.log(f"{TAG} LeftHandGrip = {PALM} / {rot}; saved {boss.get_name()}")
        break
