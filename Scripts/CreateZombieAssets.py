# 카르카스 좀비 에셋을 기존 AI(원거리 적·빅원)와 같은 위치·구조로 만든다. 외형·애니메이션은 Fab 좀비 팩(Content/Zombie)을 쓴다.
# - BS_Zombie_Locomotion (AI/BluePrints/Animations): 이동 속도(cm/s) 1차원 블렌드스페이스. 대기 0·느린 걷기(배회 속도)·
#   조깅(중간)·달리기(일반 추적 속도)·전력질주(방해 추적 속도) 샘플을 두고, 각 샘플 재생 속도를 이동 속도에 맞춘다.
#   속도가 바뀌는 동안 동작이 섞이고, 입력 보간으로 급하게 바뀌지 않는다.
# - ABP_Zombie (AI/BluePrints/Animations): SKEL_Zombie용. 폰 수평 속도 → BS_Zombie_Locomotion → 몽타주 슬롯 → 최종 포즈.
# - AM_Zombie_Attack·_B·_Slash·_Wide (AI/BluePrints/Animations): 팩 상체 공격 몽타주 복제(원래 속도). 손이 가장 빠른 순간(휘두름)을
#   BP의 AttackAnims(StrikeSeconds)에 넣으면, 좀비가 공격마다 하나를 골라 준비 시간에 맞춰 재생 시작 지점을 옮긴다.
# - ST_Zombie (AI/StateTree): Root의 Zombie Observe Decision + On Delegate 전환, 하위 상태는 Bool Compare 조건 + 태스크.
#   AI 스키마를 얻으려고 ST_BigOne을 복제한 뒤 내용을 모두 바꾼다(원본 수정 없음).
#   바인딩(조건의 Left ← Observe 출력, Root 전환 ← OnDecisionChanged)은 Python에서 만들 수 없어 StateTree 에디터에서 연결한다.
#   이미 있으면 바인딩이 지워지지 않게 그대로 둔다.
# - BP_PDZombieController (AI/BluePrints/Zombie): StateTreeAI에 ST_Zombie 지정
# - DA_ZombieStats_Normal·DA_ZombieStats_Disruptor (AI/BluePrints/Zombie): 종류별 밸런스 수치(승인안 §20). 일반은 코드 기본값,
#   방해는 DISRUPTOR_VALUES. 이미 있으면 기획이 고친 값을 지키도록 그대로 둔다.
# - BP_PDZombie (AI/BluePrints/Zombie): 일반 좀비. SK_Zombie_Type1, ABP_Zombie, 공격 몽타주, AI 컨트롤러, 수치 에셋 지정
# - BP_PDZombie_Disruptor (AI/BluePrints/Zombie): BP_PDZombie 자식. SK_Zombie, 방해 좀비 수치 에셋(행동은 3단계)
# - BP_PDZombie_Thrower·DA_ZombieStats_Thrower·BP_PDZombieProjectile_Rock (AI/BluePrints/Zombie): 투척 좀비(BP_PDZombie 자식)와 던지는 돌.
#   돌 외형·던지기 동작은 임시(엔진 기본 도형·공격 동작)다. 교체는 돌 BP의 Mesh, 좀비 BP의 ThrowAnims.
# 실행: UnrealEditor-Cmd PADO.uproject -run=pythonscript -script=Scripts/CreateZombieAssets.py
# 투척 좀비 에셋만: -script="Scripts/CreateZombieAssets.py thrower"
# 제자리 회전 걸음(ABP_Zombie 이벤트 그래프)만: -script="Scripts/CreateZombieAssets.py turnstep"
import sys
import uuid
import unreal

BLUEPRINT_FOLDER = "/Game/PADO/AI/BluePrints/Zombie"
STATE_TREE_FOLDER = "/Game/PADO/AI/StateTree"
ANIMATION_FOLDER = "/Game/PADO/AI/BluePrints/Animations"
PACK = "/Game/Zombie"
SKELETON = f"{PACK}/Meshes/SKEL_Zombie"
# 11-10 사용자 결정: 회색 = 일반 좀비, 초록색(Type1) = 방해 좀비.
NORMAL_MESH = f"{PACK}/Meshes/SK_Zombie"
DISRUPTOR_MESH = f"{PACK}/Meshes/SK_Zombie_Type1"
ATTACK_ANIM = f"{PACK}/Animations/Anim_Zombie_Attack"
# 같은 공격 동작을 UpperBody 슬롯에 넣은 팩 몽타주. 공격은 상체만 덮고 다리는 이동 동작을 따른다.
PACK_UPPER_ATTACK_MONTAGE = f"{PACK}/Animations/Anim_Zombie_Attack_MontageUpper"
# 13 사용자 결정: 공격할 때마다 무작위로 고르는 동작 A·B·C·D.
# (만들 몽타주, 팩 애니, 팩 상체 몽타주, 휘두름을 찾을 애니 구간(초, None = 전체), 휘두른 뒤 풀 때까지 애니 초(0 = 끝까지))
# 반복 동작(C·D)은 첫 휘두름만 쓰고 다음 팔 들기 전에 푼다.
ATTACK_VARIANTS = (
    ("AM_Zombie_Attack", ATTACK_ANIM, PACK_UPPER_ATTACK_MONTAGE, None, 0.0),
    ("AM_Zombie_Attack_B", f"{PACK}/Animations/Anim_Zombie_Attack_B", f"{PACK}/Animations/Anim_Zombie_Attack_B_MontageUpper",
     None, 0.0),
    ("AM_Zombie_Attack_Slash", f"{PACK}/Animations/Anim_Zombie_Attack_HighSlash_Loop",
     f"{PACK}/Animations/Anim_Zombie_Attack_HighSlashLoop_MontageUpper", (0.5, 1.4), 0.45),
    ("AM_Zombie_Attack_Wide", f"{PACK}/Animations/Anim_Zombie_Attack_WideLoop",
     f"{PACK}/Animations/Anim_Zombie_Attack_WideLoop_MontageUpper", (0.3, 1.0), 0.45),
)
UPPER_BODY_SLOT = "UpperBody"
UPPER_BODY_ROOT_BONE = "spine_01"
# 휘두름 효과음. 11-10 사용자 결정으로 팩 소리 10개 중 1·2번만 쓴다. 감쇠·볼륨은 팩 큐(SC_Whoosh)를 따른다.
ZOMBIE_AUDIO_FOLDER = "/Game/PADO/Audio/Zombie"
PACK_WHOOSH_CUE = f"{PACK}/Sound/Whoosh/SC_Whoosh"
WHOOSH_SOUNDS = (f"{PACK}/Sound/Whoosh/S_Whoosh_1", f"{PACK}/Sound/Whoosh/S_Whoosh_2")
# 11-10 사용자 피드백(소리가 큼): 팩 큐 0.75에서 낮춘다.
WHOOSH_VOLUME = 0.5
# 좀비 목소리. 11-10 사용자 결정: 일반 = 팩 V1, 방해 = 팩 V2. 대기·추적·사망만 쓴다.
NORMAL_VOICES = {"idle_voice": f"{PACK}/Sound/Zombie/SC_Zombie_Ambience",
                 "chase_voice": f"{PACK}/Sound/Zombie/SC_Zombie_Chasing",
                 "death_voice": f"{PACK}/Sound/Zombie/SC_Zombie_Death"}
