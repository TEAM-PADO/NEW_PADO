"""Elite prototype assets. Run in the PADO editor after compiling PDZombieElite."""
import math
import sys
import runpy
from pathlib import Path
import traceback
import unreal

ROOT = "/Game/PADO/AI/BluePrints/Zombie/Elite"
ANIMS = ROOT + "/Animations"
SOURCE = "/Game/ParagonRampage/Characters/Heroes/Rampage"
TARGET = "/Game/Zombie/Meshes/SK_Zombie"
assets = unreal.EditorAssetLibrary
factory = unreal.AssetToolsHelpers.get_asset_tools()
TAG = "[EliteAssets]"


def duplicate(source, destination):
    if assets.does_asset_exist(destination):
        return assets.load_asset(destination)
    result = assets.duplicate_asset(source, destination)
    if not result:
        raise RuntimeError("Duplicate failed " + destination)
    return result


def save(asset):
    if not assets.save_loaded_asset(asset, False):
        raise RuntimeError("Save failed " + asset.get_name())


def pin(node, name):
    return next(p for p in node.list_all_pins() if str(p.get_pin_name()) == name)


def retarget():
    unreal.SystemLibrary.execute_console_command(None,
        'PackageName.RegisterMountPoint /Game/ParagonRampage/ "C:/Unreal Project/Zombie/Content/ParagonRampage/"')
    source = unreal.load_object(None, SOURCE + "/Meshes/Rampage.Rampage")
    target = assets.load_asset(TARGET)
    rigs = []
    for mesh in (source, target):
        rig = unreal.new_object(unreal.IKRigDefinition)
        ctl = unreal.IKRigController.get_controller(rig)
        ctl.set_skeletal_mesh(mesh)
        ctl.apply_auto_generated_retarget_definition()
        ctl.apply_auto_fbik()
        rigs.append(rig)
    retargeter = unreal.new_object(unreal.IKRetargeter)
    ctl = unreal.IKRetargeterController.get_controller(retargeter)
    for side, rig, mesh in zip((unreal.RetargetSourceOrTarget.SOURCE, unreal.RetargetSourceOrTarget.TARGET), rigs, (source, target)):
        ctl.set_ik_rig(side, rig)
        ctl.set_preview_mesh(side, mesh)
    if ctl.get_num_retarget_ops() == 0:
        ctl.add_default_ops()
    for side, rig in zip((unreal.RetargetSourceOrTarget.SOURCE, unreal.RetargetSourceOrTarget.TARGET), rigs):
        ctl.assign_ik_rig_to_all_ops(side, rig)
    ctl.auto_map_chains(unreal.AutoMapChainType.FUZZY, True)
    ctl.auto_align_all_bones(unreal.RetargetSourceOrTarget.TARGET)
    # Jog_Biped_Fwd: the brute's own run cycle for chasing (the normal zombie cycles slide at 1.5x size).
    # Ability_RipNToss_Jog_*: walking with the zombie in hand, four ways (approval §15/§18, carry_setup).
    names = ("Ability_RipNToss_Rip", "Ability_RipNToss_Idle", "Ability_RipNToss_Toss", "Attack_Biped_Melee_A", "Jog_Biped_Fwd",
             "Ability_RipNToss_Jog_Fwd", "Ability_RipNToss_Jog_Bwd", "Ability_RipNToss_Jog_Lft", "Ability_RipNToss_Jog_Rgt")
    registry = unreal.AssetRegistryHelpers.get_asset_registry()
    registry.scan_paths_synchronous([SOURCE + "/Animations"], True)
    for name in names:
        path = ANIMS + "/Elite_" + name
        if assets.does_asset_exist(path):
            continue
        data = assets.find_asset_data(SOURCE + "/Animations/" + name)
        made = unreal.IKRetargetBatchOperation.duplicate_and_retarget(
            [data], source, target, retargeter, "", "", "Elite_", "", ANIMS, False, False, False)
        if not made:
            raise RuntimeError("Retarget failed " + name)
        for result in made:
            animation = result.get_asset()
            animation.set_editor_property("enable_root_motion", True)
            animation.set_editor_property("force_root_lock", True)
            save(animation)
            unreal.log(f"{TAG} retarget {animation.get_path_name()} length={animation.get_play_length():.3f}")


