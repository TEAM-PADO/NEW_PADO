"""Generate elite locomotion and a posed sequence for the zombie it throws."""
import math
import unreal as u

ROOT = "/Game/PADO/AI/BluePrints/Zombie/Elite"
ASSETS = u.EditorAssetLibrary


def duplicate(source, target):
    return ASSETS.load_asset(target) if ASSETS.does_asset_exist(target) else ASSETS.duplicate_asset(source, target)


def save(asset):
    if not ASSETS.save_loaded_asset(asset, False):
        raise RuntimeError(f"Could not save {asset.get_name()}")


def direction_rotation(current, desired):
    a, b = current / current.length(), desired / desired.length()
    cross = a.cross(b)
    return u.Quat(cross.x, cross.y, cross.z, 1.0 + a.dot(b)).normalized()


def build():
    mesh = ASSETS.load_asset("/Game/Zombie/Meshes/SK_Zombie")
    skeleton = u.SkeletonModifier()
    if not skeleton.set_skeletal_mesh(mesh):
        raise RuntimeError("Missing zombie reference skeleton")
    names = [str(name) for name in skeleton.get_all_bone_names()]
    parents = {b: str(skeleton.get_parent_name(b)) for b in names}
    ref = {b: skeleton.get_bone_transform(b, False) for b in names}
    idle_original = ASSETS.load_asset("/Game/Zombie/Animations/Anim_Zombie_Idle")

    def pose(rotations, directions):
        world = {}
        for bone in names:
            parent = world.get(parents[bone], u.Quat(0, 0, 0, 1))
            rotation = parent * rotations[bone]
            if bone in directions:
                child, desired = directions[bone]
                current = rotation.rotate_vector(ref[child].translation)
                rotation = direction_rotation(current, u.Vector(*desired)) * rotation
                rotations[bone] = parent.inversed() * rotation
            world[bone] = rotation

    def write(animation, frames, positions, rotations, scales):
        controller = animation.controller
        controller.open_bracket("Elite zombie poses", False)
        try:
            controller.set_number_of_frames(u.FrameNumber(frames), False)
            for bone, keys in rotations.items():
                if not controller.set_bone_track_keys(bone, positions[bone], keys, scales[bone], False):
                    controller.add_bone_track(bone, False)
                    if not controller.set_bone_track_keys(bone, positions[bone], keys, scales[bone], False):
                        raise RuntimeError(f"Could not write {bone}")
        finally:
            controller.close_bracket(False)
        save(animation)

    idle = duplicate(idle_original.get_path_name(), ROOT + "/Animations/Anim_Elite_Idle")
    frames = u.AnimationLibrary.get_num_keys(idle_original) - 1
    arms = [f"{bone}_{side}" for side in ("l", "r") for bone in ("upperarm", "lowerarm")]
    pos, rot, scale = ({b: [] for b in arms} for _ in range(3))
    for index in range(frames + 1):
        t = index / frames
        keys = u.AnimationLibrary.get_bone_poses_for_time(idle_original, names, t * idle_original.get_play_length(), False, mesh)
        transforms = dict(zip(names, keys))
        rotations = {b: transforms[b].rotation for b in names}
        sway = math.sin(t * math.tau) * 0.06
        directions = {}
        # Upper arm about 26° out from the body (was 15°) so the thicker torso and deltoids
        # don't read as arms pressed into the armpits; the forearm follows outward.
        for side, sign in (("l", 1), ("r", -1)):
            directions[f"upperarm_{side}"] = (f"lowerarm_{side}", (sign * (0.48 + sway), 0.06, -1))
            directions[f"lowerarm_{side}"] = (f"hand_{side}", (sign * (0.30 + sway), 0.34, -1))
        pose(rotations, directions)
        for bone in arms:
            pos[bone].append(transforms[bone].translation)
            rot[bone].append(rotations[bone])
            scale[bone].append(transforms[bone].scale3d)
    write(idle, frames, pos, rot, scale)

    # Moving upper body: the zombie walk-slow arms swing across the chest, which went inside the bulked elite torso
    # (PIE: right elbow and hand reached the body centre line). Keep each frame's forward/back swing but give the upper
    # arm and forearm a minimum outward lean so they pass beside the body.
    walk_original = ASSETS.load_asset("/Game/Zombie/Animations/Anim_Zombie_Walk_Slow")
    walk = duplicate(walk_original.get_path_name(), ROOT + "/Animations/Anim_Elite_Walk_Slow")
    walk_frames = u.AnimationLibrary.get_num_keys(walk_original) - 1
    pos, rot, scale = ({b: [] for b in arms} for _ in range(3))
    # (bone, child, minimum outward component of the bone direction, extra push outward)
    outward_rules = (("upperarm", "lowerarm", 0.45, 0.15), ("lowerarm", "hand", 0.28, 0.10))
    # Elbow bend (deg between upper arm and forearm): the clip averages ~20 deg (nearly straight, hands hanging to the
    # shins on the long elite arms). Add a bend in the clip's own elbow plane, at least MIN, never past MAX.
    elbow_extra, elbow_min, elbow_max = 25.0, 40.0, 100.0
    for index in range(walk_frames + 1):
        t = index / walk_frames
        keys = u.AnimationLibrary.get_bone_poses_for_time(walk_original, names, t * walk_original.get_play_length(), False, mesh)
        transforms = dict(zip(names, keys))
        rotations = {b: transforms[b].rotation for b in names}
        world = {}
        for bone in names:
            world[bone] = world.get(parents[bone], u.Quat(0, 0, 0, 1)) * rotations[bone]
        directions = {}
        for side, sign in (("l", 1), ("r", -1)):
            for bone, child, minimum, push in outward_rules:
                current = world[f"{bone}_{side}"].rotate_vector(ref[f"{child}_{side}"].translation)
                current = current / max(0.001, current.length())
                outward = min(0.95, max(sign * current.x + push, minimum))
                rest = math.sqrt(max(0.0, 1.0 - outward * outward))
                side_free = math.sqrt(current.y ** 2 + current.z ** 2)
                y, z = (current.y / side_free * rest, current.z / side_free * rest) if side_free > 0.001 else (0.0, -rest)
                directions[f"{bone}_{side}"] = (f"{child}_{side}", (sign * outward, y, z))
            upper = u.Vector(*directions[f"upperarm_{side}"][1])
            upper = upper / upper.length()
            fore = u.Vector(*directions[f"lowerarm_{side}"][1])
            fore = fore / fore.length()
            bend = math.degrees(math.acos(max(-1.0, min(1.0, upper.dot(fore)))))
            target = max(bend, min(elbow_max, max(elbow_min, bend + elbow_extra)))
            plane = fore - upper * upper.dot(fore)
            if plane.length() < 0.05:  # straight arm: bend toward the front
                plane = u.Vector(0.0, 1.0, 0.0) - upper * upper.y
            plane = plane / plane.length()
            angle = math.radians(target)
            fore = upper * math.cos(angle) + plane * math.sin(angle)
            directions[f"lowerarm_{side}"] = (f"hand_{side}", (fore.x, fore.y, fore.z))
        pose(rotations, directions)
        for bone in arms:
            pos[bone].append(transforms[bone].translation)
            rot[bone].append(rotations[bone])
            scale[bone].append(transforms[bone].scale3d)
    write(walk, walk_frames, pos, rot, scale)

    original_blend = ASSETS.load_asset("/Game/PADO/AI/BluePrints/Animations/BS_Zombie_Locomotion")
    blend = duplicate(original_blend.get_path_name(), ROOT + "/BS_Elite_Locomotion")
    # The elite is the same mesh at 1.5x scale, so each cycle covers 1.5x the ground per step. Sample speeds come from
    # the normal-size blend (walk 70, jog 281, run 504: measured stride 63/286/493 cm/s); scale them so the feet
    # match the ground at the elite's speeds (320 chase used the normal jog/run and slid by ~1.5x).
    # Legs move exactly like the normal zombie: same samples, positions and rates as BS_Zombie_Locomotion; only the
    # standing sample is the elite idle. (Rate-scaled layouts for the 1.5x body - Rampage run, then the zombie run at
    # 0.6x - evaluated with the thigh swinging only 2~25 deg in PIE instead of the normal -18~71, so the legs slid.)
    points = []
    for sample in original_blend.get_editor_property("sample_data"):
        speed = sample.get_editor_property("sample_value").x
        animation = idle if abs(speed) < 0.01 else sample.get_editor_property("animation")
        points.append((speed, animation, 0.0))
    # Edit the elite copy's own axis. blend_parameters is a fixed-size array that Python exposes by reference, so
    # editing the one read from the original blend space changed the normal zombies' axis (601 -> 901.5) in memory.
    parameters = blend.get_editor_property("blend_parameters")
    speed_axis = parameters[0]
    speed_axis.set_editor_property("max", points[-1][0])
    parameters[0] = speed_axis
    blend.set_editor_property("blend_parameters", parameters)
    original_max = original_blend.get_editor_property("blend_parameters")[0].get_editor_property("max")
    if abs(original_max - 601.0) > 0.01:
        raise RuntimeError(f"normal zombie blend space axis changed ({original_max}); reload it before saving")
    samples = []
    for speed, animation, natural in points:
        if not animation:
            raise RuntimeError(f"missing locomotion clip for {speed}")
        sample = u.BlendSample()
        sample.set_editor_property("animation", animation)
        sample.set_editor_property("sample_value", u.Vector(speed, 0.0, 0.0))
        sample.set_editor_property("rate_scale", speed / natural if natural > 0.0 else 1.0)
        samples.append(sample)
    blend.set_editor_property("sample_data", samples, u.PropertyAccessChangeNotifyMode.ALWAYS)
    save(blend)
    bp = ASSETS.load_asset(ROOT + "/ABP_Zombie_Elite")
    graph = u.BlueprintGraphEditor.get_graph_editor_by_name(bp, "AnimGraph")
    for node in graph.list_all_nodes():
        if "BlendSpacePlayer" in node.get_class().get_name():
            settings = node.get_editor_property("node")
            settings.set_editor_property("blend_space", blend)
            node.set_editor_property("node", settings)
        elif "SequencePlayer" in node.get_class().get_name():
            # The copied graph also plays the normal idle directly (standing/turn branch); use the elite idle there too.
            settings = node.get_editor_property("node")
            sequence = settings.get_editor_property("sequence")
            if sequence and sequence.get_name() in ("Anim_Zombie_Idle", idle.get_name()):
                settings.set_editor_property("sequence", idle)
                node.set_editor_property("node", settings)
            elif sequence and sequence.get_name() in ("Anim_Zombie_Walk_Slow", walk.get_name()):
                # Moving upper body (and the turn-step legs) use the elite walk with arms clear of the torso.
                settings.set_editor_property("sequence", walk)
                node.set_editor_property("node", settings)
    u.BlueprintEditorLibrary.compile_blueprint(bp)
    if graph.list_nodes_with_errors():
        raise RuntimeError("Elite locomotion blueprint compile failed")
    save(bp)

    flight = duplicate(idle_original.get_path_name(), ROOT + "/Animations/Anim_Zombie_ThrownFlight")
    controller = flight.controller
    controller.remove_all_bone_tracks(False)
    controller.set_frame_rate(u.FrameRate(30, 1), False)
    frames = 48
    pos, rot, scale = ({b: [] for b in names} for _ in range(3))
    for index in range(frames + 1):
        t = index / 30
        tuck = math.sin(math.pi * min(t / 1.15, 1.0))
        lag = math.sin(t * 5.0)
        directions = {}
        for side, sign in (("l", 1), ("r", -1)):
            directions[f"upperarm_{side}"] = (f"lowerarm_{side}", (sign * (0.95 - 0.35 * tuck), 0.2 + sign * lag * 0.34, -0.48 + sign * 0.28))
            directions[f"lowerarm_{side}"] = (f"hand_{side}", (sign * 0.42, 0.83, 0.18 + tuck * 0.6))
            directions[f"thigh_{side}"] = (f"calf_{side}", (sign * 0.17, 0.22 + tuck * 0.63 + sign * 0.16, -1))
            directions[f"calf_{side}"] = (f"foot_{side}", (sign * 0.12, -0.65 - tuck * 0.38, -0.75 + sign * lag * 0.15))
        rotations = {b: ref[b].rotation for b in names}
        pose(rotations, directions)
        for bone in names:
            pos[bone].append(ref[bone].translation)
            rot[bone].append(rotations[bone])
            scale[bone].append(ref[bone].scale3d)
    flight.set_editor_property("enable_root_motion", False)
    write(flight, frames, pos, rot, scale)
    u.log("[ElitePoses] saved locomotion and flight")
    return flight