# 11-10 사용자 결정 변경: 방해 좀비도 V1을 쓴다(V2 사운드는 삭제).
DISRUPTOR_VOICES = dict(NORMAL_VOICES)
# 11-10 사용자 피드백(소리가 큼): 목소리 볼륨 배율 0.5 → 0.35.
VOICE_VOLUME = 0.35
# 감쇠가 없는 팩 목소리 큐(V2 사망)는 맵 어디서나 같은 크기로 들려서, 대기 소리와 같은 감쇠를 넣는다.
VOICE_ATTENUATION = f"{PACK}/Sound/SA_Zombie_NaturalSound"
# 좀비 목소리 동시 재생 제한(11-10 성능 승인): 동시에 6개까지, 넘치면 가장 먼 것부터 끈다.
VOICE_CONCURRENCY_NAME = "SCON_Zombie_Voice"
VOICE_CONCURRENCY_MAX = 6
# 발소리(11-10 사용자 요청, 기획 "울음·발소리로 접근 방향을 알린다"). 팩 발소리 알림 BP는 팩 좀비 BP에 묶여 있어
# 엔진 기본 사운드 알림을 이동 애니메이션의 발이 닿는 순간에 넣는다.
FOOTSTEP_CUE = f"{PACK}/Sound/Footsteps/SC_Zombie_Footstep"
# 다리에 쓰는 이동 애니메이션만 발소리를 낸다. Walk_Slow는 상체 전용이라 발소리를 지운다(상체에서 울리면 다리와 박자가 어긋난 발소리가 겹친다).
FOOTSTEP_ANIMS = tuple(f"{PACK}/Animations/Anim_Zombie_{name}" for name in ("Walk", "Jog", "Run", "Run_B"))
UPPER_ONLY_ANIMS = (f"{PACK}/Animations/Anim_Zombie_Walk_Slow",)
FOOTSTEP_TRACK = "Footsteps"
FOOTSTEP_BONES = ("foot_l", "foot_r")
FOOTSTEP_CONCURRENCY_NAME = "SCON_Zombie_Footstep"
FOOTSTEP_CONCURRENCY_MAX = 8
# 제자리 이동 애니메이션과 원래 이동 속도(cm/s). 디딤 구간마다 (디딘 발이 뒤로 밀린 거리 / 디딘 시간)으로 잰 값(11-11 재측정).
# 예전 값(263·437·513)은 작게 잡혀 다리가 실제 이동보다 7~18% 빨라 미끄러졌다.
IDLE_ANIM = f"{PACK}/Animations/Anim_Zombie_Idle"
SLOW_WALK = (f"{PACK}/Animations/Anim_Zombie_Walk_Slow", 48.0)  # 발을 끄는 걸음 — 이제 상체 전용
WALK = (f"{PACK}/Animations/Anim_Zombie_Walk", 70.0)  # 배회 다리(제대로 딛는 걸음)
JOG = (f"{PACK}/Animations/Anim_Zombie_Jog", 281.0)
CHASE_RUN = (f"{PACK}/Animations/Anim_Zombie_Run", 504.0)
SPRINT = (f"{PACK}/Animations/Anim_Zombie_Run_B", 601.0)
# 11-18 사용자 「일반 좀비 다리 움직임이 너무 빨라졌다」: 조깅·달리기·전력질주 샘플의 동작 박자 배율(위치는 원속도 그대로).
# 1.0이면 디딘 발이 땅과 맞고, 낮출수록 다리가 느려지는 만큼 발이 앞으로 미끄러진다. 블렌드스페이스 에디터의 샘플 Rate Scale로도 바꾼다.
RUN_CADENCE_SCALE = 0.85
# 승인안 §27 A: 걸음 사이 속도(수색 150, 투척 좀비 350)에서 성격이 다른 두 동작을 섞지 않도록 같은 동작을 한 번 더 둔다.
# 150 = 빠른 걷기 하나, 281~420 = 조깅 하나(배속만 달라짐). 배속 = 놓인 속도 / 원래 속도(걷기 속도 넘으면 × RUN_CADENCE_SCALE).
LOCOMOTION_LAYOUT = ((WALK, 70.0), (WALK, 150.0), (JOG, 281.0), (JOG, 420.0), (CHASE_RUN, 504.0), (SPRINT, 601.0))
# 다리 IK가 따라가는 ik_foot 트랙이 한자리에 멈춰 있던 동작(다른 이동 동작은 발을 따라간다). ik_foot = foot로 다시 굽는다.
IK_FOOT_BAKE_ANIMS = (JOG[0],)
# 블렌드스페이스 입력이 목표값을 따라가는 시간. 너무 길면 실제 걸음보다 동작이 늦게 바뀐다.
LOCOMOTION_SMOOTHING_SECONDS = 0.25
SCHEMA_SOURCE = "/Game/PADO/AI/StateTree/ST_BigOne"
# 승인안 §6 방해 좀비 시험값(추적은 11-09 사용자 결정 475, 체력은 11-16 사용자 결정으로 80). 배회 속도는 일반 좀비와 같다. DA_ZombieStats_Disruptor에 넣는다.
DISRUPTOR_VALUES = {"max_health": 80.0, "chase_speed": 475.0, "windup_seconds": 0.6, "attack_damage": 10.0}
# 승인안 §23 투척 좀비 시험값. 일반보다 무르고 느리며 멀리 본다(던지려면 보여야 함). 투척 거리·피해 등은 코드 기본값. DA_ZombieStats_Thrower에 넣는다.
THROWER_VALUES = {"max_health": 150.0, "chase_speed": 350.0, "sight_radius": 2000.0, "lose_sight_radius": 2300.0, "can_throw": True}

asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
ALWAYS_NOTIFY = unreal.PropertyAccessChangeNotifyMode.ALWAYS
assets = unreal.EditorAssetLibrary


def new_guid():
    return uuid.uuid4().hex.upper()


def guid_text(guid):
    return unreal.GuidLibrary.conv_guid_to_string(guid)


def recreate(folder, name, asset_class, factory):
    """이미 있으면 그 에셋을 다시 채운다. 다시 실행해도 참조가 끊기지 않는다."""
    path = f"{folder}/{name}"
    if assets.does_asset_exist(path):
        return assets.load_asset(path)
    asset = asset_tools.create_asset(name, folder, asset_class, factory)
    if asset is None:
        raise RuntimeError(f"Failed to create {path}")
    return asset


def make_struct(struct_class, text):
    value = struct_class()
    if not value.import_text(text):
        raise RuntimeError(f"import_text failed: {text}")
    return value


def task(struct_name, instance_name):
    return make_struct(unreal.StateTreeEditorNode,
        f"(Node=/Script/PADO.{struct_name}(bTaskEnabled=True,bConsideredForCompletion=True,bCanEditConsideredForCompletion=True),"
        f"Instance=/Script/PADO.{instance_name}(Controller=None),InstanceObject=None,ID={new_guid()})")


def bool_condition():
    # Left는 에디터에서 Observe 출력에 바인딩한다. Right=True라서 출력이 참일 때 진입한다.
    return make_struct(unreal.StateTreeEditorNode,
        "(Node=/Script/StateTreeModule.StateTreeCompareBoolCondition(bInvert=False),"
        f"Instance=/Script/StateTreeModule.StateTreeCompareBoolConditionInstanceData(bLeft=False,bRight=True),"
        f"InstanceObject=None,ID={new_guid()})")


def transition(trigger, root_id):
    return make_struct(unreal.StateTreeTransition,
        f"(Trigger={trigger},State=(Name=\"Root\",ID={root_id},LinkType=GotoState),ID={new_guid()},"
        "Priority=Normal,bTransitionEnabled=True)")


def find_strike_time(animation, window=None):
    """양손 중 더 빠르게 움직이는 손의 속도가 가장 큰 시각(애니 시간). 휘두르는 순간으로 본다. window = (시작, 끝)이면 그 안에서만."""
    options = unreal.AnimPoseEvaluationOptions()
    step = 1.0 / 30.0
    length = animation.get_play_length()
    previous = None
    best_time, best_speed = 0.0, -1.0
    time = window[0] if window else 0.0
    end = min(window[1], length) if window else length
    while time <= end:
        pose = unreal.AnimPoseExtensions.get_anim_pose_at_time(animation, time, options)
        hands = [unreal.AnimPoseExtensions.get_bone_pose(pose, bone, unreal.AnimPoseSpaces.WORLD).translation
                 for bone in ("hand_l", "hand_r")]
        if previous:
            speed = max((hands[i] - previous[i]).length() / step for i in range(2))
            if speed > best_speed:
                best_time, best_speed = time - step * 0.5, speed
        previous = hands
        time += step
    return best_time


def montage_slot(montage):
    return str(montage.get_editor_property("slot_anim_tracks")[0].get_editor_property("slot_name"))


def montage_time(montage, animation, anim_time):
    """애니 시간 → 몽타주 시간. 팩 몽타주는 구간 재생 배율(Attack_B 1.5)과 애니 자체 배율(반복 동작 2.0)이 있다."""
    segment = montage.get_editor_property("slot_anim_tracks")[0].get_editor_property("anim_track").get_editor_property("anim_segments")[0]
    rate = segment.get_editor_property("anim_play_rate") * animation.get_editor_property("rate_scale")
    return segment.get_editor_property("start_pos") + (anim_time - segment.get_editor_property("anim_start_time")) / rate


def create_attack_anims(cue):
    """ATTACK_VARIANTS마다 상체 몽타주를 만들고 휘두름·풀기 시각(몽타주 시간)을 재서 BP AttackAnims 항목으로 돌려준다."""
    entries = []
    for name, anim_path, pack_montage, window, after in ATTACK_VARIANTS:
        montage = create_montage(name, pack_montage)
        animation = unreal.load_asset(anim_path)
        strike_anim = find_strike_time(animation, window)
        entry = unreal.PDZombieAttackAnim()
        entry.set_editor_property("montage", montage)
        entry.set_editor_property("strike_seconds", montage_time(montage, animation, strike_anim))
        entry.set_editor_property("end_seconds", montage_time(montage, animation, strike_anim + after) if after > 0.0 else 0.0)
        use_whoosh_cue(cue, anim_path)
        unreal.log(f"[CreateZombieAssets] {name}: strike anim {strike_anim:.2f}s -> montage "
                   f"{entry.get_editor_property('strike_seconds'):.2f}s, end {entry.get_editor_property('end_seconds'):.2f}s")
        entries.append(entry)
    return entries


def create_montage(name="AM_Zombie_Attack", pack_montage=PACK_UPPER_ATTACK_MONTAGE):
    """원래 속도의 상체 공격 몽타주.

    몽타주 슬롯은 Python에서 바꿀 수 없어(SlotAnimTracks 읽기 전용) UpperBody 슬롯인 팩 몽타주를 복제한다.
    """
    path = f"{ANIMATION_FOLDER}/{name}"
    if assets.does_asset_exist(path):
        montage = assets.load_asset(path)
        if montage_slot(montage) != UPPER_BODY_SLOT:
            raise RuntimeError(f"{path} is not on slot {UPPER_BODY_SLOT}: delete it with the editor closed and run again")
    else:
        montage = assets.duplicate_asset(pack_montage, path)
        if montage is None or montage_slot(montage) != UPPER_BODY_SLOT:
            raise RuntimeError(f"Failed to create {path} from {pack_montage}")
    # 팩 몽타주에 딸려 온 소리 알림만 지운다. 공격 애니메이션에도 같은 알림이 있어, 몽타주는 둘 다 울려 한 번에 두 번 난다.
    # 팩 AI용 이름 알림(Hit·HitEnd)은 우리 코드가 쓰지 않지만 해가 없어 둔다.
    sound_events = [e for e in unreal.AnimationLibrary.get_animation_notify_events(montage)
                    if isinstance(e.get_editor_property("notify"), unreal.AnimNotify_PlaySound)]
    if sound_events:
        names = {str(e.get_editor_property("notify_name")) for e in sound_events}
        montage.modify()
        for name in names:
            unreal.AnimationLibrary.remove_animation_notify_events_by_name(montage, name)
        left = [e for e in unreal.AnimationLibrary.get_animation_notify_events(montage)
                if isinstance(e.get_editor_property("notify"), unreal.AnimNotify_PlaySound)]
        if left:
            raise RuntimeError(f"Failed to remove sound notifies from {path}")
        unreal.log(f"[CreateZombieAssets] removed {len(sound_events)} sound notify(s) from {path}")
    montage.set_editor_property("rate_scale", 1.0)
    # 알림 삭제는 변경 표시가 남지 않아 항상 저장한다.
    assets.save_loaded_asset(montage, False)
    return montage