def elite_anim_blueprint():
    bp = duplicate("/Game/PADO/AI/BluePrints/Animations/ABP_Zombie", ROOT + "/ABP_Zombie_Elite")
    graph = unreal.BlueprintGraphEditor.get_graph_editor_by_name(bp, "AnimGraph")
    nodes = graph.list_all_nodes()
    if not any("Slot" in n.get_class().get_name() and
               str(n.get_editor_property("node").get_editor_property("slot_name")) == "DefaultSlot" for n in nodes):
        output = next(n for n in nodes if "AnimGraphNode_Root" in n.get_class().get_name())
        target = pin(output, "Result")
        source = target.list_connected_pins()[0]
        kind = next(t for t in graph.list_available_nodes([]) if "slot'defaultslot'" in t.lower())
        node = graph.create_node_from_name(kind, unreal.Vector2D(3500, 0), [])
        target.break_pin_links()
        if not source.try_create_connection(pin(node, "Source")) or not pin(node, "Pose").try_create_connection(target):
            raise RuntimeError("Full body slot connection failed")
    unreal.BlueprintEditorLibrary.compile_blueprint(bp)
    if graph.list_nodes_with_errors():
        raise RuntimeError("Elite animation blueprint compile failed")
    save(bp)
    return unreal.BlueprintEditorLibrary.generated_class(bp)


def muscular_mesh():
    mesh = duplicate(TARGET, ROOT + "/SK_Zombie_Elite")
    pp = duplicate("/Game/PADO/AI/BluePrints/Animations/ABP_Zombie_Hunch_PostProcess",
                   ROOT + "/ABP_Zombie_Elite_Physique")
    graph = unreal.BlueprintGraphEditor.get_graph_editor_by_name(pp, "AnimGraph")
    for node in graph.list_all_nodes():
        if "ModifyBone" not in node.get_class().get_name():
            continue
        settings = node.get_editor_property("node")
        bone = str(settings.get_editor_property("bone_to_modify").get_editor_property("bone_name"))
        settings.set_editor_property("rotation", unreal.Rotator(roll={"spine_02": 3, "spine_03": 5, "spine_04": 3, "head": -6}.get(bone, 0)))
        settings.set_editor_property("scale_mode", unreal.BoneModificationMode.BMM_IGNORE)
        node.set_editor_property("node", settings)
    # Limb nodes left with every mode on Ignore modify nothing and warn on each compile: remove them (carcass §30).
    runpy.run_path(str(Path(__file__).with_name("FixZombieAssetWarnings.py")), run_name="elite_physique")["prune_noop_modify_bones"](pp)
    unreal.BlueprintEditorLibrary.compile_blueprint(pp)
    if graph.list_nodes_with_errors():
        raise RuntimeError("Physique blueprint compile failed")
    save(pp)
    mesh.set_editor_property("post_process_anim_blueprint", unreal.BlueprintEditorLibrary.generated_class(pp))
    save(mesh)
    # Sculpt always reads the unchanged normal source and never compounds volume.
    runpy.run_path(str(Path(__file__).with_name("SculptZombieElite.py")))["sculpt"]()
    return mesh


def blueprint(anim_class, mesh):
    path = ROOT + "/BP_PDZombie_Elite"
    if assets.does_asset_exist(path):
        bp = assets.load_asset(path)
    else:
        bp_factory = unreal.BlueprintFactory()
        bp_factory.set_editor_property("parent_class", unreal.PDZombieElite)
        bp = factory.create_asset("BP_PDZombie_Elite", ROOT, unreal.Blueprint, bp_factory)
    unreal.BlueprintEditorLibrary.compile_blueprint(bp)
    cdo = unreal.get_default_object(unreal.BlueprintEditorLibrary.generated_class(bp))
    normal = unreal.get_default_object(unreal.load_class(None, "/Game/PADO/AI/BluePrints/Zombie/BP_PDZombie.BP_PDZombie_C"))
    for name in ("ai_controller_class", "idle_voice", "chase_voice", "death_voice"):
        cdo.set_editor_property(name, normal.get_editor_property(name))
    stats_path = ROOT + "/DA_ZombieStats_Elite"
    if not assets.does_asset_exist(stats_path):
        df = unreal.DataAssetFactory()
        df.set_editor_property("data_asset_class", unreal.PDZombieStatsData)
        stats = factory.create_asset("DA_ZombieStats_Elite", ROOT, unreal.PDZombieStatsData, df)
        for prop, value in {"max_health": 600.0, "walk_speed": 100.0, "chase_speed": 320.0,
                            "attack_damage": 30.0, "attack_reach": 190.0, "attack_start_range": 130.0,
                            "windup_seconds": 0.8, "recovery_seconds": 1.2,
                            "sight_radius": 2400.0, "lose_sight_radius": 2700.0,
                            "hide_when_unreachable": False}.items():
            stats.set_editor_property(prop, value)
        save(stats)
    cdo.set_editor_property("stats", assets.load_asset(stats_path))
    cdo.set_editor_property("throwable_zombie_class", normal.get_class())
    # Actor scale also scales the gameplay capsule. Physique is a separate, elite-only post process.
    cdo.get_editor_property("capsule_component").set_editor_property("relative_scale3d", unreal.Vector(1.5, 1.5, 1.5))
    mc = cdo.get_editor_property("mesh")
    mc.set_editor_property("skeletal_mesh_asset", mesh)
    mc.set_editor_property("anim_class", anim_class)
    mc.set_editor_property("relative_location", unreal.Vector(0, 0, -93))
    mc.set_editor_property("relative_rotation", unreal.Rotator(yaw=-90))
    for prop, name in (("pickup_animation", "Ability_RipNToss_Rip"), ("hold_animation", "Ability_RipNToss_Idle"), ("toss_animation", "Ability_RipNToss_Toss")):
        cdo.set_editor_property(prop, assets.load_asset(ANIMS + "/Elite_" + name))
    attack_path = ROOT + "/AM_Elite_Melee"
    if not assets.does_asset_exist(attack_path):
        mf = unreal.AnimMontageFactory()
        mf.set_editor_property("target_skeleton", mesh.get_editor_property("skeleton"))
        montage = factory.create_asset("AM_Elite_Melee", ROOT, unreal.AnimMontage, mf)
        segment = unreal.AnimSegment()
        animation = assets.load_asset(ANIMS + "/Elite_Attack_Biped_Melee_A")
        segment.set_editor_property("anim_reference", animation)
        segment.set_editor_property("anim_end_time", animation.get_play_length())
        track = unreal.AnimTrack()
        track.set_editor_property("anim_segments", [segment])
        slot = unreal.SlotAnimationTrack()
        slot.set_editor_property("slot_name", "DefaultSlot")
        slot.set_editor_property("anim_track", track)
        montage.set_editor_property("slot_anim_tracks", [slot])
        save(montage)
    attack = unreal.PDZombieAttackAnim()
    attack.set_editor_property("montage", assets.load_asset(attack_path))
    attack.set_editor_property("strike_seconds", MELEE_STRIKE_SECONDS)
    attack.set_editor_property("end_seconds", 0.95)
    cdo.set_editor_property("attack_anims", [attack])
    unreal.BlueprintEditorLibrary.compile_blueprint(bp)
    save(bp)
    unreal.log(f"{TAG} prototype ready {path}")


