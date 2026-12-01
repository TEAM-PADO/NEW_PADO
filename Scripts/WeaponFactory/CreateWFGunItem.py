# BuildWFGun.py로 구운 WeaponFactory 총의 아이템 정의를 KS1 소총 정의(DA_Item_AssaultRifle)를 복제해 만든다.
# 에디터(PIE 아님) 콘솔: py "C:/Unreal Project/NEW_PADO/Scripts/WeaponFactory/CreateWFGunItem.py"
# - 조립 파일(wf_build, 기본 WFRifle03_Build.json)의 name으로 DA_Item_<name>, ID Item.Id.Weapon.<name>(태그는
#   Config/Tags/WeaponFactoryTags.ini에 있어야 한다), 외형 SKM_<name>.
# - 발사할 때 총 메시에 본체의 발사 클립(Anim_<본체 이름>_shoot)을 재생한다(발사 시작 묶음에 Play Item Mesh Animation).
# - 반동·집탄·탄창은 정의 안 인스턴스라 복제 후 KS1과 따로 조정된다. 이미 있으면 외형·이름·발사 클립만 갱신한다.
import unreal as u, json, sys, importlib
HERE = "C:/Unreal Project/NEW_PADO/Scripts/WeaponFactory"
TAG = "[CreateWFGunItem]"
sys.path.insert(0, HERE)
import wf_build; importlib.reload(wf_build)
B = wf_build.load(globals())   # 총 조립 에셋(wf_asset) 또는 조립 파일(wf_build)
NAME = B["name"]; DISPLAY = B.get("display_name") or "WF-%s 소총" % NAME[-2:]
ICON = "/Game/PADO/UI/Inventory/Texture/ItemIcons/T_Icon_" + NAME
SRC = "/Game/PADO/Item/Definition/DA_Item_AssaultRifle"
DST = "/Game/PADO/Item/Definition/DA_Item_" + NAME
MESH = "/Game/PADO/Item/Mesh/%s/SKM_%s" % (NAME, NAME)
eal = u.EditorAssetLibrary
SOCK = json.load(open(HERE + "/WF_PartSockets.json"))
IS_KS1 = B.get("base_kind") == "KS1"   # KS1 바탕: KS1 정의의 발사 클립·손잡이 소켓을 그대로 쓴다
shoot = None; fp_shoot = None
if IS_KS1:
    # KS1 바탕: KS1 팩 총 동작(노리쇠). 가늠자를 세웠으면 Open, 아니면 Closed 동작(정조준 §12 1-A).
    sight = "Open" if (B.get("ks1") or {}).get("iron_sights") else "Closed"
    shoot = "/Game/KS1_Assault_Rifle/Animations/Gun/IronSight_%s/A_Fire_Auto_IronSight_%s" % (sight, sight)
    fp_shoot = "/Game/KS1_Assault_Rifle/Animations/Gun/IronSight_%s/A_Ads_Fire_Auto_IronSight_%s" % (sight, sight)
    if not eal.does_asset_exist(shoot): shoot = None
    if not eal.does_asset_exist(fp_shoot): fp_shoot = None
else:
    hull = [p for p in SOCK if p.split(".")[-1] == B["parts"]["hull"]][0]
    folder = hull.rsplit("/", 1)[0]
    shoot = folder + "/Anim_%s_shoot" % B["parts"]["hull"][3:]
    if not eal.does_asset_exist(shoot):
        cands = [a for a in eal.list_assets(folder, False) if a.split(".")[0].endswith("_shoot")]
        shoot = cands[0].split(".")[0] if cands else None

tag = u.GameplayTag(); tag.import_text('(TagName="Item.Id.Weapon.%s")' % NAME)
if "Item.Id" not in tag.export_text():   # 등록 안 된 태그는 빈 값이 된다
    raise RuntimeError("%s 태그 Item.Id.Weapon.%s가 없습니다. WeaponFactoryTags.ini에 추가하고 에디터를 다시 여세요" % (TAG, NAME))
d = u.load_asset(DST) if eal.does_asset_exist(DST) else eal.duplicate_asset(SRC, DST)
d.set_editor_property("item_id", tag)
d.set_editor_property("display_name", u.Text(DISPLAY))
if eal.does_asset_exist(ICON): d.set_editor_property("icon", u.load_asset(ICON))   # MakeWFIcon.py로 찍은 아이콘
p = d.get_editor_property("presentation")
p.set_editor_property("skeletal_mesh", u.load_asset(MESH)); p.set_editor_property("static_mesh", None)
if not IS_KS1: p.set_editor_property("grip_socket_name", "Grip")
d.set_editor_property("presentation", p)

ua = d.get_editor_property("use_action")
hooks = ua.get_editor_property("action_hooks")
first = hooks[0]   # 발사 시작 묶음(탄 소모·발사 큐·소음)
frs = [f for f in first.get_editor_property("fragments") if not isinstance(f, u.PDPlayItemMeshAnimationFragment)]
if shoot:
    frag = u.new_object(u.PDPlayItemMeshAnimationFragment, ua); frag.set_editor_property("animation", u.load_asset(shoot)); frs.append(frag)