def create_whoosh_cue():
    """휘두름 효과음 큐. 팩 큐를 복제해 구조(음높이·볼륨 ±5% Modulator → 무작위·직전 반복 없음 → 소리 칸)와
    감쇠·볼륨을 그대로 쓰고, 소리 칸만 고른 소리로 번갈아 채운다.

    사운드 큐 노드는 Python으로 추가·삭제할 수 없어 칸 수는 팩과 같다(10칸이면 1번 5칸·2번 5칸).
    이미 있으면 에디터에서 다듬은 값을 지키기 위해 그대로 쓴다. 고르는 소리를 바꾸려면 지우고 다시 만든다.
    """
    path = f"{ZOMBIE_AUDIO_FOLDER}/SC_Zombie_Whoosh"
    if assets.does_asset_exist(path):
        return assets.load_asset(path)
    if not assets.does_directory_exist(ZOMBIE_AUDIO_FOLDER):
        assets.make_directory(ZOMBIE_AUDIO_FOLDER)
    cue = assets.duplicate_asset(PACK_WHOOSH_CUE, path)
    if cue is None:
        raise RuntimeError(f"Failed to create {path} from {PACK_WHOOSH_CUE}")
    sounds = [unreal.load_asset(p) for p in WHOOSH_SOUNDS]
    slot = 0
    while True:
        player = unreal.find_object(None, f"{cue.get_path_name()}:SoundNodeWavePlayer_{slot}")
        if player is None:
            break
        player.set_editor_property("sound_wave_asset_ptr", sounds[slot % len(sounds)], ALWAYS_NOTIFY)
        slot += 1
    if slot < len(sounds):
        raise RuntimeError(f"{path} has only {slot} sound slot(s)")
    cue.set_editor_property("volume_multiplier", WHOOSH_VOLUME)
    cue.modify()
    assets.save_loaded_asset(cue, False)
    unreal.log(f"[CreateZombieAssets] {path}: {slot} slots filled with {[s.get_name() for s in sounds]}")
    return cue


def use_whoosh_cue(cue, anim_path=ATTACK_ANIM):
    """공격 애니메이션의 소리 알림이 휘두름 큐를 쓰게 한다. 소리 알림은 애니메이션에만 둔다."""
    animation = unreal.load_asset(anim_path)
    sound_notifies = [e.get_editor_property("notify") for e in unreal.AnimationLibrary.get_animation_notify_events(animation)
                      if isinstance(e.get_editor_property("notify"), unreal.AnimNotify_PlaySound)]
    if not sound_notifies:
        raise RuntimeError(f"{anim_path} has no PlaySound notify")
    changed = [n for n in sound_notifies if n.get_editor_property("sound") != cue]
    for notify in changed:
        notify.modify()
        notify.set_editor_property("sound", cue)
    if changed:
        animation.modify()
        assets.save_loaded_asset(animation, False)
    unreal.log(f"[CreateZombieAssets] {animation.get_name()} sound notifies -> {cue.get_name()} ({len(changed)} changed)")


def create_voice_concurrency(name=VOICE_CONCURRENCY_NAME, max_count=VOICE_CONCURRENCY_MAX):
    """동시 재생 제한 에셋(넘치면 먼 것부터 끈다). 이미 있으면 에디터에서 다듬은 값을 지키기 위해 그대로 쓴다."""
    path = f"{ZOMBIE_AUDIO_FOLDER}/{name}"
    if assets.does_asset_exist(path):
        return assets.load_asset(path)
    asset = asset_tools.create_asset(name, ZOMBIE_AUDIO_FOLDER, unreal.SoundConcurrency,
                                     unreal.SoundConcurrencyFactory())
    if asset is None:
        raise RuntimeError(f"Failed to create {path}")
    settings = asset.get_editor_property("concurrency")
    settings.set_editor_property("max_count", max_count)
    settings.set_editor_property("resolution_rule", unreal.MaxConcurrentResolutionRule.STOP_FARTHEST_THEN_OLDEST)
    asset.set_editor_property("concurrency", settings)
    assets.save_loaded_asset(asset, False)
    return asset


def find_foot_contacts(animation, bone):
    """발 뼈가 가장 낮은 구간(디딤)에 들어서는 순간들. 제자리 반복 애니메이션이라 첫 샘플은 마지막 샘플과 이어 본다."""
    options = unreal.AnimPoseEvaluationOptions()
    step = 1.0 / 60.0
    length = animation.get_play_length()
    samples = []
    time = 0.0
    while time < length:
        pose = unreal.AnimPoseExtensions.get_anim_pose_at_time(animation, time, options)
        samples.append((time, unreal.AnimPoseExtensions.get_bone_pose(pose, bone, unreal.AnimPoseSpaces.WORLD).translation.z))
        time += step
    heights = [height for _, height in samples]
    threshold = min(heights) + (max(heights) - min(heights)) * 0.15
    return [samples[i][0] for i in range(len(samples)) if samples[i - 1][1] > threshold >= samples[i][1]]


def add_footstep_notifies():
    """이동 애니메이션의 발이 닿는 순간마다 발소리 알림을 넣는다. 다시 실행하면 발소리 트랙을 지우고 새로 만든다."""
    cue = unreal.load_asset(FOOTSTEP_CUE)
    if cue is None:
        raise RuntimeError(f"missing {FOOTSTEP_CUE}")
    if cue.get_editor_property("attenuation_settings") is None and not cue.get_editor_property("override_attenuation"):
        cue.set_editor_property("attenuation_settings", unreal.load_asset(VOICE_ATTENUATION))
    cue.set_editor_property("concurrency_set", [create_voice_concurrency(FOOTSTEP_CONCURRENCY_NAME, FOOTSTEP_CONCURRENCY_MAX)])
    assets.save_loaded_asset(cue, False)
    library = unreal.AnimationLibrary
    for path in FOOTSTEP_ANIMS:
        animation = unreal.load_asset(path)
        animation.modify()
        if library.is_valid_anim_notify_track_name(animation, FOOTSTEP_TRACK):
            library.remove_animation_notify_track(animation, FOOTSTEP_TRACK)
        library.add_animation_notify_track(animation, FOOTSTEP_TRACK)
        # 발을 끄는 걸음은 두 발이 거의 동시에 닿아 소리가 겹친다. 0.2초 안에 붙은 걸음은 하나로 친다.
        times = []
        for time in sorted(t for bone in FOOTSTEP_BONES for t in find_foot_contacts(animation, bone)):
            if not times or time - times[-1] >= 0.2:
                times.append(time)
        for time in times:
            notify = library.add_animation_notify_event(animation, FOOTSTEP_TRACK, time, unreal.AnimNotify_PlaySound)
            notify.set_editor_property("sound", cue)
        assets.save_loaded_asset(animation, False)
        unreal.log(f"[CreateZombieAssets] {animation.get_name()}: {len(times)} footsteps at {[round(t, 2) for t in times]}")
    for path in UPPER_ONLY_ANIMS:
        animation = unreal.load_asset(path)
        if library.is_valid_anim_notify_track_name(animation, FOOTSTEP_TRACK):
            animation.modify()
            library.remove_animation_notify_track(animation, FOOTSTEP_TRACK)
            assets.save_loaded_asset(animation, False)
            unreal.log(f"[CreateZombieAssets] {animation.get_name()}: footsteps removed (upper body only)")


def set_voices(default_object, voices):
    """좀비 BP에 목소리 큐와 동시 재생 제한을 넣는다. 감쇠가 없는 큐에는 팩 자연 감쇠를 넣는다."""
    default_object.set_editor_property("voice_concurrency", create_voice_concurrency())
    default_object.set_editor_property("voice_volume", VOICE_VOLUME)
    attenuation = unreal.load_asset(VOICE_ATTENUATION)
    for name, path in voices.items():
        cue = unreal.load_asset(path)
        if cue is None:
            raise RuntimeError(f"missing voice {path}")
        if cue.get_editor_property("attenuation_settings") is None and not cue.get_editor_property("override_attenuation"):
            cue.set_editor_property("attenuation_settings", attenuation)
            assets.save_loaded_asset(cue, False)
            unreal.log(f"[CreateZombieAssets] {cue.get_name()}: attenuation -> {attenuation.get_name()}")
        default_object.set_editor_property(name, cue)


def pin(node, name):
    for candidate in node.list_all_pins():
        if str(candidate.get_pin_name()) == name:
            return candidate
    raise RuntimeError(f"{node.get_name()} has no pin {name}: {[str(p.get_pin_name()) for p in node.list_all_pins()]}")


def connect(source, source_pin, target, target_pin):
    if not pin(source, source_pin).try_create_connection(pin(target, target_pin)):
        raise RuntimeError(f"connect failed: {source.get_name()}.{source_pin} -> {target.get_name()}.{target_pin}")


def node_type(editor, *needles):
    """그래프에서 만들 수 있는 노드 이름 중 모든 단어를 포함하는 첫 항목."""
    for type_id in editor.list_available_nodes([]):
        if all(needle.lower() in type_id.lower() for needle in needles):
            return type_id
    raise RuntimeError(f"node type not found: {needles}")


def create_blend_space(walk_speed, chase_speed, sprint_speed):
    """이동 속도(cm/s) 축 블렌드스페이스. 실제 이동 속도에 샘플을 두고 각 샘플 재생 속도를 그 속도에 맞춘다.

    실행용 보간 데이터(UBlendSpace::ResampleData)는 블렌드스페이스 에디터에서만 다시 만들어진다.
    스크립트로 새로 만들면 이동 중에도 대기 자세만 나오므로, 생성 후 에디터에서 한 번 열고 저장해야 한다.
    이미 있으면 에디터에서 만든 데이터를 지키기 위해 건드리지 않는다(값을 바꾸려면 지우고 다시 만든 뒤 열고 저장).
    """
    path = f"{ANIMATION_FOLDER}/BS_Zombie_Locomotion"
    if assets.does_asset_exist(path):
        unreal.log(f"[CreateZombieAssets] keep existing {path}")
        return assets.load_asset(path)
    factory = unreal.BlendSpaceFactory1D()
    factory.set_editor_property("target_skeleton", unreal.load_asset(SKELETON))
    blend_space = recreate(ANIMATION_FOLDER, "BS_Zombie_Locomotion", unreal.BlendSpace1D, factory)
    params = blend_space.get_editor_property("blend_parameters")
    axis = params[0]
    axis.set_editor_property("display_name", "Speed")
    axis.set_editor_property("min", 0.0)
    axis.set_editor_property("max", sprint_speed)
    params[0] = axis
    blend_space.set_editor_property("blend_parameters", params, ALWAYS_NOTIFY)
    interpolation = blend_space.get_editor_property("interpolation_param")
    first = interpolation[0]
    first.set_editor_property("interpolation_time", LOCOMOTION_SMOOTHING_SECONDS)
    interpolation[0] = first
    blend_space.set_editor_property("interpolation_param", interpolation, ALWAYS_NOTIFY)
    samples = set_locomotion_samples(blend_space, walk_speed, chase_speed, sprint_speed)
    assets.save_loaded_asset(blend_space)
    unreal.log_warning(f"[CreateZombieAssets] {path} created: open it once in the editor and save to build runtime data")
    return blend_space


