"""Inflate elite-only geometry from the unchanged normal source, preserving skin weights."""
import math
import unreal

ELITE_PATH = "/Game/PADO/AI/BluePrints/Zombie/Elite"
ZOMBIE_PATH = "/Game/PADO/AI/BluePrints/Zombie"


def apply_skin(mesh):
    assets = unreal.EditorAssetLibrary
    edit = unreal.MaterialEditingLibrary

    def duplicate(source, name):
        target = f"{ELITE_PATH}/{name}"
        asset = assets.load_asset(target) if assets.does_asset_exist(target) else assets.duplicate_asset(source, target)
        if not asset:
            raise RuntimeError(f"Could not create {target}")
        return asset

    material = duplicate(f"{ZOMBIE_PATH}/M_Zombie_Thrower", "M_Zombie_Elite")
    tint = unreal.find_object(material, "MaterialExpressionConstant3Vector_0")
    if not tint:
        raise RuntimeError("Missing the body color expression")
    tint.set_editor_property("constant", unreal.LinearColor(1.16, 0.085, 0.12, 1.0))
    edit.recompile_material(material)
    instance = duplicate(f"{ZOMBIE_PATH}/MI_Zombie_Thrower", "MI_Zombie_Elite")
    edit.set_material_instance_parent(instance, material)
    # UE 5.8 set_material_instance_vector_parameter_value always returns False, so read the value back instead.
    sss = unreal.LinearColor(0.46, 0.09, 0.075, 1.0)
    edit.set_material_instance_vector_parameter_value(instance, "SSS_Color", sss)
    if abs(edit.get_material_instance_vector_parameter_value(instance, "SSS_Color").g - sss.g) > 0.001:
        raise RuntimeError("Missing the skin scattering color parameter")
    edit.update_material_instance(instance)
    slots = mesh.get_editor_property("materials")
    index = next(i for i, slot in enumerate(slots) if str(slot.material_slot_name) == "Material #14")
    body = slots[index]
    body.set_editor_property("material_interface", instance)
    slots[index] = body
    mesh.set_editor_property("materials", slots)
    if mesh.get_editor_property("materials")[index].material_interface != instance:
        raise RuntimeError("Elite body material assignment did not persist")
    for asset in (material, instance):
        if not assets.save_loaded_asset(asset, False):
            raise RuntimeError(f"Could not save {asset.get_name()}")