hooks[0] = u.PDActionHookStruct(hook_tag=first.get_editor_property("hook_tag"), fragments=frs)   # 구조체 필드는 새 구조체로 교체
ua.set_editor_property("action_hooks", hooks)

# 정조준 1인칭(First Person Aim Trait): 조준경이 있어 메시에 Sight 소켓이 있고 켜져 있을 때만. 없으면 Trait을 빼 3인칭 조준.
mesh_asset = u.load_asset(MESH)
traits = [t for t in d.get_editor_property("traits") if not isinstance(t, u.PDItemFirstPersonAimTrait)]
fp_note = "off"
if B.get("first_person_aim", True) and mesh_asset.find_socket("Sight") and mesh_asset.find_socket("SightRear"):
    FP = "/Game/WeaponFactory/FirstPerson"
    folder_mesh = MESH.rsplit("/", 1)[0]
    # 총마다 도트 색·크기를 다르게: 도트 판 복제 + 재질 인스턴스
    mi_path = folder_mesh + "/MI_%s_RedDot" % NAME; quad_path = folder_mesh + "/SM_%s_RedDot" % NAME
    mi = u.load_asset(mi_path) if eal.does_asset_exist(mi_path) else u.AssetToolsHelpers.get_asset_tools().create_asset("MI_%s_RedDot" % NAME, folder_mesh, u.MaterialInstanceConstant, u.MaterialInstanceConstantFactoryNew())
    mel = u.MaterialEditingLibrary
    mel.set_material_instance_parent(mi, u.load_asset("/Game/PADO/Item/Sight/M_PD_RedDot"))
    mel.set_material_instance_scalar_parameter_value(mi, "DotRadius", B.get("dot_radius", 0.12))
    mel.set_material_instance_vector_parameter_value(mi, "DotColor", u.LinearColor(*B.get("dot_color", [1, 0.02, 0.02, 1])))
    mel.update_material_instance(mi); eal.save_loaded_asset(mi, False)
    quad = u.load_asset(quad_path) if eal.does_asset_exist(quad_path) else eal.duplicate_asset("/Game/PADO/Item/Sight/SM_PD_RedDotQuad", quad_path)
    quad.set_material(0, mi); eal.save_loaded_asset(quad, False)
    if B.get("crosshair_reticle"):   # 배율 조준경용 십자 조준선(공용 판·재질 그대로)
        quad = u.load_asset("/Game/PADO/Item/Sight/SM_PD_CrosshairQuad")
    # 배율 → 정조준 화각: 캐릭터 조준 화각(BP_PADOPlayer)을 배율만큼 좁힌다. 1배율이면 0(확대 없음).
    mag = float(B.get("scope_magnification", 1.0) or 1.0)
    base_fov = u.get_default_object(u.load_asset("/Game/PADO/Player/BP_PADOPlayer").generated_class()).get_editor_property("aiming_camera_pose").get_editor_property("field_of_view")
    import math
    aim_fov = math.degrees(2 * math.atan(math.tan(math.radians(base_fov) / 2) / mag)) if mag > 1.001 else 0.0
    sight = mesh_asset.find_socket("Sight").get_editor_property("relative_location")
    rear = mesh_asset.find_socket("SightRear").get_editor_property("relative_location")
    fp = u.new_object(u.PDItemFirstPersonAimTrait, d)
    if IS_KS1:
        # KS1 바탕: KS1 팩의 데모 마네킹·조준 동작(앞손잡이 종류별). WeaponFactory 팔에 기대지 않는다(정조준 §10).
        K1A = "/Game/KS1_Assault_Rifle"
        grip = {"ANGLED": "Angled", "VERTICAL": "Vertical"}.get((B.get("ks1") or {}).get("foregrip", "NONE"), "Handguard")
        rig = u.load_asset(K1A + "/Demo/Character/SKM_Mannequin")
        idle = u.load_asset("%s/Animations/Arms/Grip_%s/A_Ads_idle_KS1_%s" % (K1A, grip, grip))
        move = u.load_asset("%s/Animations/Arms/Grip_%s/A_Ads_walk_KS1_%s" % (K1A, grip, grip))
    else:
        rig = u.load_asset(FP + "/Character/Mesh/SK_Mannequin_Arms")
        idle = u.load_asset(FP + "/Animations/FirstPerson_Idle"); move = u.load_asset(FP + "/Animations/FirstPerson_Run")
    fp.set_editor_property("rig_mesh", rig)
    rig_socks = [str(rig.get_socket_by_index(i).socket_name) for i in range(rig.num_sockets())]
    fp.set_editor_property("rig_weapon_socket_name", next((n for n in ("weapon_rSocket", "weapon_r", "GripPoint") if n in rig_socks), "hand_r"))   # 리그의 총 붙는 소켓(없으면 오른손 뼈)
    fp.set_editor_property("idle_animation", idle)
    fp.set_editor_property("move_animation", move)
    # 리그 사격 동작(FirstPerson_Fire)은 넣지 않는다: 1초 연사에 조준기가 최대 9도 흔들림(빼면 0.9도). 반동은 카메라 반동이 맡는다.
    if fp_shoot or shoot: fp.set_editor_property("gun_fire_animation", u.load_asset(fp_shoot or shoot))
    fp.set_editor_property("first_person_muzzle_flash", u.load_asset("/Game/MuzzleFlash/MuzzleFlash/Niagara/NS_MuzzleFlash2"))   # 1인칭 총구 화염
    fp.set_editor_property("parts", [u.PDFirstPersonAimPart(mesh=quad, socket_name="Reticle")])
    fp.set_editor_property("sight_socket_name", "Sight")
    fp.set_editor_property("sight_distance", (sight - rear).length() + B.get("eye_relief", 6.0))
    # 렌즈 속 확대(PIP): 렌즈 원판이 있으면 화면 전체 확대 대신 렌즈 안만 배율만큼 확대한다.
    lens_path = MESH.rsplit("/", 1)[0] + "/SM_%s_ScopeLens" % NAME
    pip = mag > 1.001 and eal.does_asset_exist(lens_path) and mesh_asset.find_socket("ScopeLens")
    if pip:
        fp.set_editor_property("scope_magnification", mag)
        fp.set_editor_property("scope_lens_mesh", u.load_asset(lens_path))
        fp.set_editor_property("scope_lens_socket_name", "ScopeLens")
        fp.set_editor_property("scope_lens_material", u.load_asset("/Game/PADO/Item/Sight/M_PD_ScopePIP"))
        # 확대 화면 해상도: 렌즈가 1080p 화면 높이의 약 55%(약 580px)로 그려지므로 512면 늘어나 흐리다 → 1024
        fp.set_editor_property("scope_texture_size", int(B.get("scope_texture_size", 1024) or 1024))
        aim_fov = 0.0
    fp.set_editor_property("first_person_field_of_view_override", float(B.get("scope_view_fov", 0.0) or 0.0))
    fp.set_editor_property("aim_field_of_view", aim_fov)
    fp.set_editor_property("aim_view_blend_speed", float(B.get("aim_in_speed", 0.0) or 0.0))   # 정조준 들어가는 속도(0 = 플레이어 값)
    traits.append(fp)
    fp_note = "on rig socket=%s sight distance %.1f cm, x%.1f -> aim fov %.1f (base %.1f), reticle=%s pip=%s fpfov=%s" % (fp.get_editor_property("rig_weapon_socket_name"), fp.get_editor_property("sight_distance"), mag, aim_fov, base_fov, quad.get_name(), bool(pip), fp.get_editor_property("first_person_field_of_view_override"))
