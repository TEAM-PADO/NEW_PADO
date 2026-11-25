"""Set up the raider boss's cosmetic two-hand hold and muzzle effect in Unreal Editor."""
import unreal as u

RAIDER = "/Game/PADO/AI/BluePrints/Raider"
WEAPON = "/Game/Fab/Apocalyptic_Flamethrower/apocalyptic_flamethrower/StaticMeshes/apocalyptic_flamethrower"
FLAME = "/Game/Realistic_Starter_VFX_Pack_Vol2/Particles/Fire/P_flamethrower"
SOURCE_ANIM = "/Game/PADO/MHC/RangedEnemy/ABP_MetaHuman_Retarget_RangedEnemy"
OUTPUT_ANIM = RAIDER + "/ABP_RaiderBoss_Flamer"
ASSETS = u.EditorAssetLibrary
SUB = u.get_engine_subsystem(u.SubobjectDataSubsystem)
SUB_LIB = u.SubobjectDataBlueprintFunctionLibrary

# Fit reference, measured on the Raider Boss's retargeted body in L_Test_OTY.
# The weapon and both arm targets use the same body component space at runtime.
BODY_ORIGIN = u.Vector(0, 0, -88)
BODY_ROTATION = u.Quat(0, 0, -0.70710678, 0.70710678)
WEAPON_YAW = u.Quat(0, 0, -0.70710678, 0.70710678)
HANDLE = u.Vector(0.0, -25.0, -9.0)
# Position wrists behind the grips so the palms, rather than the wrist joints, sit on them.
RIGHT_WRIST = HANDLE + u.Vector(-2.0, -7.0, 0.0)
LEFT_WRIST = u.Vector(6.0, -15.0, -6.0)
RIGHT_GRIP = u.Vector(27, 14, 32)
MUZZLE = u.Vector(0.0, 25.0, 1.0)
WEAPON_ORIGIN = RIGHT_GRIP - WEAPON_YAW.rotate_vector(HANDLE)


def body_point(p):
    return BODY_ROTATION.inversed().rotate_vector(p - BODY_ORIGIN)


def weapon_point(p):
    return body_point(WEAPON_ORIGIN + WEAPON_YAW.rotate_vector(p))


def pin(node, *names):
    return next(p for p in node.list_all_pins() if str(p.get_pin_name()).lower() in names)


def vector_pin(node, name, value):
    pin(node, name).set_pin_value(f"(X={value.x:.6f},Y={value.y:.6f},Z={value.z:.6f})")


def connect(out, target):
    if not out.try_create_connection(target):
        raise RuntimeError(f"Could not connect {out.get_pin_name()} to {target.get_pin_name()}")


def save(bp):
    if not ASSETS.save_loaded_asset(bp, False):
        raise RuntimeError(f"Could not save {bp.get_name()}")


def bone(name):
    ref = u.BoneReference()
    ref.set_editor_property("bone_name", name)
    return ref


def anim_blueprint():
    bp = ASSETS.load_asset(OUTPUT_ANIM) if ASSETS.does_asset_exist(OUTPUT_ANIM) else ASSETS.duplicate_asset(SOURCE_ANIM, OUTPUT_ANIM)
    graph = u.BlueprintGraphEditor.get_graph_editor_by_name(bp, "AnimGraph")
    root = next(n for n in graph.list_all_nodes() if n.get_class().get_name() == "AnimGraphNode_Root")
    tail = root.list_input_pins()[0]
    kinds = graph.list_available_nodes([])

    def add(fragment, x):
        name = next(k for k in kinds if fragment.lower().replace(" ", "") in k.lower().replace(" ", ""))
        return graph.create_node_from_name(name, u.Vector2D(x, 0), [])

    iks = [n for n in graph.list_all_nodes() if n.get_class().get_name() == "AnimGraphNode_TwoBoneIK"]
    if not iks:
        source = tail.list_connected_pins()[0]
        tail.break_pin_links()
        local_to_component = add("ConvertSpaces|LocalToComponent", 1100)
        connect(source, local_to_component.list_input_pins()[0])
        previous = local_to_component
        for i in range(2):
            node = add("SkeletalControls|TwoBoneIK", 1350 + 270 * i)
            connect(previous.list_output_pins()[0], next(p for p in node.list_input_pins() if "pose" in str(p.get_pin_name()).lower()))
            previous = node
            iks.append(node)
        component_to_local = add("ConvertSpaces|ComponentToLocal", 1980)
        connect(previous.list_output_pins()[0], component_to_local.list_input_pins()[0])
        connect(component_to_local.list_output_pins()[0], tail)

    space = u.BoneControlSpace.BCS_COMPONENT_SPACE
    if len(iks) != 2:
        raise RuntimeError("Unexpected arm IK graph")
    for i, node in enumerate(iks):
        right = i == 0
        values = node.get_editor_property("node")
        values.set_editor_property("ik_bone", bone("hand_r" if right else "hand_l"))
        values.set_editor_property("effector_location_space", space)
        hand = weapon_point(RIGHT_WRIST if right else LEFT_WRIST)
        elbow = body_point(u.Vector(6, 43 if right else -43, 5))
        values.set_editor_property("effector_location", hand)
        values.set_editor_property("joint_target_location_space", space)
        values.set_editor_property("joint_target_location", elbow)
        values.set_editor_property("maintain_effector_rel_rot", True)
        node.set_editor_property("node", values)
        vector_pin(node, "effectorlocation", hand)
        vector_pin(node, "jointtargetlocation", elbow)
    u.BlueprintEditorLibrary.compile_blueprint(bp)
    if graph.list_nodes_with_errors():
        raise RuntimeError("Raider two-hand animation graph failed to compile")
    save(bp)
    return u.BlueprintEditorLibrary.generated_class(bp)