# Melee like the normal zombie: the swing plays on the upper body (UpperBody slot, spine_01 and up) so the legs keep
# the locomotion that matches capsule movement. Distances are capsule-surface values measured in PIE (hand reach at the
# strike frame), see Docs/엘리트 좀비 프로토타입 작업 승인안.md §9.
# PIE 2026-11-18: the hand is furthest out at montage 0.36~0.39 s, 35~47 cm past the elite capsule surface.
# Strike at that frame; reach covers the hand plus the target's body inside its capsule. A 0.65 s windup plays the
# swing at ~0.6x (0.8 s made it a 0.48x slow-motion swing).
# chase_speed 450: between the player's run (350) and sprint (500) so the elite keeps up with the normal zombies it
# throws; the locomotion blend space plays the Rampage run at stride-matched rates (BuildZombieElitePoses.py).
MELEE = {"attack_start_range": 65.0, "attack_reach": 90.0, "windup_seconds": 0.65, "chase_speed": 450.0}
MELEE_STRIKE_SECONDS = 0.38


def melee_setup():
    montage = assets.load_asset(ROOT + "/AM_Elite_Melee")
    tracks = montage.get_editor_property("slot_anim_tracks")
    for index, track in enumerate(tracks):
        track.set_editor_property("slot_name", "UpperBody")
        tracks[index] = track  # array elements are copies; write the edited struct back
    montage.set_editor_property("slot_anim_tracks", tracks)
    save(montage)
    # Root motion (locked) made the montage override character movement: the elite froze where it started the
    # swing (up to ~3.8 m away) and hit air. The normal zombie keeps walking during the windup; do the same.
    swing = assets.load_asset(ANIMS + "/Elite_Attack_Biped_Melee_A")
    swing.set_editor_property("enable_root_motion", False)
    save(swing)
    stats = assets.load_asset(ROOT + "/DA_ZombieStats_Elite")
    for prop, value in MELEE.items():
        stats.set_editor_property(prop, value)
    save(stats)
    bp = assets.load_asset(ROOT + "/BP_PDZombie_Elite")
    cdo = unreal.get_default_object(unreal.BlueprintEditorLibrary.generated_class(bp))
    attack = unreal.PDZombieAttackAnim()
    attack.set_editor_property("montage", montage)
    attack.set_editor_property("strike_seconds", MELEE_STRIKE_SECONDS)
    attack.set_editor_property("end_seconds", 0.95)
    cdo.set_editor_property("attack_anims", [attack])
    unreal.BlueprintEditorLibrary.compile_blueprint(bp)
    save(bp)
    slots = [str(t.get_editor_property("slot_name")) for t in montage.get_editor_property("slot_anim_tracks")]
    unreal.log(f"{TAG} melee slots={slots} " + " ".join(f"{k}={stats.get_editor_property(k)}" for k in MELEE))


