# 약탈자 보스의 화염방사기 견착 자세를 BP에 넣는다(약탈자 승인안 §34).
# 에디터(GUI, PIE 아님)에서 실행: 콘솔 `py ".../Scripts/SetRaiderBossShoulderGrip.py"`
# - 손목 노드가 몸 공간 대체 회전이어야 한다(SetRaiderBossGripAbsoluteWrist.py). 그러면 RightHandPose = 오른손 위치·회전.
# - 값은 PIE에서 개머리판 끝을 오른쪽 어깨 포켓(가슴 앞면 +2.5cm — 대기 동작 중 가장 나온 가슴 기준, 오른쪽 13cm, 캡슐 중심 위 50cm)에 대고
#   총구를 정면(안쪽 5°, 아래 3°)으로 두도록 계산한 것.
# - 팔꿈치 방향·왼손 그립·어깨 내밀기는 SetRaiderBossElbows.py, AddRaiderBossShoulderAfterRig.py.
import unreal as u

TAG = "[RaiderBossShoulderGrip]"
LOC = u.Vector(*globals().get("hand_loc", (-23.0, 43.0, 128.67)))   # §39: 오른쪽으로 9cm(위팔이 가슴에서 떨어지게), 앞으로 1.5cm(개머리판). §46에서 앞으로 옮겨 보니 전투 자세에서 팔이 다 펴져 되돌림
ROT = u.Rotator(-18.32, -7.28, -95.20)   # (roll, pitch, yaw)

boss = u.load_asset("/Game/PADO/AI/BluePrints/Raider/BP_PDRaiderBoss")
sub = u.get_engine_subsystem(u.SubobjectDataSubsystem)
lib = u.SubobjectDataBlueprintFunctionLibrary
for h in sub.k2_gather_subobject_data_for_blueprint(boss):
    o = lib.get_object(sub.k2_find_subobject_data_from_handle(h))
    if o and o.get_name().replace("_GEN_VARIABLE", "") == "RightHandPose":
        o.set_editor_property("relative_location", LOC)
        o.set_editor_property("relative_rotation", ROT)
        u.BlueprintEditorLibrary.compile_blueprint(boss)
        u.EditorAssetLibrary.save_loaded_asset(boss, False)
        u.log(f"{TAG} RightHandPose = {LOC} / {ROT}; saved {boss.get_name()}")
        break