def subobjects(bp):
    items = {}
    for h in SUB.k2_gather_subobject_data_for_blueprint(bp):
        data = SUB.k2_find_subobject_data_from_handle(h)
        obj = SUB_LIB.get_object_for_blueprint(data, bp)
        if obj:
            items[obj.get_name().removesuffix("_GEN_VARIABLE")] = (h, obj)
    return items


def add_component(bp, parent, name, cls):
    items = subobjects(bp)
    if name in items:
        return items[name][1]
    params = u.AddNewSubobjectParams(parent_handle=items[parent][0], new_class=cls, blueprint_context=bp)
    handle, fail = SUB.add_new_subobject(params)
    if str(fail):
        raise RuntimeError(str(fail))
    if not SUB.rename_subobject(handle, name):
        raise RuntimeError(f"Could not name {name}")
    data = SUB.k2_find_subobject_data_from_handle(handle)
    return SUB_LIB.get_object(data)


def wire_flame_event(bp, name, function):
    graph = u.BlueprintGraphEditor.get_graph_editor_by_name(bp, "EventGraph")
    if graph.find_event_node(name):
        return
    event = graph.add_custom_event_node(name)
    component = graph.add_get_member_variable_node("FlamerMuzzleFX")
    call = graph.add_call_function_node("/Script/Engine.ActorComponent:" + function)
    event.set_node_pos(u.IntPoint(0, 600 if function == "Activate" else 900))
    component.set_node_pos(u.IntPoint(0, 700 if function == "Activate" else 1000))
    call.set_node_pos(u.IntPoint(300, 600 if function == "Activate" else 900))
    connect(pin(event, "then"), pin(call, "execute"))
    connect(pin(component, "flamermuzzlefx"), pin(call, "self"))


def configure():
    bp = ASSETS.load_asset(RAIDER + "/BP_PDRaiderBoss")
    mesh, flame = ASSETS.load_asset(WEAPON), ASSETS.load_asset(FLAME)
    assert bp and mesh and flame
    gun = add_component(bp, "Body", "FabFlamer", u.StaticMeshComponent)
    gun.set_static_mesh(mesh)
    gun.set_collision_enabled(u.CollisionEnabled.NO_COLLISION)
    gun.set_editor_property("relative_location", body_point(WEAPON_ORIGIN))
    gun.set_editor_property("relative_rotation", (BODY_ROTATION.inversed() * WEAPON_YAW).rotator())
    fx = add_component(bp, "FabFlamer", "FlamerMuzzleFX", u.ParticleSystemComponent)
    fx.set_editor_property("template", flame)
    fx.set_editor_property("relative_location", MUZZLE)
    # This Cascade effect is authored along local Z; the Fab nozzle faces local +Y.
    fx.set_editor_property("relative_rotation", u.Rotator(pitch=-90, yaw=90))
    fx.set_editor_property("relative_scale3d", u.Vector(0.76, 0.76, 0.76))
    fx.set_editor_property("auto_activate", False)
    body = subobjects(bp)["Body"][1]
    if "BP_PDRaiderBoss" not in body.get_path_name():
        raise RuntimeError("Body is not a boss-specific component override")
    body.set_editor_property("anim_class", anim_blueprint())
    equipment = subobjects(bp)["AIEquipment"][1]
    if "BP_PDRaiderBoss" not in equipment.get_path_name():
        raise RuntimeError("Equipment is not a boss-specific component override")
    equipment.set_editor_property("equipment_preset", None)
    wire_flame_event(bp, "StartFlameEffect", "Activate")
    wire_flame_event(bp, "StopFlameEffect", "Deactivate")
    u.BlueprintEditorLibrary.compile_blueprint(bp)
    graph = u.BlueprintGraphEditor.get_graph_editor_by_name(bp, "EventGraph")
    if graph.list_nodes_with_errors():
        raise RuntimeError("Raider Boss event graph failed to compile")
    save(bp)
    u.log("[FabFlamer] saved boss cosmetic hold and muzzle effects")


configure()