# 재장전 탄창 교체: Magazine Visual Trait(손 탄창 메시·탄창 뼈·손 위치) + 탄창 Trait의 재장전 몽타주를 교체 몽타주로
traits = [t for t in traits if not isinstance(t, u.PDItemMagazineVisualTrait)]
SWAP_MON = "/Game/PADO/Item/Animation/AM_WF_Rifle_Reload"; COMMON_MON = "/Game/PADO/Player/Anims/MHC/Weapons/Rifle/MHC_MM_Rifle_Reload_Montage"
hand_mag = MESH.rsplit("/", 1)[0] + "/SM_%s_Mag" % NAME
swap_on = B.get("magazine_swap", True) and eal.does_asset_exist(hand_mag) and eal.does_asset_exist(SWAP_MON)
if swap_on:
    mv = u.new_object(u.PDItemMagazineVisualTrait, d)
    mv.set_editor_property("hand_magazine_mesh", u.load_asset(hand_mag))
    mv.set_editor_property("magazine_bone_name", "Magazine" if IS_KS1 else "SOCKET_MagMnt")
    mv.set_editor_property("hand_socket_name", "hand_l")
    if B.get("hand_magazine_offset") is not None: mv.set_editor_property("hand_offset", B["hand_magazine_offset"])
    traits.append(mv)
for t in traits:
    if t.get_class().get_name() == "PDItemMagazineTrait":
        t.set_editor_property("reload_montage", u.load_asset(SWAP_MON if swap_on else COMMON_MON))
d.set_editor_property("traits", traits)
eal.save_loaded_asset(d, False)
u.log("%s magazine swap %s" % (TAG, "on" if swap_on else "off"))
u.log("%s first person aim %s" % (TAG, fp_note))
u.log("%s %s id=%s mesh=%s shoot=%s" % (TAG, d.get_path_name(), tag.export_text(), MESH.split("/")[-1], shoot))
