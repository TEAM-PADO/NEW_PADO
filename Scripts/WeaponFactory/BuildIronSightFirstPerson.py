import unreal as u, sys
# 권총·산탄총 1인칭 기계식 조준(가늠자-가늠쇠 일자). 정조준 작업 승인안 §16(사용자 승인 2026-12-01).
# 에디터(PIE 아님) 콘솔: py "C:/Unreal Project/NEW_PADO/Scripts/WeaponFactory/BuildIronSightFirstPerson.py" Pistol|Shotgun [눈 거리 cm] [1인칭 화각]
# 다시 돌려도 같은 결과:
# - 판매 팩 원본 메시를 /Game/PADO/Item/Mesh/<총>/SKM_<총>으로 복제(원본은 그대로)하고 Sight(앞 가늠쇠 끝)·SightRear(뒤 가늠자) 소켓을 단다.
#   Sight의 앞(X)축 = 가늠자→가늠쇠 방향이라, 컴포넌트가 이 축을 시선에 맞추면 가늠자·가늠쇠·목표가 일직선이 된다.
#   위치는 메시 윗면 단면으로 잰 값(Docs/session_tools/wf/sight_profile.py, 총 앞 = +Y):
#     권총: 가늠자 윗면 z 10.91(y -1.5, 홈 바닥 10.58) → 가늠쇠 끝 z 10.76(y 19.3). 가늠쇠 끝을 가늠자 윗면 높이에 맞추는 일반 조준 그림.
#     산탄총: 기관부 윗면 홈은 z 6.31(y 13.5)이지만 공이치기가 z 6.94(y 11~12)로 더 높아, 공이치기 바로 위(y 12, z 7.0) → 앞 구슬 z 6.68(y 67).
#       눈은 그 뒤 22cm(개머리 위). 홈 높이·눈 8cm로 하면 시선이 공이치기·기관부 안을 지나 총 안쪽이 보였다.
# - 정의에 1인칭 조준 특성: 그 팩의 데모 마네킹 팔 + 그 팩의 A_Ads_idle/walk/Fire, 배율 없음, 부품 없음. 외형 = 새 메시.
GUNS = {
    "Pistol": {"src": "/Game/Pistol_EA/Meshes/SKM_Pistol_EA", "pack": "/Game/Pistol_EA", "suffix": "Pistol_EA",
               "rear": (0.06, -1.5, 10.91), "front": (0.06, 19.3, 10.76), "gun_fire": "/Game/Pistol_EA/Animations/Gun/A_Ads_Fire_weapon",
               "eye": 30.0, "fov": 0.0},
    "Shotgun": {"src": "/Game/Shotgun_87/Meshes/SKM_Shotgun_87", "pack": "/Game/Shotgun_87", "suffix": "Shotgun_87",
                "rear": (0.0, 12.0, 7.0), "front": (0.0, 67.0, 6.68), "gun_fire": "/Game/Shotgun_87/Animations/Gun/A_Ads_Fire",
                "eye": 22.0, "fov": 0.0},
}
NAME = sys.argv[1]
C = dict(GUNS[NAME])
if len(sys.argv) > 2: C["eye"] = float(sys.argv[2])
if len(sys.argv) > 3: C["fov"] = float(sys.argv[3])
TAG = "[BuildIronFP]"
FOLDER = "/Game/PADO/Item/Mesh/%s" % NAME; GUN = FOLDER + "/SKM_%s" % NAME; DEF = "/Game/PADO/Item/Definition/DA_Item_%s" % NAME
eal = u.EditorAssetLibrary
if not eal.does_asset_exist(GUN): eal.duplicate_asset(C["src"], GUN)
gun = u.load_asset(GUN)
# 뿌리 뼈 위치(컴포넌트 공간): 임시 액터로 읽고 지운다(맵 저장 안 함).
eas = u.get_editor_subsystem(u.EditorActorSubsystem)
tmp = eas.spawn_actor_from_class(u.SkeletalMeshActor, u.Vector(0, 0, 0), u.Rotator(0, 0, 0), True)
tc = tmp.skeletal_mesh_component; tc.set_skeletal_mesh_asset(gun)
root_name = tc.get_bone_name(0)
root_cs = tc.get_socket_transform(root_name, u.RelativeTransformSpace.RTS_COMPONENT)
eas.destroy_actor(tmp)
rear = u.Vector(*C["rear"]); front = u.Vector(*C["front"])
line = front - rear
aim = u.MathLibrary.make_rot_from_x(line)   # 소켓 X축 = 가늠자→가늠쇠
targets = {"Sight": u.Transform(front, aim, u.Vector(1, 1, 1)), "SightRear": u.Transform(rear, aim, u.Vector(1, 1, 1))}
smes = u.get_editor_subsystem(u.SkeletalMeshEditorSubsystem)
for n in targets:
    found = [gun.get_socket_by_index(i) for i in range(gun.num_sockets()) if str(gun.get_socket_by_index(i).socket_name) == n]
    if any(s.get_outer() != gun for s in found):
        u.log_warning("%s 소켓 %s가 골격에도 있어 건드리지 않습니다" % (TAG, n)); continue
    for _ in range(len(found)): smes.remove_socket(gun, n)