# Get-up for the thrown zombie: FreeAnimationLibrary prone-to-stand (starts face down, head forward, pelvis over the
# root, 2.5 s) retargeted to the zombie skeleton. Placeholder until a zombie-specific clip is sourced (approval §9).
GETUP_SOURCE = "/Game/FreeAnimationLibrary/Animations/UnarmedProne/anim_Prone_To_Stand"
GETUP_SOURCE_MESH = "/Game/FreeAnimationLibrary/Demo/Characters/Mannequins/Meshes/SKM_Manny_Simple"
GETUP_NAME = "Anim_Zombie_GetUp_Prone"


def getup_setup():
    path = ANIMS + "/" + GETUP_NAME
    if not assets.does_asset_exist(path):
        source, target = assets.load_asset(GETUP_SOURCE_MESH), assets.load_asset(TARGET)
        rigs = []
        for mesh in (source, target):
            rig = unreal.new_object(unreal.IKRigDefinition)
            ctl = unreal.IKRigController.get_controller(rig)
            ctl.set_skeletal_mesh(mesh)
            ctl.apply_auto_generated_retarget_definition()
            ctl.apply_auto_fbik()
            rigs.append(rig)
        retargeter = unreal.new_object(unreal.IKRetargeter)
        ctl = unreal.IKRetargeterController.get_controller(retargeter)
        for side, rig, mesh in zip((unreal.RetargetSourceOrTarget.SOURCE, unreal.RetargetSourceOrTarget.TARGET), rigs, (source, target)):
            ctl.set_ik_rig(side, rig)
            ctl.set_preview_mesh(side, mesh)
        if ctl.get_num_retarget_ops() == 0:
            ctl.add_default_ops()
        for side, rig in zip((unreal.RetargetSourceOrTarget.SOURCE, unreal.RetargetSourceOrTarget.TARGET), rigs):
            ctl.assign_ik_rig_to_all_ops(side, rig)
        ctl.auto_map_chains(unreal.AutoMapChainType.FUZZY, True)
        ctl.auto_align_all_bones(unreal.RetargetSourceOrTarget.TARGET)
        data = assets.find_asset_data(GETUP_SOURCE)
        made = unreal.IKRetargetBatchOperation.duplicate_and_retarget(
            [data], source, target, retargeter, "anim_Prone_To_Stand", GETUP_NAME, "", "", ANIMS, False, False, False)
        if not made or not assets.does_asset_exist(path):
            raise RuntimeError("Get-up retarget failed")
        animation = assets.load_asset(path)
        animation.set_editor_property("enable_root_motion", False)
        save(animation)
    animation = assets.load_asset(path)
    bp = assets.load_asset(ROOT + "/BP_PDZombie_Elite")
    cdo = unreal.get_default_object(unreal.BlueprintEditorLibrary.generated_class(bp))
    cdo.set_editor_property("thrown_get_up_animation", animation)
    unreal.BlueprintEditorLibrary.compile_blueprint(bp)
    save(bp)
    unreal.log(f"{TAG} getup {animation.get_name()} length={animation.get_play_length():.2f}")


def configure_flight():
    flight = runpy.run_path(str(Path(__file__).with_name("BuildZombieElitePoses.py")))["build"]()
    bp = assets.load_asset(ROOT + "/BP_PDZombie_Elite")
    cdo = unreal.get_default_object(unreal.BlueprintEditorLibrary.generated_class(bp))
    cdo.set_editor_property("thrown_flight_animation", flight)
    unreal.BlueprintEditorLibrary.compile_blueprint(bp)
    save(bp)


CARRY = "Ability_RipNToss_Jog_Fwd"
# Carry blend space (approval §18): the four RipNToss jogs by walking direction (degrees, right +) and the hold idle at 0.
CARRY_WAYS = (("Ability_RipNToss_Jog_Fwd", (0.0,)), ("Ability_RipNToss_Jog_Rgt", (90.0,)), ("Ability_RipNToss_Jog_Lft", (-90.0,)),
              ("Ability_RipNToss_Jog_Bwd", (-180.0, 180.0)))