def sculpt():
    source = unreal.load_asset("/Game/Zombie/Meshes/SK_Zombie")
    target = unreal.load_asset(f"{ELITE_PATH}/SK_Zombie_Elite")
    modifier = unreal.SkeletonModifier()
    if not modifier.set_skeletal_mesh(source):
        raise RuntimeError("Could not read reference skeleton")
    bone = lambda name: modifier.get_bone_transform(name, True).translation
    # (start bone, end bone, radius, amount, skinned bones, extend before, extend after).
    # Extending a segment past a joint keeps volume there instead of pinching it to zero.
    regions = [
        ("spine_01", "neck_01", 39.0, 0.72, ("spine_",), 0.0, 0.0),
        # Waist and hips: from the crotch through the lower back so the waist no longer pinches in.
        ("pelvis", "spine_03", 30.0, 0.62, ("pelvis", "spine_01", "spine_02"), 0.6, 0.25),
    ]
    for side in ("l", "r"):
        for start, end, radius, amount, before in (
            ("clavicle", "upperarm", 22.0, 0.65, 0.0),
            ("upperarm", "lowerarm", 22.0, 0.96, 0.0),
            ("lowerarm", "hand", 20.0, 0.92, 0.0),
            ("thigh", "calf", 30.0, 0.88, 0.2),
            ("calf", "foot", 22.0, 0.70, 0.0),
        ):
            regions.append((f"{start}_{side}", f"{end}_{side}", radius, amount,
                            (f"{start}_{side}", f"{start}_twist_01_{side}", f"{start}_twist_02_{side}"), before, 0.0))
    segments = []
    for a, b, radius, amount, names, before, after in regions:
        start, end = bone(a), bone(b)
        direction = end - start
        segments.append((start - direction * before, end + direction * after, radius, amount, names))

    # Joint fill: the segment envelopes fall to zero at each joint, which left elbows, knees, wrists,
    # ankles and the shoulder cap at the thin original size between thick muscles. Each joint gets a
    # smooth spherical fill (less than the muscle bellies so joints still read as joints).
    # (joint bone, axis from, axis to, radius, amount, skinned bones, sideways push cm)
    joint_specs = []
    for side in ("l", "r"):
        s = f"_{side}"
        joint_specs += [
            # Shoulder cap (deltoid): strongest, biased outward/up and pushed sideways for wider shoulders.
            ("upperarm" + s, "clavicle" + s, "lowerarm" + s, 17.0, 0.75, ("clavicle" + s, "upperarm" + s), 3.5),
            ("lowerarm" + s, "upperarm" + s, "hand" + s, 13.0, 0.62, ("upperarm" + s, "lowerarm" + s), 0.0),  # elbow
            ("hand" + s, "lowerarm" + s, "hand" + s, 8.0, 0.45, ("lowerarm" + s, "hand" + s), 0.0),             # wrist
            ("calf" + s, "thigh" + s, "foot" + s, 15.0, 0.58, ("thigh" + s, "calf" + s), 0.0),                  # knee
            ("foot" + s, "calf" + s, "foot" + s, 9.0, 0.42, ("calf" + s, "foot" + s), 0.0),                     # ankle
        ]
    joints = []
    for j, a, b, radius, amount, names, push in joint_specs:
        axis = bone(b) - bone(a)
        joints.append((bone(j), axis * (1.0 / max(0.01, axis.length())), radius, amount, names, push,
                       1.0 if j.endswith("_l") else -1.0, j.startswith("upperarm")))


    def inflate(position, influences):
        offset = unreal.Vector()
        for start, end, radius, amount, names in segments:
            skin = sum(w for name, w in influences if any(name.startswith(n) if n.endswith("_") else name == n for n in names))
            if skin <= 0.0:
                continue
            direction = end - start
            length_sq = direction.x**2 + direction.y**2 + direction.z**2
            relative = position - start
            alpha = (relative.x*direction.x + relative.y*direction.y + relative.z*direction.z) / max(0.01, length_sq)
            if not 0.0 < alpha < 1.0:
                continue
            center = start + direction * alpha
            radial = position - center
            distance = radial.length()
            if distance >= radius:
                continue
            # Smooth endpoints preserve elbows, knees and attachment continuity.
            # The forearm, thigh and calf are fuller near the joint above them, then taper.
            if names[0].startswith(("lowerarm_", "calf_")):
                taper = 1.35 - 0.7 * alpha
            elif names[0].startswith("thigh_"):
                taper = 1.2 - 0.45 * alpha
            else:
                taper = 1.0
            weight = math.sin(math.pi * alpha)**1.5 * (1.0 - (distance / radius)**2)**2 * amount * taper
            if names == ("spine_",):
                radial = unreal.Vector(radial.x, radial.y * 0.60, radial.z)
            elif names[0] == "pelvis":
                # Widen the waist sideways more than front/back (no belly, no oversized glutes; front is +Y).
                radial = unreal.Vector(radial.x, radial.y * (0.6 if radial.y >= 0.0 else 0.45), radial.z)
            elif names[0].startswith(("upperarm_", "lowerarm_")):
                side = 1.0 if names[0].endswith("_l") else -1.0
                # Keep more room on the inside of the arm in the idle pose.
                outward = radial.x * side
                radial = unreal.Vector(radial.x * (1.0 if outward >= 0.0 else 0.34), radial.y, radial.z)
            elif names[0].startswith(("thigh_", "calf_")):
                side = 1.0 if names[0].endswith("_l") else -1.0
                # Less growth between the legs; calves grow at the back (-Y; toes point +Y), not the shin.
                outward = radial.x * side
                inner = 0.45 if names[0].startswith("thigh_") else 0.6
                if names[0].startswith("calf_"):
                    back = 1.15 if radial.y < 0.0 else 0.6
                else:
                    back = 0.8 if radial.y < 0.0 else 1.0  # thigh: keep the glute line from bulging
                radial = unreal.Vector(radial.x * (1.0 if outward >= 0.0 else inner), radial.y * back, radial.z)
            offset += radial * (weight * skin)
        for center, axis, radius, amount, names, push, side, shoulder in joints:
            skin = sum(w for name, w in influences if name in names)
            if skin <= 0.0:
                continue
            relative = position - center
            distance = relative.length()
            if distance >= radius:
                continue
            along = relative.x*axis.x + relative.y*axis.y + relative.z*axis.z
            radial = relative - axis * along
            falloff = (1.0 - (distance / radius)**2)**2
            outward = radial.x * side
            if shoulder:
                # The outer deltoid grows most; the top stays moderate (no shoulder-pad dome) and the
                # armpit and chest side stay close to the body.
                radial = unreal.Vector(radial.x * (1.2 if outward >= 0.0 else 0.4), radial.y * 0.85,
                                       radial.z * (0.9 if radial.z >= 0.0 else 0.5))
            else:
                # Same inner-side restraint as the limbs (arms clear the torso, knees clear each other).
                radial = unreal.Vector(radial.x * (1.0 if outward >= 0.0 else 0.45), radial.y, radial.z)
            offset += radial * (falloff * amount * skin)
            if push:
                offset += unreal.Vector(side * push * falloff * skin, 0.0, 0.0)
        return position + offset


    count = unreal.get_editor_subsystem(unreal.SkeletalMeshEditorSubsystem).get_lod_count(source)
    for index in range(count):
        mesh = unreal.DynamicMesh()
        lod = unreal.GeometryScriptMeshReadLOD()
        lod.set_editor_property("lod_index", index)
        lod.set_editor_property("lod_type", unreal.GeometryScriptLODType.SOURCE_MODEL)
        result, outcome = unreal.GeometryScript_AssetUtils.copy_mesh_from_skeletal_mesh(
            source, mesh, unreal.GeometryScriptCopyMeshFromAssetOptions(), lod)
        if outcome != unreal.GeometryScriptOutcomePins.SUCCESS:
            raise RuntimeError(f"Could not read LOD {index}")
        _, positions, _ = unreal.GeometryScript_MeshQueries.get_all_vertex_positions(mesh, False)
        array = unreal.GeometryScript_List.convert_vector_list_to_array(positions)
        _, bones = unreal.GeometryScript_BoneWeights.get_all_bones_info(mesh)
        bone_names = {b.index: str(b.name) for b in bones}
        if not bone_names:
            raise RuntimeError("Source mesh has no bone table")
        changed = []
        for vertex_id, position in enumerate(array):
            _, weights, valid = unreal.GeometryScript_BoneWeights.get_vertex_bone_weights(mesh, vertex_id)
            if not valid:
                raise RuntimeError(f"Missing skin weights at vertex {vertex_id}")
            changed.append(inflate(position, [(bone_names[w.bone_index], w.weight) for w in weights]))
        unreal.GeometryScript_MeshEdits.set_all_mesh_vertex_positions(
            mesh, unreal.GeometryScript_List.convert_array_to_vector_list(changed))
        options = unreal.GeometryScriptCopyMeshToAssetOptions()
        options.set_editor_property("enable_recompute_normals", True)
        options.set_editor_property("enable_recompute_tangents", True)
        write_lod = unreal.GeometryScriptMeshWriteLOD()
        write_lod.set_editor_property("lod_index", index)
        _, outcome = unreal.GeometryScript_AssetUtils.copy_mesh_to_skeletal_mesh(mesh, target, options, write_lod)
        if outcome != unreal.GeometryScriptOutcomePins.SUCCESS:
            raise RuntimeError(f"Could not write LOD {index}")
        unreal.log(f"[EliteSculpt] LOD {index} vertices={len(changed)}")

    apply_skin(target)
    if not unreal.EditorAssetLibrary.save_loaded_asset(target, False):
        raise RuntimeError("Could not save " + target.get_name())
    unreal.log("[EliteSculpt] saved")