def locomotion_layout(walk_speed, chase_speed, sprint_speed):
    """대기 | 걷기(배회) | 조깅(수색 등 중간) | 달리기(일반 추적) | 전력질주(방해 추적). 재생 속도 = 놓인 속도 / 원래 속도."""
    jog_speed = (walk_speed + chase_speed) * 0.5
    return ((IDLE_ANIM, 0.0, 1.0), (WALK[0], walk_speed, walk_speed / WALK[1]),
            (JOG[0], jog_speed, jog_speed / JOG[1]),
            (CHASE_RUN[0], chase_speed, chase_speed / CHASE_RUN[1]), (SPRINT[0], sprint_speed, sprint_speed / SPRINT[1]))


def set_locomotion_samples(blend_space, walk_speed, chase_speed, sprint_speed):
    samples = []
    for anim_path, speed, rate in locomotion_layout(walk_speed, chase_speed, sprint_speed):
        sample = unreal.BlendSample()
        sample.set_editor_property("animation", unreal.load_asset(anim_path))
        sample.set_editor_property("sample_value", unreal.Vector(speed, 0.0, 0.0))
        sample.set_editor_property("rate_scale", rate)
        samples.append(sample)
        unreal.log(f"[CreateZombieAssets] locomotion {anim_path.split('/')[-1]} @ {speed:.0f} cm/s x{rate:.2f}")
    blend_space.set_editor_property("sample_data", samples, ALWAYS_NOTIFY)
    # 두 동작이 섞일 때 발소리가 겹쳐 나지 않게 비중이 가장 큰 동작의 알림만 울린다.
    blend_space.set_editor_property("notify_trigger_mode", unreal.NotifyTriggerMode.HIGHEST_WEIGHTED_ANIMATION)
    return samples


def update_locomotion_blend_space():
    """기존 블렌드스페이스의 샘플만 바꾼다. 실행 데이터는 블렌드스페이스 에디터를 열어야 다시 만들어지므로 에디터(GUI)에서 실행한다."""
    blend_space = assets.load_asset(f"{ANIMATION_FOLDER}/BS_Zombie_Locomotion")
    normal = unreal.get_default_object(unreal.PDZombieStatsData)
    blend_space.modify()
    set_locomotion_samples(blend_space, normal.get_editor_property("walk_speed"), normal.get_editor_property("chase_speed"),
                           DISRUPTOR_VALUES["chase_speed"])
    editors = unreal.get_editor_subsystem(unreal.AssetEditorSubsystem)
    editors.open_editor_for_assets([blend_space])  # 열 때 실행용 보간 데이터(ResampleData)를 다시 만든다
    assets.save_loaded_asset(blend_space, False)
    editors.close_all_editors_for_asset(blend_space)
    return blend_space


def create_anim_blueprint(blend_space):
    path = f"{ANIMATION_FOLDER}/ABP_Zombie"
    if assets.does_asset_exist(path):
        abp = assets.load_asset(path)
        return unreal.BlueprintEditorLibrary.generated_class(abp)
    factory = unreal.AnimBlueprintFactory()
    factory.set_editor_property("target_skeleton", unreal.load_asset(SKELETON))
    factory.set_editor_property("parent_class", unreal.AnimInstance)
    abp = asset_tools.create_asset("ABP_Zombie", ANIMATION_FOLDER, unreal.AnimBlueprint, factory)
    if abp is None:
        raise RuntimeError(f"Failed to create {path}")

    # 이벤트 그래프: 매 프레임 폰의 수평 속도(cm/s)를 Speed에 넣는다. 폰이 없으면(미리보기) 건너뛴다.
    events = unreal.BlueprintGraphEditor.get_graph_editor_by_name(abp, "EventGraph")
    if not events.add_member_variable("Speed", unreal.BlueprintEditorLibrary.get_basic_type_by_name("real"), "0.0"):
        raise RuntimeError("add Speed variable failed")
    unreal.BlueprintEditorLibrary.compile_blueprint(abp)
    update = events.find_event_node("BlueprintUpdateAnimation") or \
        events.create_node_from_name(node_type(events, "AddEvent|", "BlueprintUpdateAnimation"), unreal.Vector2D(0, 0), [])
    owner = events.add_call_function_node("/Script/Engine.AnimInstance:TryGetPawnOwner")
    valid = events.add_call_function_node("/Script/Engine.KismetSystemLibrary:IsValid")
    branch = events.add_branch_node()
    velocity = events.add_call_function_node("/Script/Engine.Actor:GetVelocity")
    length = events.add_call_function_node("/Script/Engine.KismetMathLibrary:VSizeXY")
    set_speed = events.add_set_member_variable_node("Speed")
    for node, x, y in ((owner, 250, 150), (valid, 500, 150), (branch, 700, 0), (velocity, 500, 300),
                       (length, 750, 300), (set_speed, 1000, 0)):
        node.set_node_pos(unreal.IntPoint(x, y))
    connect(update, "then", branch, "execute")
    connect(owner, "ReturnValue", valid, "Object")
    connect(valid, "ReturnValue", branch, "Condition")
    connect(owner, "ReturnValue", velocity, "self")
    connect(velocity, "ReturnValue", length, "A")
    connect(length, "ReturnValue", set_speed, "Speed")
    connect(branch, "then", set_speed, "execute")

    # 애님 그래프: 하체는 이동 블렌드스페이스 그대로 두고, spine_01부터 위는 UpperBody 슬롯(공격 몽타주)으로 덮는다.
    # 달리다 멈추며 휘두를 때 다리는 감속하는 이동 동작을 따른다. 끝의 DefaultSlot은 나중의 전신 몽타주(피격·사망)용이다.
    # 포즈 출력은 한 곳에만 이을 수 있어 같은 입력의 블렌드스페이스를 두 번 쓴다(하체 기준, 상체 슬롯 원본). 입력·시간이 같아 결과도 같다.
    anim = unreal.BlueprintGraphEditor.get_graph_editor_by_name(abp, "AnimGraph")
    root = next(n for n in anim.list_all_nodes() if "Root" in n.get_class().get_name())
    speed = anim.add_get_member_variable_node("Speed")
    speed.set_node_pos(unreal.IntPoint(-1250, 150))
    locomotion_type = node_type(anim, "BlendspacePlayer'", blend_space.get_name() + "'")
    lower = anim.create_node_from_name(locomotion_type, unreal.Vector2D(-1000, 0), [])
    upper_source = anim.create_node_from_name(locomotion_type, unreal.Vector2D(-1000, 300), [])
    connect(speed, "Speed", lower, "X")
    connect(speed, "Speed", upper_source, "X")

    slot_type = node_type(anim, "Slot'DefaultSlot'")
    upper_slot = anim.create_node_from_name(slot_type, unreal.Vector2D(-700, 300), [])
    slot_settings = upper_slot.get_editor_property("node")
    slot_settings.set_editor_property("slot_name", UPPER_BODY_SLOT)
    upper_slot.set_editor_property("node", slot_settings)
    connect(upper_source, "Pose", upper_slot, "Source")

    layered = anim.create_node_from_name(node_type(anim, "Layeredblendperbone"), unreal.Vector2D(-400, 0), [])
    branch = unreal.BranchFilter()
    branch.set_editor_property("bone_name", UPPER_BODY_ROOT_BONE)
    branch.set_editor_property("blend_depth", 0)
    layer = unreal.InputBlendPose()
    layer.set_editor_property("branch_filters", [branch])
    blend_settings = layered.get_editor_property("node")
    blend_settings.set_editor_property("layer_setup", [layer])
    # 상체가 골반 기울기를 따라가게 로컬 기준으로 섞는다. 메시 기준이면 달리기의 앞으로 기운 골반 위에 상체만 꼿꼿이 서서
    # 엉덩이가 뒤로 빠져 보였다(11-11 사용자 피드백).
    blend_settings.set_editor_property("mesh_space_rotation_blend", UPPER_MESH_SPACE_ROTATION)
    layered.set_editor_property("node", blend_settings)
    connect(lower, "Pose", layered, "BasePose")
    connect(upper_slot, "Pose", layered, "BlendPoses_0")

    full_body_slot = anim.create_node_from_name(slot_type, unreal.Vector2D(-150, 0), [])
    connect(layered, "Pose", full_body_slot, "Source")
    connect(full_body_slot, "Pose", root, "Result")
    unreal.BlueprintEditorLibrary.compile_blueprint(abp)
    problems = [n.get_name() for graph in (events, anim) for n in graph.list_nodes_with_errors()]
    if problems:
        raise RuntimeError(f"ABP_Zombie compile errors: {problems}")
    assets.save_loaded_asset(abp)
    # 컴파일 때 슬롯 노드가 스켈레톤에 UpperBody 슬롯을 등록한다. 새로 등록됐으면 저장한다.
    assets.save_loaded_asset(unreal.load_asset(SKELETON), True)
    return unreal.BlueprintEditorLibrary.generated_class(abp)