CARRY_IDLE = "Ability_RipNToss_Idle"
# Same clip at two speeds, each played at the rate that keeps its planted feet on the ground (like BS_Zombie_Locomotion's
# duplicate walk/jog samples): 150 for slowing down / throwing, top above the carry speed (400).
CARRY_BS_SPEEDS = (150.0, 450.0)
CARRY_BS = ROOT + "/BS_Elite_Carry"
CARRY_SPEED = 400.0
# User 11-19: wait between zombie throws at a target on the elite's own level (was 9 s). Editable on the elite BP.
THROW_COOLDOWN = 4.5
# Approval §20: the arc is set by the launch angle (ThrowArcAngleDegrees); this is now the fastest launch speed allowed.
ZOMBIE_THROW_SPEED = 2200.0
# Throwing hand at the release relative to the body (toward the target, right, up), measured in PIE for the standing
# full-body toss (96~98, 39~41, 89~95). The toss on the move (bThrowOnTheMove) lets go at about (30, 35, 0).
RELEASE_HAND_OFFSET = (96.0, 40.0, 92.0)
# Closest throw from the carry at a target on the same level (a 2.7 m throw barely left the hand).
CARRY_CLOSE_THROW_RANGE = 450.0
# Approval §22: after a standing toss it eases into the idle (blend-out over the follow-through), stands briefly, then goes.
RECOVERY_SECONDS = 0.3
TOSS_BLEND_OUT_SECONDS = 0.3  # 0.45 started fading at 0.42 s, right at the release (0.43 s)
# Elite ABP: the arms move from the idle to the walking arms more gently when it starts walking (normal zombies: 6).
ELITE_UPPER_WALK_BLEND_SPEED = 3.5
# Rampage clips whose ik_foot track sits still (the ABP's leg IK then pins the feet there): baked from the feet.
IK_BAKE = ("Ability_RipNToss_Rip", "Ability_RipNToss_Idle", "Ability_RipNToss_Toss") + tuple(name for name, _ in CARRY_WAYS)


def planted_foot_velocity(animation, samples=64):
    """Average component-space velocity of the feet while each is within 3 cm of its lowest point (on the ground).
    The body moves the opposite way at the same speed."""
    options = unreal.AnimPoseEvaluationOptions()
    length = animation.get_play_length()
    step = length / samples
    total, count = unreal.Vector(0.0, 0.0, 0.0), 0
    for bone in ("foot_l", "foot_r"):
        points = [unreal.AnimPoseExtensions.get_bone_pose(unreal.AnimPoseExtensions.get_anim_pose_at_time(animation, length * i / samples, options),
                                                            bone, unreal.AnimPoseSpaces.WORLD).translation for i in range(samples + 1)]
        lowest = min(p.z for p in points)
        for i in range(samples):
            if points[i].z < lowest + 3.0 and points[i + 1].z < lowest + 3.0:
                total = total + (points[i + 1] - points[i]) * (1.0 / step)
                count += 1
    return total * (1.0 / count) if count else unreal.Vector(0.0, 0.0, 0.0)


def bake_ik_feet(animation):
    """ik_foot_l/r = foot_l/r every frame (component space under ik_foot_root), like CreateZombieAssets.bake_ik_feet (§27 A).
    Retargeted Rampage clips leave ik_foot at one spot, and the ABP's leg IK pulls the feet there: the carry walk's legs
    barely moved (16 cm instead of a 95 cm stride) and the elite slid along the ground."""
    options = unreal.AnimPoseEvaluationOptions()
    frames = unreal.AnimationLibrary.get_num_keys(animation) - 1
    length = animation.get_play_length()
    keys = {"ik_foot_l": ([], [], []), "ik_foot_r": ([], [], [])}
    for index in range(frames + 1):
        pose = unreal.AnimPoseExtensions.get_anim_pose_at_time(animation, length * index / frames, options)
        root = unreal.AnimPoseExtensions.get_bone_pose(pose, "ik_foot_root", unreal.AnimPoseSpaces.WORLD)
        for ik_bone, (positions, rotations, scales) in keys.items():
            foot = unreal.AnimPoseExtensions.get_bone_pose(pose, ik_bone.replace("ik_", ""), unreal.AnimPoseSpaces.WORLD)
            local = unreal.MathLibrary.make_relative_transform(foot, root)
            positions.append(local.translation)
            rotations.append(local.rotation)
            scales.append(local.scale3d)
    controller = animation.controller
    controller.open_bracket("ik_foot follows foot", False)
    try:
        for bone, (positions, rotations, scales) in keys.items():
            if not controller.set_bone_track_keys(bone, positions, rotations, scales, False):
                controller.add_bone_track(bone, False)
                if not controller.set_bone_track_keys(bone, positions, rotations, scales, False):
                    raise RuntimeError(f"{animation.get_name()}: could not write {bone}")
    finally:
        controller.close_bracket(False)
    unreal.log(f"{TAG} {animation.get_name()} ik_foot baked from foot ({frames + 1} keys)")