root_inv = root_cs.inverse()
for sname, t in targets.items():
    local = t * root_inv
    s = u.SkeletalMeshSocket(outer=gun)
    s.set_socket_parent(gun, root_name)
    s.set_socket_local_transform(u.Transform(local.translation, local.rotation.rotator(), u.Vector(1, 1, 1)))
    gun.add_socket(s, False)
    smes.rename_socket(gun, s.socket_name, sname)
# 참고(정조준 §21 A): 권총은 왼손 '조준' 손잡이(LH_Aim)만 있어 평소엔 한 손으로 든다. 평소 소켓을 넣어 봤지만
# 평소 자세(총을 옆에 낮게 듦)에서 왼손이 몸을 가로질러 닿지 못해(27cm) 넣지 않는다.
eal.save_loaded_asset(gun, False)
# 1인칭 조준 특성
d = u.load_asset(DEF)
traits = [t for t in d.get_editor_property("traits") if not isinstance(t, u.PDItemFirstPersonAimTrait)]
fp = u.new_object(u.PDItemFirstPersonAimTrait, d)
arms = C["pack"] + "/Animations/Arms/"
fp.set_editor_property("rig_mesh", u.load_asset(C["pack"] + "/Demo/Character/SKM_Mannequin"))
fp.set_editor_property("rig_weapon_socket_name", "weapon_rSocket")
fp.set_editor_property("idle_animation", u.load_asset(arms + "A_Ads_idle_" + C["suffix"]))
fp.set_editor_property("move_animation", u.load_asset(arms + "A_Ads_walk_" + C["suffix"]))
fp.set_editor_property("fire_animation", u.load_asset(arms + "A_Ads_Fire_" + C["suffix"]))
fp.set_editor_property("gun_fire_animation", u.load_asset(C["gun_fire"]))
fp.set_editor_property("first_person_muzzle_flash", u.load_asset("/Game/MuzzleFlash/MuzzleFlash/Niagara/NS_MuzzleFlash2"))
fp.set_editor_property("parts", [])
fp.set_editor_property("sight_socket_name", "Sight")
fp.set_editor_property("sight_distance", line.length() + C["eye"])
fp.set_editor_property("scope_magnification", 0.0)
fp.set_editor_property("first_person_field_of_view_override", C["fov"])
fp.set_editor_property("aim_field_of_view", 0.0)
traits.append(fp)
d.set_editor_property("traits", traits)
pr = d.get_editor_property("presentation"); pr.set_editor_property("skeletal_mesh", gun); d.set_editor_property("presentation", pr)
eal.save_loaded_asset(d, False)
u.log("%s %s done: root %s, sight line %.1f cm (pitch %.2f deg), eye %.1f cm -> sight distance %.1f, fov %.0f" % (
    TAG, NAME, root_name, line.length(), aim.pitch, C["eye"], fp.get_editor_property("sight_distance"), C["fov"]))