def create_state_tree():
    # StateTreeFactory의 스키마 클래스는 Python에서 지정할 수 없다. 같은 AI 스키마를 쓰는 기존 StateTree를 복제한 뒤
    # 스키마 클래스·상태·노드를 모두 새로 채운다. 원본은 읽기만 한다.
    # 이미 있으면 에디터에서 연결한 바인딩이 지워지지 않게 그대로 쓴다.
    path = f"{STATE_TREE_FOLDER}/ST_Zombie"
    if assets.does_asset_exist(path):
        return assets.load_asset(path)
    state_tree = assets.duplicate_asset(SCHEMA_SOURCE, path)
    if state_tree is None:
        raise RuntimeError(f"Failed to create {path}")
    editor_data = unreal.StateTreeEditorData.get_editor_data(state_tree)
    # 하위 상태의 진입 조건이 최초 선택 때도 판단 데이터를 읽을 수 있게 한다.
    editor_data.set_editor_property("global_tasks", [task("PDZombieObserveTask", "PDZombieObserveData")])
    editor_data.set_editor_property("evaluators", [])
    schema = editor_data.get_editor_property("schema")
    schema.set_editor_property("ai_controller_class", unreal.PDZombieController.static_class())
    schema.set_editor_property("context_actor_class", unreal.PDZombie.static_class())

    sub_trees = list(editor_data.get_editor_property("sub_trees"))[:1]
    root = sub_trees[0]
    root.set_editor_property("name", "Root")
    root.set_editor_property("tasks", [])
    root.set_editor_property("enter_conditions", [])
    root_id = guid_text(root.get_editor_property("id"))
    # 판단 정보가 바뀌면(Observe의 OnDecisionChanged) Root부터 다시 고른다.
    root.set_editor_property("transitions", [transition("OnDelegate", root_id)])

    # 순서가 우선순위다. 조건 바인딩 대상: 공격 bCanAttack, 추적 bTargetVisible, 조사 bHasNoise, 수색 bHasLastSeen, 복귀 bShouldReturnHome.
    layout = [
        ("Attack", True, "PDZombieAttackTask", "PDZombieControllerData"),
        ("Chase", True, "PDZombieChaseTask", "PDZombieMoveData"),
        ("Investigate", True, "PDZombieInvestigateTask", "PDZombieInvestigateData"),
        ("Search", True, "PDZombieSearchTask", "PDZombieSearchData"),
        ("Return", True, "PDZombieReturnTask", "PDZombieMoveData"),
        ("Idle", False, "PDZombieIdleTask", "PDZombieIdleData"),
    ]
    children = []
    for name, has_condition, task_name, instance_name in layout:
        state = unreal.new_object(unreal.StateTreeState, outer=root)
        state.set_editor_property("name", name)
        state.set_editor_property("tasks", [task(task_name, instance_name)])
        # Idle은 조건 없이 마지막에 둬 다른 상태를 고르지 못했을 때의 대기 상태로 쓴다.
        state.set_editor_property("enter_conditions", [bool_condition()] if has_condition else [])
        state.set_editor_property("transitions", [transition("OnStateCompleted", root_id)])
        children.append(state)
    root.set_editor_property("children", children)
    editor_data.set_editor_property("sub_trees", sub_trees)
    state_tree.modify()
    assets.save_loaded_asset(state_tree)
    return state_tree


def create_blueprint(name, parent_class):
    factory = unreal.BlueprintFactory()
    factory.set_editor_property("parent_class", parent_class)
    blueprint = recreate(BLUEPRINT_FOLDER, name, unreal.Blueprint, factory)
    unreal.BlueprintEditorLibrary.compile_blueprint(blueprint)
    generated = unreal.BlueprintEditorLibrary.generated_class(blueprint)
    return blueprint, generated, unreal.get_default_object(generated)


def save_blueprint(blueprint):
    blueprint.modify()
    assets.save_loaded_asset(blueprint)


def create_controller(state_tree):
    blueprint, generated, default_object = create_blueprint("BP_PDZombieController", unreal.PDZombieController)
    reference = unreal.StateTreeReference()
    reference.set_editor_property("state_tree", state_tree)
    default_object.get_editor_property("state_tree_ai").set_editor_property("state_tree_ref", reference)
    save_blueprint(blueprint)
    return generated


def set_mesh(default_object, mesh_path, anim_class=None):
    mesh = default_object.get_editor_property("mesh")
    mesh.set_editor_property("skeletal_mesh_asset", unreal.load_asset(mesh_path))
    if anim_class:
        mesh.set_editor_property("anim_class", anim_class)
    # 팩 메시는 발이 원점이고 +Y를 바라본다. 캡슐 바닥에 발을 맞추고 앞을 +X로 돌린다.
    half_height = default_object.get_editor_property("capsule_component").get_unscaled_capsule_half_height()
    mesh.set_editor_property("relative_location", unreal.Vector(0.0, 0.0, -half_height))
    mesh.set_editor_property("relative_rotation", unreal.Rotator(roll=0.0, pitch=0.0, yaw=-90.0))


def create_stats(name, overrides):
    """종류별 수치 에셋을 만든다. 이미 있으면 기획이 고친 값을 지키도록 그대로 쓴다."""
    path = f"{BLUEPRINT_FOLDER}/{name}"
    if assets.does_asset_exist(path):
        return unreal.load_asset(path)
    factory = unreal.DataAssetFactory()
    factory.set_editor_property("data_asset_class", unreal.PDZombieStatsData)
    data = asset_tools.create_asset(name, BLUEPRINT_FOLDER, unreal.PDZombieStatsData, factory)
    for prop, value in overrides.items():
        data.set_editor_property(prop, value)
    assets.save_loaded_asset(data, False)
    return data


def create_zombie(attack_anims, controller_class, anim_class):
    blueprint, generated, default_object = create_blueprint("BP_PDZombie", unreal.PDZombie)
    set_mesh(default_object, NORMAL_MESH, anim_class)
    default_object.set_editor_property("stats", create_stats("DA_ZombieStats_Normal", {}))
    default_object.set_editor_property("attack_anims", attack_anims)
    default_object.set_editor_property("ai_controller_class", controller_class)
    set_voices(default_object, NORMAL_VOICES)
    save_blueprint(blueprint)
    return generated


def create_disruptor(parent_class, attack_anims):
    blueprint, generated, default_object = create_blueprint("BP_PDZombie_Disruptor", parent_class)
    set_mesh(default_object, DISRUPTOR_MESH)
    default_object.set_editor_property("stats", create_stats("DA_ZombieStats_Disruptor", DISRUPTOR_VALUES))
    # 같은 공격 동작들을 쓰고, 짧은 준비 시간에 맞춰 시작 지점만 달라진다.
    default_object.set_editor_property("attack_anims", attack_anims)
    set_voices(default_object, DISRUPTOR_VOICES)
    save_blueprint(blueprint)
    return generated


def create_thrower(parent_class):
    """투척 좀비(승인안 §23): 일반 좀비 자식. 외형·공격 동작·목소리는 일반 좀비를 물려받고 수치 에셋과 돌만 다르다."""
    rock_blueprint, rock_class, _ = create_blueprint("BP_PDZombieProjectile_Rock", unreal.PDZombieProjectile)
    save_blueprint(rock_blueprint)
    blueprint, generated, default_object = create_blueprint("BP_PDZombie_Thrower", parent_class)
    default_object.set_editor_property("stats", create_stats("DA_ZombieStats_Thrower", THROWER_VALUES))
    default_object.set_editor_property("projectile_class", rock_class)
    # 15~20m 떨어져 던지니 일반 좀비와 같은 목소리 제한(먼 것부터 끊음)을 쓰면 가장 먼저 끊긴다. 엘리트처럼 제한 없음.
    default_object.set_editor_property("voice_concurrency", None)
    save_blueprint(blueprint)
    return generated


def main_thrower():
    """투척 좀비 에셋만 만든다(다른 에셋은 건드리지 않음). BP_PDZombie가 이미 있어야 한다."""
    normal = unreal.load_asset(f"{BLUEPRINT_FOLDER}/BP_PDZombie")
    if normal is None:
        raise RuntimeError("BP_PDZombie not found; run the full script first")
    thrower_class = create_thrower(unreal.BlueprintEditorLibrary.generated_class(normal))
    unreal.log(f"[CreateZombieAssets] thrower done: {thrower_class.get_path_name()}")


# 절차적 보정 층(승인안 §11): 값은 UPDZombieAnimInstance가 매 프레임 계산하고, 그래프는 컴포넌트 공간에서 그대로 더한다.
# 순서: foot → ik_foot 복사(팩 걷기·조깅 애니는 ik_foot이 움직이지 않음) → 골반·ik_foot 지면 보정 → Leg IK
#       → 기울기(spine_02) → 피격 튕김(spine_03, head) → 바라보기(spine_04, head)
PROCEDURAL_PARENT = "/Script/PADO.PDZombieAnimInstance"
FOOT_IK_MAX_LOD = 1  # 이보다 먼 LOD에서는 발 노드를 건너뛴다(성능)


def _bone(name):
    reference = unreal.BoneReference()
    reference.set_editor_property("bone_name", name)
    return reference


def _set_node(node, *, node_property="node", **values):
    settings = node.get_editor_property(node_property)
    for key, value in values.items():
        settings.set_editor_property(key, value)
    node.set_editor_property(node_property, settings)