def carry_setup():
    """Rampage RipNToss clips for picking up, holding, throwing and walking with a zombie in hand (approval §15/§18).
    ik_foot baked from the feet, root motion off on the walks (the AI moves the elite), and the four walks + the hold idle
    laid out in BS_Elite_Carry by direction and speed (the ABP plays it while IsCarryingZombie, carry_graph)."""
    retarget()
    for name in IK_BAKE:
        animation = assets.load_asset(ANIMS + "/Elite_" + name)
        # No root motion: a montage with root motion on (even locked to zero) takes over the movement, and the toss
        # on the move stopped the elite dead. The standing pickup / toss turn movement off anyway.
        animation.set_editor_property("enable_root_motion", False)
        animation.set_editor_property("force_root_lock", True)
        bake_ik_feet(animation)
        save(animation)
    bp = assets.load_asset(ROOT + "/BP_PDZombie_Elite")
    cdo = unreal.get_default_object(unreal.BlueprintEditorLibrary.generated_class(bp))
    scale = cdo.get_editor_property("capsule_component").get_editor_property("relative_scale3d").x
    carry_blend_space(scale)
    cdo.set_editor_property("carry_speed", CARRY_SPEED)
    cdo.set_editor_property("throw_cooldown", THROW_COOLDOWN)
    cdo.set_editor_property("zombie_throw_speed", ZOMBIE_THROW_SPEED)
    cdo.set_editor_property("release_hand_offset", unreal.Vector(*RELEASE_HAND_OFFSET))
    cdo.set_editor_property("carry_close_throw_range", CARRY_CLOSE_THROW_RANGE)
    cdo.set_editor_property("recovery_seconds", RECOVERY_SECONDS)
    cdo.set_editor_property("toss_blend_out_seconds", TOSS_BLEND_OUT_SECONDS)
    abp = assets.load_asset(ROOT + "/ABP_Zombie_Elite")
    unreal.get_default_object(unreal.BlueprintEditorLibrary.generated_class(abp)).set_editor_property(
        "upper_walk_blend_speed", ELITE_UPPER_WALK_BLEND_SPEED)
    unreal.BlueprintEditorLibrary.compile_blueprint(abp)
    save(abp)
    unreal.BlueprintEditorLibrary.compile_blueprint(bp)
    save(bp)
    unreal.log(f"{TAG} carry speed {CARRY_SPEED:.0f} cm/s, body scale {scale}")


def blend_sample(animation, x, y, rate):
    sample = unreal.BlendSample()
    sample.set_editor_property("animation", animation)
    sample.set_editor_property("sample_value", unreal.Vector(x, y, 0.0))
    sample.set_editor_property("rate_scale", rate)
    return sample


def carry_blend_space(scale):
    """BS_Elite_Carry: X = walking direction relative to the body (-180~180, wraps), Y = speed. Each walk sits at its
    direction at CARRY_BS_SPEEDS, played at speed / (its planted-foot speed x body scale) so the feet stay put."""
    skeleton = assets.load_asset(ANIMS + "/Elite_" + CARRY).get_editor_property("skeleton")
    if assets.does_asset_exist(CARRY_BS):
        blend = assets.load_asset(CARRY_BS)
    else:
        bs_factory = unreal.BlendSpaceFactoryNew()
        bs_factory.set_editor_property("target_skeleton", skeleton)
        blend = factory.create_asset("BS_Elite_Carry", ROOT, unreal.BlendSpace, bs_factory)
        if not blend:
            raise RuntimeError("could not create " + CARRY_BS)
    blend.modify()
    notify = unreal.PropertyAccessChangeNotifyMode.ALWAYS
    parameters = blend.get_editor_property("blend_parameters")
    for index, (label, low, high, grid, wrap) in enumerate((("Direction", -180.0, 180.0, 4, True),
                                                           ("Speed", 0.0, CARRY_BS_SPEEDS[-1], 3, False))):
        axis = parameters[index]
        axis.set_editor_property("display_name", label)
        axis.set_editor_property("min", low)
        axis.set_editor_property("max", high)
        axis.set_editor_property("grid_num", grid)
        axis.set_editor_property("wrap_input", wrap)
        parameters[index] = axis
    blend.set_editor_property("blend_parameters", parameters, notify)
    interpolation = blend.get_editor_property("interpolation_param")
    for index, seconds in enumerate((0.15, 0.2)):
        item = interpolation[index]
        item.set_editor_property("interpolation_time", seconds)
        interpolation[index] = item
    blend.set_editor_property("interpolation_param", interpolation, notify)
    idle = assets.load_asset(ANIMS + "/Elite_" + CARRY_IDLE)
    samples = [blend_sample(idle, direction, 0.0, 1.0) for direction in (-180.0, -90.0, 0.0, 90.0, 180.0)]
    for name, directions in CARRY_WAYS:
        animation = assets.load_asset(ANIMS + "/Elite_" + name)
        foot = planted_foot_velocity(animation)
        clip_speed = math.hypot(foot.x, foot.y) * scale
        # The mesh faces +Y (yaw -90): the body walks opposite to the planted foot; in actor space that is (-foot.y, foot.x).
        measured = math.degrees(math.atan2(foot.x, -foot.y))
        for direction in directions:
            for speed in CARRY_BS_SPEEDS:
                samples.append(blend_sample(animation, direction, speed, speed / clip_speed if clip_speed > 1.0 else 1.0))
        unreal.log(f"{TAG} carry {name}: feet {clip_speed:.0f} cm/s at body scale, walks toward {measured:.0f} deg (placed at {directions})")
    blend.set_editor_property("sample_data", samples, notify)
    blend.set_editor_property("notify_trigger_mode", unreal.NotifyTriggerMode.HIGHEST_WEIGHTED_ANIMATION)
    editors = unreal.get_editor_subsystem(unreal.AssetEditorSubsystem)
    editors.open_editor_for_assets([blend])  # opening it rebuilds the runtime interpolation data (ResampleData)
    save(blend)
    editors.close_all_editors_for_asset(blend)
    return blend