def add_procedural_layers():
    path = f"{ANIMATION_FOLDER}/ABP_Zombie"
    abp = assets.load_asset(path)
    parent = unreal.load_class(None, PROCEDURAL_PARENT)
    if parent is None:
        raise RuntimeError(f"missing {PROCEDURAL_PARENT} (build the editor first)")
    if unreal.BlueprintEditorLibrary.get_blueprint_parent_class(abp) != parent:
        unreal.BlueprintEditorLibrary.reparent_blueprint(abp, parent)
        unreal.BlueprintEditorLibrary.compile_blueprint(abp)
    anim = unreal.BlueprintGraphEditor.get_graph_editor_by_name(abp, "AnimGraph")
    nodes = anim.list_all_nodes()
    if any("ModifyBone" in n.get_class().get_name() for n in nodes):
        unreal.log("[CreateZombieAssets] ABP_Zombie procedural layers already present")
        return
    root = next(n for n in nodes if "Root" in n.get_class().get_name())
    result = pin(root, "Result")
    sources = result.list_connected_pins()
    if len(sources) != 1:
        raise RuntimeError(f"ABP_Zombie output expected one source, got {len(sources)}")
    source_pose = sources[0]
    result.break_pin_links()
    root.set_node_pos(unreal.IntPoint(2900, 0))

    x = 50
    to_component = anim.create_node_from_name(node_type(anim, "ConvertSpaces|LocalToComponent"), unreal.Vector2D(x, 0), [])
    if not source_pose.try_create_connection(to_component.list_input_pins()[0]):
        raise RuntimeError("connect slot -> LocalToComponent failed")
    previous = to_component

    def chain(node):
        nonlocal previous, x
        out_pin = next(p for p in previous.list_output_pins())
        in_pin = next(p for p in node.list_input_pins() if "Pose" in str(p.get_pin_name()))
        if not out_pin.try_create_connection(in_pin):
            raise RuntimeError(f"chain failed: {previous.get_name()} -> {node.get_name()}")
        previous = node

    def add(kind, **values):
        nonlocal x
        x += 230
        node = anim.create_node_from_name(node_type(anim, kind), unreal.Vector2D(x, 0), [])
        _set_node(node, **values)
        chain(node)
        return node

    def feed(node, pin_name, variable):
        getter = anim.add_get_member_variable_node(variable)
        position = node.get_node_pos()
        getter.set_node_pos(unreal.IntPoint(position.x - 40, position.y + 220))
        connect(getter, variable, node, pin_name)

    additive = unreal.BoneModificationMode.BMM_ADDITIVE
    ignore = unreal.BoneModificationMode.BMM_IGNORE
    component = unreal.BoneControlSpace.BCS_COMPONENT_SPACE
    foot_lod = {"lod_threshold": FOOT_IK_MAX_LOD}

    for side in ("l", "r"):
        add("SkeletalControls|CopyBone", source_bone=_bone(f"foot_{side}"), target_bone=_bone(f"ik_foot_{side}"),
            copy_translation=True, copy_rotation=True, copy_scale=False, control_space=component, **foot_lod)
    for bone, variable in (("pelvis", "PelvisOffset"), ("ik_foot_l", "FootOffsetL"), ("ik_foot_r", "FootOffsetR")):
        node = add("SkeletalControls|Transform(Modify)Bone", bone_to_modify=_bone(bone), translation_mode=additive,
                   translation_space=component, rotation_mode=ignore, scale_mode=ignore, **foot_lod)
        feed(node, "Translation", variable)
    legs = []
    for side in ("l", "r"):
        leg = unreal.AnimLegIKDefinition()
        leg.set_editor_property("ik_foot_bone", _bone(f"ik_foot_{side}"))
        leg.set_editor_property("fk_foot_bone", _bone(f"foot_{side}"))
        leg.set_editor_property("num_bones_in_limb", 2)
        legs.append(leg)
    add("SkeletalControls|LegIK", legs_definition=legs, **foot_lod)
    for bone, variable in (("spine_02", "LeanRotation"), ("spine_03", "HitChestRotation"), ("head", "HitHeadRotation"),
                           ("spine_04", "LookSpineRotation"), ("head", "LookHeadRotation")):
        node = add("SkeletalControls|Transform(Modify)Bone", bone_to_modify=_bone(bone), rotation_mode=additive,
                   rotation_space=component, translation_mode=ignore, scale_mode=ignore)
        feed(node, "Rotation", variable)

    x += 230
    to_local = anim.create_node_from_name(node_type(anim, "ConvertSpaces|ComponentToLocal"), unreal.Vector2D(x, 0), [])
    chain(to_local)
    if not next(p for p in to_local.list_output_pins()).try_create_connection(result):
        raise RuntimeError("connect ComponentToLocal -> Root failed")
    unreal.BlueprintEditorLibrary.compile_blueprint(abp)
    problems = [n.get_name() for n in anim.list_nodes_with_errors()]
    if problems:
        raise RuntimeError(f"ABP_Zombie compile errors: {problems}")
    assets.save_loaded_asset(abp)
    unreal.log("[CreateZombieAssets] ABP_Zombie procedural layers added (look, lean, hit, foot IK)")


# 상체 Walk Slow + 하체 속도별 이동(사용자 결정 C): 이동 애니메이션마다 좌우 발 디딤 싱크 마커(L·R)를 넣고,
# 하체 블렌드스페이스를 동기화 그룹 리더, 상체 Walk Slow를 따름이로 두어 팔 흔들림이 다리 걸음과 좌우까지 맞게 한다.
SYNC_GROUP = "ZombieLocomotion"
SYNC_TRACK = "Sync"
SYNC_ANIMS = FOOTSTEP_ANIMS + UPPER_ONLY_ANIMS
UPPER_WALK_ANIM = SLOW_WALK[0]


def find_forward_steps(animation):
    """좌우 발이 골반보다 가장 앞으로 나간 순간(디딤 직전)을 시간순으로. 끌며 걷는 동작도 안정적으로 잡히고 좌우가 번갈아 나온다."""
    options = unreal.AnimPoseEvaluationOptions()
    step = 1.0 / 60.0
    length = animation.get_play_length()
    events = []
    for bone, label in (("foot_l", "L"), ("foot_r", "R")):
        series = []
        time = 0.0
        while time < length:
            pose = unreal.AnimPoseExtensions.get_anim_pose_at_time(animation, time, options)
            foot = unreal.AnimPoseExtensions.get_bone_pose(pose, bone, unreal.AnimPoseSpaces.WORLD).translation
            pelvis = unreal.AnimPoseExtensions.get_bone_pose(pose, "pelvis", unreal.AnimPoseSpaces.WORLD).translation
            series.append((time, foot.y - pelvis.y))  # 이 뼈대는 +Y가 앞
            time += step
        values = [v for _, v in series]
        low, high = min(values), max(values)
        upper, lower = low + (high - low) * 0.75, low + (high - low) * 0.4
        # 반복 애니메이션이라 세 바퀴를 이어 훑고 가운데 바퀴에서 찾은 것만 쓴다(경계에 걸친 디딤도 잡힌다).
        loop = [(t + length * lap, v) for lap in range(3) for t, v in series]
        armed, best = False, None
        for t, v in loop:
            if armed and v >= upper and (best is None or v > best[1]):
                best = (t, v)
            if best is not None and v < upper:
                if length <= best[0] < 2.0 * length:
                    events.append((round(best[0] - length, 4), label))
                best, armed = None, False
            if v <= lower:
                armed = True
    events.sort()
    # 좌우가 번갈아 나오게 한다(놓친 디딤 때문에 같은 발이 연달아 오면 뒤의 것을 버린다).
    alternating = []
    for event in events:
        if not alternating or alternating[-1][1] != event[1]:
            alternating.append(event)
    if len(alternating) > 1 and alternating[0][1] == alternating[-1][1]:
        alternating.pop()
    return alternating


def add_locomotion_sync_markers():
    library = unreal.AnimationLibrary
    for path in SYNC_ANIMS:
        animation = unreal.load_asset(path)
        steps = find_forward_steps(animation)
        if len(steps) < 2:
            raise RuntimeError(f"{path}: not enough foot steps for sync markers {steps}")
        animation.modify()
        if library.is_valid_anim_notify_track_name(animation, SYNC_TRACK):
            library.remove_animation_sync_markers_by_track(animation, SYNC_TRACK)
        else:
            library.add_animation_notify_track(animation, SYNC_TRACK)
        for time, label in steps:
            library.add_animation_sync_marker(animation, label, time, SYNC_TRACK)
        assets.save_loaded_asset(animation, False)
        unreal.log(f"[CreateZombieAssets] {animation.get_name()} sync markers {steps}")


def use_slow_walk_upper_body():
    abp = assets.load_asset(f"{ANIMATION_FOLDER}/ABP_Zombie")
    anim = unreal.BlueprintGraphEditor.get_graph_editor_by_name(abp, "AnimGraph")
    nodes = anim.list_all_nodes()
    layered = next(n for n in nodes if "LayeredBoneBlend" in n.get_class().get_name())
    base_sources = pin(layered, "BasePose").list_connected_pins()
    upper_sources = pin(layered, "BlendPoses_0").list_connected_pins()
    if len(base_sources) != 1 or len(upper_sources) != 1:
        raise RuntimeError("ABP_Zombie layered blend inputs changed; expected one base and one upper source")
    lower = base_sources[0].get_owning_node()
    upper_slot = upper_sources[0].get_owning_node()
    slot_input = pin(upper_slot, "Source")
    current = slot_input.list_connected_pins()
    if current and "TwoWayBlend" in current[0].get_owning_node().get_class().get_name():
        unreal.log("[CreateZombieAssets] ABP_Zombie upper body already uses Walk Slow")
        return
    for source in current:
        old = source.get_owning_node()
        for p in old.list_all_pins():
            p.break_pin_links()
        old.set_node_pos(unreal.IntPoint(-1000, 900))  # 연결을 끊은 옛 상체 블렌드스페이스(실행되지 않음)

    # 하체: 속도별 이동이 박자의 기준(리더).
    _set_node(lower, group_name=SYNC_GROUP, group_role=unreal.AnimGroupRole.ALWAYS_LEADER,
              method=unreal.AnimSyncMethod.SYNC_GROUP)
    idle = anim.create_node_from_name(node_type(anim, "Sequences|Play'" + IDLE_ANIM.split("/")[-1] + "'"), unreal.Vector2D(-1000, 300), [])
    walk = anim.create_node_from_name(node_type(anim, "Sequences|Play'" + UPPER_WALK_ANIM.split("/")[-1] + "'"), unreal.Vector2D(-1000, 480), [])
    # 상체 Walk Slow는 하체 걸음 박자를 따라간다(같은 동기화 그룹, 싱크 마커 L·R로 좌우까지).
    _set_node(walk, group_name=SYNC_GROUP, group_role=unreal.AnimGroupRole.ALWAYS_FOLLOWER,
              method=unreal.AnimSyncMethod.SYNC_GROUP)
    blend = anim.create_node_from_name(node_type(anim, "Blends|TwoWayBlend"), unreal.Vector2D(-760, 380), [])
    connect(idle, "Pose", blend, "A")
    connect(walk, "Pose", blend, "B")
    alpha = anim.add_get_member_variable_node("UpperWalkAlpha")
    alpha.set_node_pos(unreal.IntPoint(-1000, 640))
    connect(alpha, "UpperWalkAlpha", blend, "Alpha")
    if not next(p for p in blend.list_output_pins()).try_create_connection(slot_input):
        raise RuntimeError("connect upper blend -> UpperBody slot failed")
    unreal.BlueprintEditorLibrary.compile_blueprint(abp)
    problems = [n.get_name() for n in anim.list_nodes_with_errors()]
    if problems:
        raise RuntimeError(f"ABP_Zombie compile errors: {problems}")
    assets.save_loaded_asset(abp)
    unreal.log("[CreateZombieAssets] ABP_Zombie upper body = Idle/Walk Slow synced to legs")