def carry_graph():
    """ABP_Zombie_Elite: legs = Two Way Blend(locomotion, BS_Elite_Carry, CarryAlpha) into the LowerBody slot; the upper
    layer (Layered blend per bone) weight = UpperLayerWeight, so while carrying the upper body is the carry walk's and the
    toss on the UpperBody slot covers it only while it plays (approval §18). Skips if already connected."""
    bp = assets.load_asset(ROOT + "/ABP_Zombie_Elite")
    blend_space = assets.load_asset(CARRY_BS)
    graph = unreal.BlueprintGraphEditor.get_graph_editor_by_name(bp, "AnimGraph")
    nodes = graph.list_all_nodes()
    players = [n for n in nodes if "BlendSpacePlayer" in n.get_class().get_name()]
    if any(n.get_editor_property("node").get_editor_property("blend_space") == blend_space for n in players):
        unreal.log(f"{TAG} carry graph already connected")
        return
    lower = next(n for n in nodes if "Slot" in n.get_class().get_name() and
                 str(n.get_editor_property("node").get_editor_property("slot_name")) == "LowerBody")
    layered = next(n for n in nodes if "LayeredBoneBlend" in n.get_class().get_name())
    source = pin(lower, "Source")
    legs_out = source.list_connected_pins()[0]
    legs = legs_out.get_owning_node()
    speed_out = pin(legs, "X").list_connected_pins()[0]
    x, y = lower.get_node_pos().x, lower.get_node_pos().y
    # The player action for this asset ("Blendspace'BS_Elite_Carry'" would make a blend space graph node instead).
    kind = next((t for t in graph.list_available_nodes([]) if t.lower().endswith("blendspaceplayer'bs_elite_carry'")), None)
    if not kind:
        raise RuntimeError("no blend space player node type")
    carry = graph.create_node_from_name(kind, unreal.Vector2D(x - 700, y + 300), [])
    settings = carry.get_editor_property("node")
    settings.set_editor_property("blend_space", blend_space)
    carry.set_editor_property("node", settings)
    mix = graph.create_node_from_name("Animation|Blends|TwoWayBlend", unreal.Vector2D(x - 300, y), [])
    get_alpha = graph.add_get_member_variable_node("CarryAlpha")
    get_alpha.set_node_pos(unreal.IntPoint(int(x) - 520, int(y) + 180))
    get_direction = graph.add_get_member_variable_node("CarryDirection")
    get_direction.set_node_pos(unreal.IntPoint(int(x) - 980, int(y) + 300))
    get_upper = graph.add_get_member_variable_node("UpperLayerWeight")
    layered_pos = layered.get_node_pos()
    get_upper.set_node_pos(unreal.IntPoint(int(layered_pos.x) - 250, int(layered_pos.y) + 220))
    source.break_pin_links()
    out = lambda node: list(node.list_output_pins())[0]
    links = {
        "legs->A": legs_out.try_create_connection(pin(mix, "A")),
        "carry->B": out(carry).try_create_connection(pin(mix, "B")),
        "alpha": out(get_alpha).try_create_connection(pin(mix, "Alpha")),
        "mix->lower": out(mix).try_create_connection(source),
        "direction->X": out(get_direction).try_create_connection(pin(carry, "X")),
        "speed->Y": speed_out.try_create_connection(pin(carry, "Y")),
        "upper weight": out(get_upper).try_create_connection(pin(layered, "BlendWeights_0")),
    }
    unreal.log(f"{TAG} carry graph links {links} (node {kind})")
    if not all(links.values()):
        raise RuntimeError("a carry graph connection failed")
    unreal.BlueprintEditorLibrary.compile_blueprint(bp)
    errors = graph.list_nodes_with_errors()
    if errors:
        raise RuntimeError(f"compile errors on {[n.get_node_title() for n in errors]}")
    save(bp)