# 뛸 때 상체가 다리 박자를 그대로 따르면 팔이 2.5배로 빨라져 휘적거린다(사용자 피드백).
# 빨라질수록 고정 빠르기 Walk Slow(박자 맞춤 없음)로 넘긴다. 비율은 UPDZombieAnimInstance::UpperFreeAlpha.
UPPER_FREE_PLAY_RATE = 0.85
# 빠르게 가속할 때 서로 다른 박자의 팔 동작이 섞이는 시간을 줄인다.
UPPER_FREE_BLEND_SCALE = 1.5
UPPER_MESH_SPACE_ROTATION = False


def upper_follows_pelvis():
    """기존 ABP의 상하체 섞기 기준을 UPPER_MESH_SPACE_ROTATION으로 맞춘다."""
    abp = assets.load_asset(f"{ANIMATION_FOLDER}/ABP_Zombie")
    anim = unreal.BlueprintGraphEditor.get_graph_editor_by_name(abp, "AnimGraph")
    layered = next(n for n in anim.list_all_nodes() if "LayeredBoneBlend" in n.get_class().get_name())
    _set_node(layered, mesh_space_rotation_blend=UPPER_MESH_SPACE_ROTATION)
    unreal.BlueprintEditorLibrary.compile_blueprint(abp)
    assets.save_loaded_asset(abp)
    unreal.log(f"[CreateZombieAssets] ABP_Zombie upper/lower blend mesh-space rotation = {UPPER_MESH_SPACE_ROTATION}")


def cap_upper_walk_tempo():
    abp = assets.load_asset(f"{ANIMATION_FOLDER}/ABP_Zombie")
    anim = unreal.BlueprintGraphEditor.get_graph_editor_by_name(abp, "AnimGraph")
    nodes = anim.list_all_nodes()
    layered = next(n for n in nodes if "LayeredBoneBlend" in n.get_class().get_name())
    upper_slot = pin(layered, "BlendPoses_0").list_connected_pins()[0].get_owning_node()
    upper_blend = pin(upper_slot, "Source").list_connected_pins()[0].get_owning_node()
    walk_input = pin(upper_blend, "B")
    tempo_scale = unreal.InputScaleBias(scale=UPPER_FREE_BLEND_SCALE)
    getters = [n for n in nodes if "VariableGet" in n.get_class().get_name()]
    if any(str(p.get_pin_name()) == "UpperFreeAlpha" for n in getters for p in n.list_all_pins()):
        # 이미 나뉘어 있으면 고정 빠르기만 맞춘다(빠르기 블렌드의 B 입력 = 박자 맞춤 없는 Walk Slow).
        tempo = walk_input.list_connected_pins()[0].get_owning_node()
        free_walk = pin(tempo, "B").list_connected_pins()[0].get_owning_node()
        _set_node(free_walk, play_rate=UPPER_FREE_PLAY_RATE)
        _set_node(tempo, node_property="blend_node", alpha_scale_bias=tempo_scale)
        unreal.BlueprintEditorLibrary.compile_blueprint(abp)
        problems = [n.get_name() for n in anim.list_nodes_with_errors()]
        if problems:
            raise RuntimeError(f"ABP_Zombie compile errors: {problems}")
        if not assets.save_loaded_asset(abp):
            raise RuntimeError("ABP_Zombie save failed")
        unreal.log("[CreateZombieAssets] ABP_Zombie upper free walk rate -> %.2f" % UPPER_FREE_PLAY_RATE)
        return
    sources = walk_input.list_connected_pins()
    if len(sources) != 1:
        raise RuntimeError("ABP_Zombie upper walk input changed; run use_slow_walk_upper_body first")
    synced_walk = sources[0]
    walk_input.break_pin_links()
    free_walk = anim.create_node_from_name(node_type(anim, "Sequences|Play'" + UPPER_WALK_ANIM.split("/")[-1] + "'"), unreal.Vector2D(-1000, 760), [])
    _set_node(free_walk, play_rate=UPPER_FREE_PLAY_RATE)
    tempo = anim.create_node_from_name(node_type(anim, "Blends|TwoWayBlend"), unreal.Vector2D(-820, 600), [])
    _set_node(tempo, node_property="blend_node", alpha_scale_bias=tempo_scale)
    if not synced_walk.try_create_connection(pin(tempo, "A")):
        raise RuntimeError("connect synced walk -> tempo blend failed")
    connect(free_walk, "Pose", tempo, "B")
    alpha = anim.add_get_member_variable_node("UpperFreeAlpha")
    alpha.set_node_pos(unreal.IntPoint(-1000, 920))
    connect(alpha, "UpperFreeAlpha", tempo, "Alpha")
    if not next(p for p in tempo.list_output_pins()).try_create_connection(walk_input):
        raise RuntimeError("connect tempo blend -> upper blend failed")
    unreal.BlueprintEditorLibrary.compile_blueprint(abp)
    problems = [n.get_name() for n in anim.list_nodes_with_errors()]
    if problems:
        raise RuntimeError(f"ABP_Zombie compile errors: {problems}")
    assets.save_loaded_asset(abp)
    unreal.log("[CreateZombieAssets] ABP_Zombie upper walk: synced when slow, free x%.2f when fast" % UPPER_FREE_PLAY_RATE)


# 14 사용자 결정: 팩 공격 동작이 대부분 왼손이라 공격마다 반반 확률로 상체 동작을 좌우 반전한다(UPDZombieAnimInstance::bMirrorAttack).
MIRROR_TABLE_NAME = "MDT_Zombie"
# 팩토리의 스켈레톤은 Python에서 정할 수 없어(protected) 뼈 이름 규칙이 같은(UE5 마네킹 _l/_r) 프로젝트 미러 테이블을 복제한다(원본 수정 없음).
MIRROR_TABLE_SOURCE = "/Game/PADO/GASP/Characters/UEFN_Mannequin/Rigs/MDT_UEFN_Mannequin"
MIRROR_BLEND_SECONDS = 0.2


def create_mirror_table():
    """SKEL_Zombie 미러 테이블. 팩 메시가 마네킹처럼 +Y를 보므로 좌우 축도 원본(X)과 같다. 좀비에 없는 뼈의 줄은 무시된다."""
    path = f"{ANIMATION_FOLDER}/{MIRROR_TABLE_NAME}"
    if assets.does_asset_exist(path):
        return assets.load_asset(path)
    table = assets.duplicate_asset(MIRROR_TABLE_SOURCE, path)
    if table is None:
        raise RuntimeError(f"Failed to create {path} from {MIRROR_TABLE_SOURCE}")
    table.set_editor_property("skeleton", unreal.load_asset(SKELETON))
    rows = unreal.DataTableFunctionLibrary.get_data_table_row_names(table)
    if not rows:
        raise RuntimeError(f"{path} has no mirrored bone pairs")
    assets.save_loaded_asset(table, False)
    unreal.log(f"[CreateZombieAssets] {MIRROR_TABLE_NAME}: {len(rows)} rows, axis {table.get_editor_property('mirror_axis')}")
    return table


def mirror_upper_attacks():
    """ABP_Zombie: UpperBody 슬롯(공격 몽타주) → Mirror(bMirrorAttack) → Inertialization → 상하체 섞기.

    Mirror의 전환 블렌드(BlendTime)는 관성 블렌드 요청이라 뒤쪽에 Inertialization 노드가 있어야 실제로 섞인다
    (없으면 "No Inertialization node found" 경고와 함께 바로 뒤집힌다). 이미 있는 노드는 그대로 둔다.
    """
    table = create_mirror_table()
    abp = assets.load_asset(f"{ANIMATION_FOLDER}/ABP_Zombie")
    anim = unreal.BlueprintGraphEditor.get_graph_editor_by_name(abp, "AnimGraph")
    nodes = anim.list_all_nodes()
    layered = next(n for n in nodes if "LayeredBoneBlend" in n.get_class().get_name())
    upper_input = pin(layered, "BlendPoses_0")
    mirror = next((n for n in nodes if "AnimGraphNode_Mirror" in n.get_class().get_name()), None)
    has_inertialization = any("AnimGraphNode_Inertialization" in n.get_class().get_name() for n in nodes)
    if mirror and has_inertialization:
        unreal.log("[CreateZombieAssets] ABP_Zombie upper attack mirror already present")
        return
    if mirror is None:
        sources = upper_input.list_connected_pins()
        if len(sources) != 1:
            raise RuntimeError("ABP_Zombie layered blend upper input changed; expected one source (UpperBody slot)")
        upper_slot = sources[0]
        mirror = anim.create_node_from_name(node_type(anim, "Misc.|Mirror"), unreal.Vector2D(-600, 300), [])
        _set_node(mirror, mirror_data_table=table, blend_time=MIRROR_BLEND_SECONDS)
        upper_input.break_pin_links()
        if not upper_slot.try_create_connection(pin(mirror, "Source")):
            raise RuntimeError("connect UpperBody slot -> Mirror failed")
        flag = anim.add_get_member_variable_node("bMirrorAttack")
        flag.set_node_pos(unreal.IntPoint(-800, 420))
        connect(flag, "bMirrorAttack", mirror, "bMirror")
    upper_input.break_pin_links()
    inertialization = anim.create_node_from_name(node_type(anim, "Misc.|Inertialization"), unreal.Vector2D(-440, 300), [])
    connect(mirror, "Pose", inertialization, "Source")
    connect(inertialization, "Pose", layered, "BlendPoses_0")
    unreal.BlueprintEditorLibrary.compile_blueprint(abp)
    problems = [n.get_name() for n in anim.list_nodes_with_errors()]
    if problems:
        raise RuntimeError(f"ABP_Zombie compile errors: {problems}")
    if not assets.save_loaded_asset(abp):
        raise RuntimeError("ABP_Zombie save failed")
    unreal.log(f"[CreateZombieAssets] ABP_Zombie upper attack mirror -> {table.get_name()} (inertial blend {MIRROR_BLEND_SECONDS}s)")


def add_turn_step_speed():
    """승인안 §24: 제자리에서 도는 동안 다리가 제자리걸음을 하게 한다.
    이벤트 그래프의 Speed에 폰 속도 대신 max(폰 속도, TurnStepSpeed)를 넣는다(TurnStepSpeed는 UPDZombieAnimInstance가 계산).
    이미 연결돼 있으면 그대로 둔다. ABP_Zombie_Thrower 같은 자식 애님 BP는 이 그래프를 물려받는다."""
    abp = unreal.load_asset(f"{ANIMATION_FOLDER}/ABP_Zombie")
    events = unreal.BlueprintGraphEditor.get_graph_editor_by_name(abp, "EventGraph")

    def pin_names(node):
        return [str(p.get_pin_name()) for p in node.list_all_pins()]

    nodes = events.list_all_nodes()
    if any({"A", "B", "ReturnValue"} <= set(pin_names(n)) for n in nodes):
        unreal.log("[CreateZombieAssets] ABP_Zombie turn step speed already wired")
        return
    setters = [n for n in nodes if "VariableSet" in n.get_class().get_name() and "Speed" in pin_names(n)]
    if len(setters) != 1:
        raise RuntimeError(f"ABP_Zombie event graph: expected one Set Speed node, found {len(setters)}")
    speed_input = pin(setters[0], "Speed")
    sources = speed_input.list_connected_pins()
    if len(sources) != 1:
        raise RuntimeError("ABP_Zombie Set Speed input changed; expected one source (velocity length)")
    larger = events.add_call_function_node("/Script/Engine.KismetMathLibrary:FMax")
    turn_step = events.add_get_member_variable_node("TurnStepSpeed")
    larger.set_node_pos(unreal.IntPoint(880, 300))
    turn_step.set_node_pos(unreal.IntPoint(650, 420))
    speed_input.break_pin_links()
    if not sources[0].try_create_connection(pin(larger, "A")):
        raise RuntimeError("connect velocity length -> FMax.A failed")
    connect(turn_step, "TurnStepSpeed", larger, "B")
    connect(larger, "ReturnValue", setters[0], "Speed")
    unreal.BlueprintEditorLibrary.compile_blueprint(abp)
    if not assets.save_loaded_asset(abp):
        raise RuntimeError("ABP_Zombie save failed")
    unreal.log("[CreateZombieAssets] ABP_Zombie Speed = max(pawn speed, TurnStepSpeed)")


def clean_sync_markers():
    """§27 A: 팩 원래 싱크 마커(트랙 1·2)가 우리 마커('Sync')와 발마다 겹쳐 R,R,L,L로 들어가 있었다 → 'Sync'만 남긴다.
    대기 동작은 마커를 모두 지운다(24초에 L·R 하나뿐)."""
    library = unreal.AnimationLibrary
    for path in SYNC_ANIMS + (IDLE_ANIM,):
        animation = unreal.load_asset(path)
        animation.modify()
        for track in [str(name) for name in library.get_animation_notify_track_names(animation)]:
            if track != SYNC_TRACK or path == IDLE_ANIM:
                library.remove_animation_sync_markers_by_track(animation, track)
        assets.save_loaded_asset(animation, False)
        unreal.log(f"[CreateZombieAssets] {animation.get_name()} sync markers " + " ".join(
            f"{m.get_editor_property('marker_name')}@{m.get_editor_property('time'):.2f}" for m in library.get_animation_sync_markers(animation)))


def bake_ik_feet(paths=IK_FOOT_BAKE_ANIMS):
    """§27 A: 동작의 ik_foot_l/r을 매 프레임 foot_l/r 위치·회전(컴포넌트 공간)으로 굽는다.
    조깅은 ik_foot이 한자리에 멈춰 있어 다리 IK가 발을 그 자리로 끌어당겨 다리가 거의 움직이지 않았다."""
    options = unreal.AnimPoseEvaluationOptions()
    for path in paths:
        animation = unreal.load_asset(path)
        frames = unreal.AnimationLibrary.get_num_keys(animation) - 1
        length = animation.get_play_length()
        keys = {"ik_foot_l": ([], [], []), "ik_foot_r": ([], [], [])}
        for index in range(frames + 1):
            pose = unreal.AnimPoseExtensions.get_anim_pose_at_time(animation, length * index / frames, options)
            root = unreal.AnimPoseExtensions.get_bone_pose(pose, "ik_foot_root", unreal.AnimPoseSpaces.WORLD)
            for ik_bone in keys:
                foot = unreal.AnimPoseExtensions.get_bone_pose(pose, ik_bone.replace("ik_", ""), unreal.AnimPoseSpaces.WORLD)
                local = unreal.MathLibrary.make_relative_transform(foot, root)
                keys[ik_bone][0].append(local.translation)
                keys[ik_bone][1].append(local.rotation)
                keys[ik_bone][2].append(local.scale3d)
        controller = animation.controller
        controller.open_bracket("ik_foot follows foot", False)
        try:
            for bone, (positions, rotations, scales) in keys.items():
                if not controller.set_bone_track_keys(bone, positions, rotations, scales, False):
                    controller.add_bone_track(bone, False)
                    if not controller.set_bone_track_keys(bone, positions, rotations, scales, False):
                        raise RuntimeError(f"{path}: could not write {bone}")
        finally:
            controller.close_bracket(False)
        assets.save_loaded_asset(animation, False)
        unreal.log(f"[CreateZombieAssets] {animation.get_name()} ik_foot baked from foot ({frames + 1} keys)")


def slow_run_cadence(scale=RUN_CADENCE_SCALE):
    """BS_Zombie_Locomotion 샘플을 LOCOMOTION_LAYOUT으로 둔다(대기 0은 그대로). 걷기 속도를 넘는 샘플은 배속 × scale."""
    blend_space = assets.load_asset(f"{ANIMATION_FOLDER}/BS_Zombie_Locomotion")
    blend_space.modify()
    idle = unreal.BlendSample()
    idle.set_editor_property("animation", unreal.load_asset(IDLE_ANIM))
    idle.set_editor_property("sample_value", unreal.Vector(0.0, 0.0, 0.0))
    idle.set_editor_property("rate_scale", 1.0)
    samples = [idle]
    for (anim_path, natural), speed in LOCOMOTION_LAYOUT:
        sample = unreal.BlendSample()
        sample.set_editor_property("animation", unreal.load_asset(anim_path))
        sample.set_editor_property("sample_value", unreal.Vector(speed, 0.0, 0.0))
        rate = speed / natural
        sample.set_editor_property("rate_scale", rate * scale if speed > WALK[1] else rate)
        samples.append(sample)
    for sample in samples:
        unreal.log(f"[CreateZombieAssets] locomotion {sample.get_editor_property('animation').get_name()} @ "
                   f"{sample.get_editor_property('sample_value').x:.0f} cm/s x{sample.get_editor_property('rate_scale'):.2f}")
    blend_space.set_editor_property("sample_data", samples, ALWAYS_NOTIFY)
    editors = unreal.get_editor_subsystem(unreal.AssetEditorSubsystem)
    editors.open_editor_for_assets([blend_space])  # 열 때 실행용 보간 데이터(ResampleData)를 다시 만든다
    assets.save_loaded_asset(blend_space, False)
    editors.close_all_editors_for_asset(blend_space)
    return blend_space


def main():
    for folder in (BLUEPRINT_FOLDER, STATE_TREE_FOLDER, ANIMATION_FOLDER):
        if not assets.does_directory_exist(folder):
            assets.make_directory(folder)
    normal = unreal.get_default_object(unreal.PDZombieStatsData)
    blend_space = create_blend_space(normal.get_editor_property("walk_speed"), normal.get_editor_property("chase_speed"),
                                     DISRUPTOR_VALUES["chase_speed"])
    anim_class = create_anim_blueprint(blend_space)
    add_procedural_layers()
    add_turn_step_speed()
    add_locomotion_sync_markers()
    use_slow_walk_upper_body()
    cap_upper_walk_tempo()
    mirror_upper_attacks()
    attack_anims = create_attack_anims(create_whoosh_cue())
    add_footstep_notifies()
    state_tree = create_state_tree()
    controller_class = create_controller(state_tree)
    normal_class = create_zombie(attack_anims, controller_class, anim_class)
    disruptor_class = create_disruptor(normal_class, attack_anims)
    thrower_class = create_thrower(normal_class)
    unreal.log(f"[CreateZombieAssets] done: {state_tree.get_path_name()} {controller_class.get_path_name()} "
               f"{normal_class.get_path_name()} {disruptor_class.get_path_name()} {thrower_class.get_path_name()}")


if "thrower" in sys.argv[1:]:
    main_thrower()
elif "turnstep" in sys.argv[1:]:
    add_turn_step_speed()
elif "cadence" in sys.argv[1:]:
    slow_run_cadence()
elif "s27a" in sys.argv[1:]:
    clean_sync_markers()
    bake_ik_feet()
    slow_run_cadence()
else:
    main()