FOOTSTEP_CUE = "/Game/Zombie/Sound/Footsteps/SC_Zombie_Footstep"
WHOOSH_CUE = "/Game/PADO/Audio/Zombie/SC_Zombie_Whoosh"
SOUND_TRACK = "Sound"
# Swing sound a little before the hit / release, like the normal zombie attack clips (their whoosh leads the strike).
MELEE_WHOOSH_SECONDS = 0.30   # AM_Elite_Melee strikes at 0.38 s
TOSS_WHOOSH_LEAD = 0.10       # before ReleaseSeconds (toss clip played over TossSeconds)


def foot_contact_times(animation):
    """Foot-down times, same rule as the normal zombie clips (CreateZombieAssets.find_foot_contacts: the foot drops below
    15% of its height range; steps closer than 0.2 s count once)."""
    options = unreal.AnimPoseEvaluationOptions()
    length = animation.get_play_length()
    contacts = []
    for bone in ("foot_l", "foot_r"):
        samples = []
        time = 0.0
        while time < length:
            pose = unreal.AnimPoseExtensions.get_anim_pose_at_time(animation, time, options)
            samples.append((time, unreal.AnimPoseExtensions.get_bone_pose(pose, bone, unreal.AnimPoseSpaces.WORLD).translation.z))
            time += 1.0 / 60.0
        heights = [height for _, height in samples]
        threshold = min(heights) + (max(heights) - min(heights)) * 0.15
        contacts += [samples[i][0] for i in range(len(samples)) if samples[i - 1][1] > threshold >= samples[i][1]]
    times = []
    for time in sorted(contacts):
        if not times or time - times[-1] >= 0.2:
            times.append(time)
    return times


def add_sound_notifies(animation, times, sound):
    """Adds PlaySound notifies once (an animation that already plays this sound is left alone)."""
    for event in unreal.AnimationLibrary.get_animation_notify_events(animation):
        notify = event.get_editor_property("notify")
        if notify and notify.get_class().get_name() == "AnimNotify_PlaySound" and notify.get_editor_property("sound") == sound:
            return 0
    if SOUND_TRACK not in [str(name) for name in unreal.AnimationLibrary.get_animation_notify_track_names(animation)]:
        unreal.AnimationLibrary.add_animation_notify_track(animation, SOUND_TRACK)
    for time in times:
        notify = unreal.AnimationLibrary.add_animation_notify_event(animation, SOUND_TRACK, time, unreal.AnimNotify_PlaySound)
        notify.set_editor_property("sound", sound)
    save(animation)
    return len(times)


def sounds_setup():
    """The Rampage clips came without sounds: footsteps on the carry walk, a swing whoosh on the melee and the toss,
    matching the normal zombie clips (SC_Zombie_Footstep / SC_Zombie_Whoosh)."""
    footstep = assets.load_asset(FOOTSTEP_CUE)
    whoosh = assets.load_asset(WHOOSH_CUE)
    if not footstep or not whoosh:
        raise RuntimeError("zombie footstep / whoosh cue missing")
    melee = assets.load_asset(ANIMS + "/Elite_Attack_Biped_Melee_A")
    toss = assets.load_asset(ANIMS + "/Elite_Ability_RipNToss_Toss")
    elite = unreal.get_default_object(unreal.load_class(None, ROOT + "/BP_PDZombie_Elite.BP_PDZombie_Elite_C"))
    toss_rate = toss.get_play_length() / max(0.05, elite.get_editor_property("toss_seconds"))
    toss_time = max(0.0, (elite.get_editor_property("release_seconds") - TOSS_WHOOSH_LEAD) * toss_rate)
    walked = {}
    for name, _ in CARRY_WAYS:
        walk = assets.load_asset(ANIMS + "/Elite_" + name)
        steps = foot_contact_times(walk)
        walked[name[-3:]] = (add_sound_notifies(walk, steps, footstep), [round(t, 2) for t in steps])
    added = (add_sound_notifies(melee, [MELEE_WHOOSH_SECONDS], whoosh), add_sound_notifies(toss, [toss_time], whoosh))
    unreal.log(f"{TAG} sounds walks={walked} toss_whoosh={toss_time:.2f} added={added}")


# Steps can be joined with "+" (the editor's py command passes only the first argument), e.g. carry+sounds+carrygraph.
STEPS = set(arg for raw in sys.argv[1:] for arg in raw.split("+"))
try:
    if STEPS & {"melee", "getup", "carry", "sounds", "carrygraph"}:  # only these steps
        if "melee" in STEPS:
            melee_setup()
        if "getup" in STEPS:
            getup_setup()
        if "carry" in STEPS:
            carry_setup()
        if "sounds" in STEPS:
            sounds_setup()
        if "carrygraph" in STEPS:
            carry_graph()
    else:
        retarget()
        if "anims" not in STEPS:
            blueprint(elite_anim_blueprint(), muscular_mesh())
            configure_flight()
            melee_setup()
            getup_setup()
            carry_setup()
            sounds_setup()
            carry_graph()
except Exception:
    unreal.log_error(TAG + " " + traceback.format_exc())
    raise
