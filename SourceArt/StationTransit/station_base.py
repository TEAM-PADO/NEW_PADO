"""Author the separate deep station using the installed tunnel kit.

Run with UnrealEditor-Cmd -run=pythonscript -script=<this file>.
Only the new map and its /Game/PADO/Levels/Station/DeepStation assets are saved.
"""
import json
import math
import random
from pathlib import Path
import unreal as u

ROOT = Path(u.Paths.project_dir()).resolve()
assert ROOT.name == 'NEW_PADO', str(ROOT)
COMMANDLET = '-run=pythonscript' in u.SystemLibrary.get_command_line().lower()
FOLDER = '/Game/PADO/Levels/Station/DeepStation'
MAP = FOLDER + '/L_Station_Deep'
OUT = ROOT / 'Saved' / 'DeepStation'
OUT.mkdir(parents=True, exist_ok=True)
RNG = random.Random(1105)
SUBSYSTEM = u.get_editor_subsystem(u.EditorActorSubsystem)
ASSETS = u.AssetToolsHelpers.get_asset_tools()
LIB = u.MaterialEditingLibrary
REGISTRY = u.AssetRegistryHelpers.get_asset_registry()
REGISTRY.scan_paths_synchronous(['/Game/UndergroundTunnel', '/Game/ModSci_EngiProps',
                                 '/Game/ModSci_Engineer', '/Game/ModSciInteriors'], True)
PATHS = {}
for root in ['/Game/UndergroundTunnel', '/Game/ModSci_EngiProps',
             '/Game/ModSci_Engineer', '/Game/ModSciInteriors']:
    for data in REGISTRY.get_assets_by_path(root, recursive=True):
        PATHS[str(data.asset_name).lower()] = str(data.package_name)
LOADED = {}
CREATED = []
MATERIALS = {}


def load(name):
    path = name if name.startswith('/') else PATHS[name.lower()]
    if path not in LOADED:
        LOADED[path] = u.load_asset(path)
        assert LOADED[path], path
    return LOADED[path]


def vector(values):
    return u.Vector(*values)


def spawn(kind, label, position, rotation=(0, 0, 0), folder='Structure'):
    actor = SUBSYSTEM.spawn_actor_from_class(kind, vector(position),
                                              u.Rotator(pitch=rotation[0], yaw=rotation[1], roll=rotation[2]))
    assert actor, label
    actor.set_actor_label(label)
    actor.set_folder_path('DeepStation/' + folder)
    actor.tags = [u.Name('DeepStation')]
    CREATED.append(actor)
    return actor


def mesh(name, label, position, scale=(1, 1, 1), rotation=(0, 0, 0),
         folder='Structure', material=None, collision=True):
    actor = spawn(u.StaticMeshActor, label, position, rotation, folder)
    component = actor.static_mesh_component
    component.set_static_mesh(load(name))
    component.set_mobility(u.ComponentMobility.STATIC)
    component.set_collision_enabled(u.CollisionEnabled.QUERY_AND_PHYSICS if collision else u.CollisionEnabled.NO_COLLISION)
    if material:
        for index in range(component.get_num_materials()):
            component.set_material(index, material)
    actor.set_actor_scale3d(vector(scale))
    return actor


def box(label, position, size, material, rotation=(0, 0, 0), folder='Structure', collision=True):
    return mesh('/Engine/BasicShapes/Cube', label, position,
                tuple(value / 100 for value in size), rotation, folder, material, collision)


def fitted(name, label, center, size, rotation=(0, 0, 0), folder='Structure', collision=True):
    asset = load(name)
    bounds = asset.get_bounding_box()
    extent = bounds.max - bounds.min
    scale = tuple(size[i] / (extent.x, extent.y, extent.z)[i] for i in range(3))
    local_center = (bounds.min + bounds.max) * 0.5
    local_center = u.Vector(local_center.x * scale[0], local_center.y * scale[1], local_center.z * scale[2])
    offset = u.MathLibrary.rotate_angle_axis(local_center, rotation[1], u.Vector(0, 0, 1)) if rotation[0] == 0 and rotation[2] == 0 else None
    actor = mesh(name, label, center, scale, rotation, folder, collision=collision)
    if offset is not None:
        actor.set_actor_location(vector(center) - offset, False, False)
    return actor


def bar(label, start, end, width, height, material, folder='Structure', collision=False):
    a, b = vector(start), vector(end)
    midpoint = (a + b) * 0.5
    rotation = u.MathLibrary.find_look_at_rotation(a, b)
    return box(label, (midpoint.x, midpoint.y, midpoint.z), ((b - a).length(), width, height),
               material, (rotation.pitch, rotation.yaw, rotation.roll), folder, collision)


def simple_material(name, color, metal=0, roughness=0.7, glow=0):
    path = FOLDER + '/Materials/' + name
    material = u.load_asset(path) if u.EditorAssetLibrary.does_asset_exist(path) else None
    if material:
        MATERIALS[name] = material
        return material
    material = ASSETS.create_asset(name, FOLDER + '/Materials', u.Material, u.MaterialFactoryNew())
    value = LIB.create_material_expression(material, u.MaterialExpressionConstant3Vector, -300, 0)
    value.set_editor_property('constant', u.LinearColor(*color, 1))
    LIB.connect_material_property(value, '', u.MaterialProperty.MP_BASE_COLOR)
    for property_name, amount in [(u.MaterialProperty.MP_METALLIC, metal), (u.MaterialProperty.MP_ROUGHNESS, roughness)]:
        scalar = LIB.create_material_expression(material, u.MaterialExpressionConstant, -300, 150)
        scalar.set_editor_property('r', amount)
        LIB.connect_material_property(scalar, '', property_name)
    if glow:
        gain = LIB.create_material_expression(material, u.MaterialExpressionMultiply, -100, 250)
        gain.set_editor_property('const_b', glow)
        LIB.connect_material_expressions(value, '', gain, 'A')
        LIB.connect_material_property(gain, '', u.MaterialProperty.MP_EMISSIVE_COLOR)
    LIB.recompile_material(material)
    u.EditorAssetLibrary.save_loaded_asset(material, False)
    MATERIALS[name] = material
    return material


def portal_material():
    path = FOLDER + '/Materials/M_DimensionField'
    if u.EditorAssetLibrary.does_asset_exist(path):
        return load(path)
    material = ASSETS.create_asset('M_DimensionField', FOLDER + '/Materials', u.Material, u.MaterialFactoryNew())
    material.set_editor_property('blend_mode', u.BlendMode.BLEND_TRANSLUCENT)
    material.set_editor_property('shading_model', u.MaterialShadingModel.MSM_UNLIT)
    material.set_editor_property('two_sided', True)
    uv = LIB.create_material_expression(material, u.MaterialExpressionTextureCoordinate, -600, 0)
    time = LIB.create_material_expression(material, u.MaterialExpressionTime, -600, 200)
    field = LIB.create_material_expression(material, u.MaterialExpressionCustom, -100, 0)
    field.set_editor_property('output_type', u.CustomMaterialOutputType.CMOT_FLOAT3)
    inputs = []
    for name in ['UV', 'Time']:
        item = u.CustomInput()
        item.set_editor_property('input_name', name)
        inputs.append(item)
    field.set_editor_property('inputs', inputs)
    field.set_editor_property('code', '''
float2 q = UV * 2 - 1;
float wave = sin(UV.y * 58 + sin(UV.x * 13 + Time * .7) * 3 - Time * 1.4);
float fine = pow(saturate(wave), 12);
float rim = pow(saturate(max(abs(q.x), abs(q.y))), 12);
float center = .16 + .08 * sin(UV.x * 12 + UV.y * 9 + Time * .25);
return float3(.055, .63, .72) * (center + fine * .48 + rim * 2.2);
''')
    LIB.connect_material_expressions(uv, '', field, 'UV')
    LIB.connect_material_expressions(time, '', field, 'Time')
    LIB.connect_material_property(field, '', u.MaterialProperty.MP_EMISSIVE_COLOR)
    opacity = LIB.create_material_expression(material, u.MaterialExpressionConstant, -100, 200)
    opacity.set_editor_property('r', .72)
    LIB.connect_material_property(opacity, '', u.MaterialProperty.MP_OPACITY)
    LIB.recompile_material(material)
    u.EditorAssetLibrary.save_loaded_asset(material, False)
    return material


def habitat_material(refresh=False):
    path = FOLDER + '/Materials/M_Habitat_DistantConcrete'
    if u.EditorAssetLibrary.does_asset_exist(path):
        material = load(path)
        if not refresh:
            return material
        LIB.delete_all_material_expressions(material)
    else:
        material = ASSETS.create_asset('M_Habitat_DistantConcrete', FOLDER + '/Materials', u.Material, u.MaterialFactoryNew())
    material.set_editor_property('shading_model', u.MaterialShadingModel.MSM_UNLIT)
    uv = LIB.create_material_expression(material, u.MaterialExpressionTextureCoordinate, -600, 0)
    uv.set_editor_property('u_tiling', 3)
    uv.set_editor_property('v_tiling', 1.5)
    texture = LIB.create_material_expression(material, u.MaterialExpressionTextureSample, -400, 0)
    texture.set_editor_property('texture', load('/Game/UndergroundTunnel/Textures/Concrete/T_ConcreteWall06c_Albedo'))
    LIB.connect_material_expressions(uv, '', texture, 'UVs')
    tint = LIB.create_material_expression(material, u.MaterialExpressionConstant3Vector, -400, 200)
    tint.set_editor_property('constant', u.LinearColor(.4, .6, .85, 1))
    product = LIB.create_material_expression(material, u.MaterialExpressionMultiply, -100, 0)
    LIB.connect_material_expressions(texture, 'RGB', product, 'A')
    LIB.connect_material_expressions(tint, '', product, 'B')
    LIB.connect_material_property(product, '', u.MaterialProperty.MP_EMISSIVE_COLOR)
    LIB.recompile_material(material)
    u.EditorAssetLibrary.save_loaded_asset(material, False)
    return material


def architectural_material():
    path = FOLDER + '/Materials/M_Station_CastConcrete'
    if u.EditorAssetLibrary.does_asset_exist(path):
        return load(path)
    material = ASSETS.create_asset('M_Station_CastConcrete', FOLDER + '/Materials', u.Material, u.MaterialFactoryNew())
    texture = LIB.create_material_expression(material, u.MaterialExpressionTextureObject, -600, -100)
    texture.set_editor_property('texture', load('/Game/UndergroundTunnel/Textures/Concrete/T_ConcreteWall06c_Albedo'))
    position = LIB.create_material_expression(material, u.MaterialExpressionWorldPosition, -600, 100)
    normal = LIB.create_material_expression(material, u.MaterialExpressionVertexNormalWS, -600, 250)
    triplanar = LIB.create_material_expression(material, u.MaterialExpressionCustom, -100, 0)
    triplanar.set_editor_property('output_type', u.CustomMaterialOutputType.CMOT_FLOAT3)
    inputs = []
    for name in ['Diffuse', 'World', 'Normal']:
        item = u.CustomInput()
        item.set_editor_property('input_name', name)
        inputs.append(item)
    triplanar.set_editor_property('inputs', inputs)
    triplanar.set_editor_property('code', '''
float3 weights = pow(abs(Normal), 4);
weights /= max(weights.x + weights.y + weights.z, .001);
float3 p = World / 300;
float3 x = Texture2DSample(Diffuse, DiffuseSampler, p.yz).rgb;
float3 y = Texture2DSample(Diffuse, DiffuseSampler, p.xz).rgb;
float3 z = Texture2DSample(Diffuse, DiffuseSampler, p.xy).rgb;
return x * weights.x + y * weights.y + z * weights.z;
''')
    for node, output, pin in [(texture, '', 'Diffuse'), (position, '', 'World'), (normal, '', 'Normal')]:
        LIB.connect_material_expressions(node, output, triplanar, pin)
    LIB.connect_material_property(triplanar, '', u.MaterialProperty.MP_BASE_COLOR)
    for property_name, amount in [(u.MaterialProperty.MP_ROUGHNESS, .92), (u.MaterialProperty.MP_SPECULAR, .15)]:
        scalar = LIB.create_material_expression(material, u.MaterialExpressionConstant, -100, 250)
        scalar.set_editor_property('r', amount)
        LIB.connect_material_property(scalar, '', property_name)
    LIB.recompile_material(material)
    u.EditorAssetLibrary.save_loaded_asset(material, False)
    return material


def light(label, position, color=(1, .72, .4), intensity=950, radius=500):
    actor = spawn(u.PointLight, label, position, folder='Lighting')
    component = actor.point_light_component
    component.set_mobility(u.ComponentMobility.MOVABLE)
    component.set_editor_property('intensity_units', u.LightUnits.LUMENS)
    component.set_intensity(intensity)
    component.set_light_color(u.LinearColor(*color, 1))
    component.set_editor_property('attenuation_radius', radius)
    component.set_editor_property('source_radius', 15)
    return actor


def sign(label, text, position, rotation, size=14, color=(220, 206, 171, 255), folder='Signs', editor_only=False):
    actor = spawn(u.TextRenderActor, label, position, rotation, folder)
    actor.text_render.set_text(text)
    actor.text_render.set_world_size(size)
    actor.text_render.set_text_render_color(u.Color(*color))
    actor.set_editor_property('is_editor_only_actor', editor_only)
    if editor_only:
        actor.set_actor_hidden_in_game(True)
    return actor


def build_shell(concrete, floor, steel, yellow):
    for ix in range(12):
        for iy in range(7):
            box('Floor slab %02d %02d' % (ix, iy), (-1000 + ix * 200, -600 + iy * 200, -17),
                (200, 200, 30), floor)
    for end, width in [(-800, 300), (0, 400), (400, 400), (800, 400), (1200, 400)]:
        # This module's wall follows local X; its inward floor apron stays inside.
        wall = mesh('SM_Tunnel04b', 'Kit right wall %d' % end, (end, 550, 0),
                    (width / 500, 1, 1.4), (0, 180, 0), 'Structure/Kit walls')
        wall.static_mesh_component.set_material(0, concrete)
        wall.static_mesh_component.set_material(1, floor)
        wall.static_mesh_component.set_material(3, concrete)
    box('Back wall', (1210, 0, 250), (35, 1440, 500), concrete)
    for y, size in [(-500, 400), (500, 400)]:
        box('Entry return %d' % y, (-1110, y, 220), (35, size, 440), concrete)
    box('Entry lintel', (-1110, 0, 360), (35, 610, 160), concrete)
    box('Entry hall floor', (-1400, 0, -17), (600, 600, 30), floor)
    for y in [-300, 300]:
        box('Entry hall wall %d' % y, (-1400, y, 180), (600, 30, 360), concrete)
    box('Entry hall roof', (-1400, 0, 350), (650, 650, 30), concrete)
    box('Entry hall closure', (-1700, 0, 180), (30, 620, 360), concrete)
    # Faceted cast-concrete vault keeps both the window and the room interior open.
    for segment in range(12):
        a, b = segment * math.pi / 12, (segment + 1) * math.pi / 12
        ya, za = 730 * math.cos(a), 335 + 260 * math.sin(a)
        yb, zb = 730 * math.cos(b), 335 + 260 * math.sin(b)
        for bay in range(6):
            x = -1000 + bay * 400
            direction = u.MathLibrary.find_look_at_rotation(u.Vector(0, ya, za), u.Vector(0, yb, zb))
            box('Vault concrete %02d %02d' % (bay, segment), (x, (ya + yb) / 2, (za + zb) / 2),
                (math.hypot(yb - ya, zb - za) + 3, 400, 22), concrete,
                (direction.pitch, direction.yaw, 0), 'Structure/Vault')
        for x in [-1050, -650, -250, 150, 550, 950, 1190]:
            bar('Vault rib %d %02d' % (x, segment), (x, ya, za - 8), (x, yb, zb - 8),
                14, 15, steel, 'Structure/Vault ribs')
    for y in [-370, 370]:
        box('Flush guide rail %d' % y, (0, y, .5), (2100, 5, 1), steel, folder='Structure/Wayfinding', collision=False)
    for x in range(-850, 601, 220):
        for y in [-420, 420]:
            box('Worn approach stripe %d %d' % (x, y), (x, y, 1), (90, 10, .4), yellow,
                folder='Structure/Wayfinding', collision=False)


def build_vista(concrete, steel, dark, window_mats):
    distant_concrete = habitat_material()
    # The opaque sill and service roof remain in front of every lower city edge.
    box('Opaque viewing parapet', (0, -710, 81), (2440, 65, 166), concrete, folder='Vista/Occlusion')
    box('Window end return', (1165, -710, 240), (90, 90, 480), concrete, folder='Vista/Occlusion')
    box('Deep projecting window sill', (0, -840, 164), (2240, 320, 24), concrete, folder='Vista/Occlusion')
    box('Adjacent service roof hides city bases', (0, -1240, 135), (3500, 650, 36), steel, folder='Vista/Occlusion')
    box('View lintel', (0, -730, 333), (2300, 105, 70), concrete, folder='Vista/Occlusion')
    for x in [-1090, -550, 0, 550, 1090]:
        fitted('SM_ConcretePillar01a', 'View pier %d' % x, (x, -715, 175), (65, 80, 350), folder='Vista/Frame')
    for x in [-800, -250, 300, 850]:
        mesh('SM_MetalPanel01a', 'Parapet corrugated infill %d' % x, (x, -665, 82),
             (.8, 2.5, .7), (0, 90, 0), 'Vista/Frame')
    for x in [-850, 400]:
        fitted('SM_ElectricalBox04a', 'Roof ventilation housing %d' % x, (x, -1170, 185), (180, 130, 60), folder='Vista/Occlusion')
    for y in [-1020, -1350]:
        for x in [-900, -400, 100, 600]:
            mesh('SM_Pipe04a_500cm', 'Outside service duct %d %d' % (x, y), (x, y, 178), (.96, .3, .3), folder='Vista/Occlusion')
    for layer, y in enumerate([-2450, -4200, -6500]):
        for column in range(11):
            x = (column - 5) * (660 + layer * 80) + (layer % 2) * 220
            floors = RNG.randint(3, 5)
            width = RNG.randint(480, 650)
            for level in range(floors):
                z = 30 + level * 280 + layer * 180
                folder = 'Vista/Habitat layer %d' % layer
                box('Housing shell %d %d %d' % (layer, column, level), (x, y, z + 125),
                    (width, 500, 255), distant_concrete, folder=folder, collision=False)
                box('Housing balcony %d %d %d' % (layer, column, level), (x, y + 300, z + 18),
                    (width + 30, 190, 18), steel, folder=folder, collision=False)
                for offset in [-1, 0, 1]:
                    wx = x + offset * width * .28
                    box('Window recess %d %d %d %d' % (layer, column, level, offset),
                        (wx, y + 253, z + 142), (105, 12, 134), dark, folder=folder, collision=False)
                    if RNG.random() > .18:
                        box('Occupied window %d %d %d %d' % (layer, column, level, offset),
                            (wx, y + 262, z + 142), (84, 3, 113), RNG.choice(window_mats), folder=folder, collision=False)
                    bar('Window mullion', (wx, y + 266, z + 85), (wx, y + 266, z + 201),
                        6, 7, steel, folder)
                bar('Balcony top rail', (x - width / 2, y + 386, z + 105),
                    (x + width / 2, y + 386, z + 105), 6, 6, steel, folder)
                for post in [-1, 0, 1]:
                    bar('Balcony post', (x + post * width / 2, y + 386, z + 20),
                        (x + post * width / 2, y + 386, z + 105), 5, 5, steel, folder)
            if layer == 0 and column % 3 == 0:
                mesh('SM_MetalPanel01a', 'Patched habitation cladding', (x + width * .44, y + 265, 270),
                     (1, .7, 1.4), (0, 90, 0), folder, collision=False)
    for x in [-5500, -2000, 2500, 6000]:
        box('Distant cavern support %d' % x, (x, -7600, 2000), (380, 600, 7000), dark,
            folder='Vista/Cavern', collision=False)
    box('Distant cavern back wall', (0, -9200, 1700), (20000, 350, 7500), dark,
        folder='Vista/Cavern', collision=False)
    box('Distant rock ceiling', (0, -4500, 3500), (20000, 14000, 350), dark,
        folder='Vista/Cavern', collision=False)
    for level in range(5):
        mesh('SM_ElevatorShaft01a_mid', 'Habitat lift shaft %d' % level, (1450, -2100, 180 + level * 215),
             (1.1, 1.1, 1), folder='Vista/Lift', collision=False)
    mesh('SM_Elevator01a', 'Distant working freight lift', (1450, -2000, 170), (1, 1, .8),
         folder='Vista/Lift', collision=False)
    cloths = [simple_material('M_Habitat_Cloth_%d' % i, color, 0, .95, .12)
              for i, color in enumerate([(.23, .19, .13), (.13, .18, .17), (.22, .09, .07)])]
    for index, x in enumerate([-1200, -560, 110, 800, 1450]):
        z = 540 + (index % 2) * 280
        bar('Habitat clothesline', (x - 170, -2070, z), (x + 170, -2070, z), 2, 2, dark, 'Vista/Life')
        for offset in [-105, 0, 105]:
            mesh('/Engine/BasicShapes/Plane', 'Drying laundry', (x + offset, -2070, z - 45),
                 (.65, .95, 1), (90, 0, 0), 'Vista/Life', cloths[(index + offset) % 3], False)


def build_services(steel, dark, amber):
    data = [('Blacksmith', 'BP_BlacksmithNPC', (-630, -555, 90), 90),
            ('Supplier', 'BP_SupplierNPC', (-120, 555, 90), -90),
            ('CoreSpecialist', 'BP_CoreSpecialistNPC', (820, 545, 90), -90)]
    for role, blueprint, position, yaw in data:
        actor = spawn(load('/Game/PADO/NPC/' + blueprint).generated_class(), role + ' service NPC', position,
                      (0, yaw, 0), 'Gameplay/Services')
        table = load('/Game/PADO/NPC/DT_NPCs')
        handle = u.DataTableRowHandle(data_table=table, row_name=u.Name('NPC_' + role))
        actor.set_editor_property('data', handle)
        front_y = position[1] + (130 if position[1] < 0 else -130)
        box(role + ' worktop', (position[0], front_y, 82), (270, 78, 12), steel, folder='Props/Services')
        for dx in [-112, 112]:
            for dy in [-25, 25]:
                box(role + ' table leg', (position[0] + dx, front_y + dy, 38), (9, 9, 76), steel, folder='Props/Services')
        mesh('SM_MetalShelf01a', role + ' supply shelf', (position[0] + 200, position[1], 0),
             (.62, .85, .8), folder='Props/Services')
        mesh('Sm_Toolbox01a', role + ' toolbox', (position[0] - 75, front_y, 91), (1.1, 1.1, 1.1), folder='Props/Services')
        for height in [20, 88, 151]:
            mesh('SM_Case_A', role + ' shelf stock %d' % height, (position[0] + 195, position[1], height),
                 (.65, .65, .65), folder='Props/Services', collision=False)
        sign(role + ' sign', {'Blacksmith': 'WORKSHOP', 'Supplier': 'SUPPLIES', 'CoreSpecialist': 'CORE RESEARCH'}[role],
             (position[0] - 105, position[1], 220), (0, -90 if position[1] > 0 else 90, 0), 18)
        light(role + ' task lamp', (position[0], front_y, 220), (1, .70, .39) if role != 'CoreSpecialist' else (.4, .8, 1), 700, 350)
    for x, y, s in [(-920, -430, .7), (-370, 590, .7), (140, 590, .8), (1080, 560, .8)]:
        mesh('SM_WoodCrate01a', 'Recovered cargo crate', (x, y, 0), (s, s, s), folder='Props/Cargo')
    mesh('SM_Dolly01a', 'Cargo sorting hand truck', (150, -500, 0), (1, 1, 1), (0, 120, 0), 'Props/Cargo')
    mesh('SM_WoodPallet01a', 'Cargo sorting pallet', (240, -520, 9), (.9, .9, 1), folder='Props/Cargo')
    mesh('SM_WoodCrate02a', 'Recovered equipment on pallet', (240, -520, 18), (.62, .62, .62), folder='Props/Cargo')
    for name, x, y, yaw in [('SM_Wrench', -660, -421, 20), ('SM_Screwdriver', -600, -430, 80)]:
        mesh(name, 'Bench tool ' + name, (x, y, 91), (1, 1, 1), (0, yaw, 0), 'Props/Services', collision=False)
    sign('Cargo bay label', 'RETURN / SORT / REPAIR', (-170, -652, 205), (0, 90, 0), 15)


def build_device(steel, dark, teal, amber):
    box('Transit machinery plinth', (875, 0, 18), (570, 540, 36), steel, folder='Transit/Platform')
    for step in range(3):
        box('Transit tread %d' % step, (560 + step * 28, 0, 5 + step * 6), (60, 440, 10 + step * 12), steel,
            folder='Transit/Platform')
    for y, yaw in [(-220, 0), (220, 180)]:
        mesh('SM_CraneSupport01a', 'Reused gantry emitter %d' % y, (910, y + (200 if y > 0 else -200), 36),
             (1.5, .8, .72), (0, yaw, 0), 'Transit/Frame')
        box('Emitter base %d' % y, (910, y, 53), (120, 110, 40), dark, folder='Transit/Frame')
        box('Emitter cyan rail %d' % y, (854, y, 215), (7, 9, 308), teal, folder='Transit/Field', collision=False)
        for height in range(95, 341, 38):
            box('Emitter cooling fin', (890, y, height), (80, 75, 7), steel, folder='Transit/Frame')
        bar('Emitter restraint cable', (905, y, 360), (1150, y * 1.8, 425), 7, 7, dark, 'Transit/Cables')
    box('Gantry crossmember', (910, 0, 412), (75, 530, 32), steel, folder='Transit/Frame')
    box('Top alignment light', (866, 0, 395), (5, 370, 5), teal, folder='Transit/Field', collision=False)
    field = mesh('/Engine/BasicShapes/Plane', 'Coordinate membrane — VFX study', (860, 0, 220),
                 (3.15, 3.5, 1), (90, 0, 0), 'Transit/Field', portal_material(), False)
    field.static_mesh_component.set_editor_property('translucency_sort_priority', 10)
    box('Field dark backing', (1000, 0, 225), (8, 390, 350), dark, folder='Transit/Frame', collision=False)
    mesh('SM_EnergyNode_B', 'Recovered core power housing', (1000, 390, 36), (1.8, 1.8, 2.2), folder='Transit/Power')
    for z in [65, 115, 165]:
        box('Power status strip', (947, 386, z), (4, 66, 5), teal, folder='Transit/Power', collision=False)
    for z in [120, 185]:
        mesh('SM_Pipe03a_4m', 'Core conduit %d' % z, (1010, 200, z), (1, .55, 1), folder='Transit/Power')
    control = spawn(u.PDStationPreparationDoor, 'Dimensional transit controls — E opens preparation',
                    (540, 285, 70), folder='Gameplay/Transit')
    body = control.get_component_by_class(u.StaticMeshComponent)
    body.set_static_mesh(load('/Engine/BasicShapes/Cube'))
    body.set_relative_scale3d(u.Vector(.6, .42, 1.4))
    body.set_material(0, steel)
    prompt = control.get_component_by_class(u.PDNPCPromptComponent)
    prompt.set_editor_property('display_name', u.Text('차원 이동 장치'))
    prompt.set_editor_property('action_text', u.Text('출격 준비'))
    prompt.set_editor_property('name_height', 130)
    prompt.set_editor_property('action_height', 75)
    box('Transit control display', (504, 285, 128), (5, 36, 25), teal, folder='Transit/Controls', collision=False)
    for y in [273, 290, 307]:
        box('Physical control key', (503, y, 99), (7, 7, 7), amber, folder='Transit/Controls', collision=False)
    light('Field bounced cyan', (790, 0, 260), (.18, .75, 1), 1150, 600)
    sign('Transit designation', 'TRANSIT  /  COORDINATE LOCK', (830, -255, 440), (0, 180, 0), 17)


def build_utilities(steel, dark, amber):
    bulb = simple_material('M_Station_WarmBulb', (1, .66, .32), 0, .6, 2)
    for y in [-615, 610]:
        for x in [-1030, -630, -230, 170, 570]:
            for z, radius in [(390, .65), (425, .43)]:
                mesh('SM_Pipe02a_4m', 'Kit utility main', (x, y, z), (radius, 1, radius),
                     (0, -90, 0), 'Props/Utilities')
            fixture = mesh('SM_Light02b', 'Caged wall fixture', (x + 95, y, 295), (1.8, 1.8, 1.8),
                           (0, 180 if y > 0 else 0, 0), 'Props/Lighting', collision=False)
            fixture.static_mesh_component.set_material(1, bulb)
            fixture.static_mesh_component.set_cast_shadow(False)
            light('Warm wall pool', (x + 95, y - (25 if y > 0 else -25), 285), (1, .72, .45), 550, 450)
    for x in [-740, -100, 540, 1050]:
        light('Vault ambient work light', (x, 0, 465), (.78, .87, 1), 2100, 780)
    for x in [-930, -150, 650]:
        fitted('SM_ElectricalBox04a', 'Wall switchgear', (x, 668, 240), (90, 25, 110),
               (0, 180, 0), 'Props/Utilities')
    mesh('SM_FireExtinguisher', 'Fire extinguisher at entry', (-970, 565, 0), (1, 1, 1), folder='Props/Safety')
    sign('Station level identification', 'DEEP STATION  /  C-07', (-1055, -260, 260), (0, 0, 0), 20)


def shooting_lane(concrete, steel, dark, paper):
    # A small isolated side lane sends rounds away from every service position.
    x = -600
    box('Range floor', (x, 1375, -17), (420, 1350, 30), concrete, folder='Range')
    for side in [-1, 1]:
        box('Range side baffle', (x + side * 220, 1390, 170), (30, 1400, 340), concrete, folder='Range')
    box('Range ceiling', (x, 1400, 335), (470, 1450, 30), concrete, folder='Range')
    box('Range backstop', (x, 2090, 160), (460, 60, 330), dark, folder='Range')
    for offset in [-105, 0, 105]:
        box('Target stand', (x + offset, 2025, 78), (9, 9, 156), steel, folder='Range')
        box('Paper target backing', (x + offset, 2010, 148), (62, 9, 95), paper, folder='Range')
        mesh('/Engine/BasicShapes/Cylinder', 'Target scoring circle', (x + offset, 2003, 152),
             (.37, .37, .02), (90, 0, 0), 'Range', dark, False)
    sign('Range entrance label', 'RANGE / OWN EQUIPMENT', (x - 190, 688, 270), (0, -90, 0), 15)
    for y in [1020, 1680]:
        light('Range work light', (x, y, 280), (.86, .88, 1), 1250, 600)


def presentation():
    world = u.get_editor_subsystem(u.UnrealEditorSubsystem).get_editor_world()
    volume = spawn(u.PostProcessVolume, 'Station fixed exposure', (0, 0, 200), folder='Lighting')
    volume.set_editor_property('unbound', True)
    settings = volume.get_editor_property('settings')
    settings.set_editor_property('override_auto_exposure_method', True)
    settings.set_editor_property('auto_exposure_method', u.AutoExposureMethod.AEM_MANUAL)
    settings.set_editor_property('override_auto_exposure_apply_physical_camera_exposure', True)
    settings.set_editor_property('auto_exposure_apply_physical_camera_exposure', False)
    settings.set_editor_property('override_auto_exposure_bias', True)
    settings.set_editor_property('auto_exposure_bias', 0)
    settings.set_editor_property('override_bloom_intensity', True)
    settings.set_editor_property('bloom_intensity', .22)
    volume.set_editor_property('settings', settings)
    fog = spawn(u.ExponentialHeightFog, 'Settlement distance atmosphere', (0, -2500, -900), folder='Lighting')
    fog.component.set_editor_property('fog_density', .012)
    fog.component.set_editor_property('fog_height_falloff', .08)
    fog.component.set_editor_property('start_distance', 1250)
    fog.component.set_editor_property('fog_inscattering_luminance', u.LinearColor(.025, .045, .065, 1))
    sky = spawn(u.SkyLight, 'Cavern ambient bounce', (0, -2500, 1500), folder='Lighting')
    sky_component = sky.get_component_by_class(u.SkyLightComponent)
    sky_component.set_mobility(u.ComponentMobility.MOVABLE)
    sky_component.set_editor_property('source_type', u.SkyLightSourceType.SLS_SPECIFIED_CUBEMAP)
    sky_component.set_editor_property('cubemap', load('/Engine/EngineResources/GrayLightTextureCube'))
    sky_component.set_intensity(.8)
    sky_component.set_light_color(u.LinearColor(.4, .55, .75, 1))
    for index, (x, y) in enumerate([(-880, -120), (-880, 120), (-1050, -120), (-1050, 120)]):
        spawn(u.PlayerStart, 'Four-player arrival %d' % (index + 1), (x, y, 100), folder='Gameplay/Starts')
    camera = spawn(u.CameraActor, 'Review camera — station arrival', (-950, 420, 220), (-2, -25, 0), 'Review/Cameras')
    camera.camera_component.set_field_of_view(82)
    for label, location, rotation in [
        ('Review camera — city occlusion', (-180, -350, 225), (2, -90, 0)),
        ('Review camera — transit', (260, -70, 205), (-2, 7, 0)),
        ('Review camera — range', (-560, 835, 185), (-2, 90, 0)),
    ]:
        actor = spawn(u.CameraActor, label, location, rotation, 'Review/Cameras')
        actor.camera_component.set_field_of_view(80)
    if not COMMANDLET:
        u.get_editor_subsystem(u.UnrealEditorSubsystem).set_level_viewport_camera_info(
            u.Vector(-950, 420, 220), u.Rotator(pitch=-2, yaw=-25, roll=0))
    return world


def main():
    if not COMMANDLET:
        assert not u.get_editor_subsystem(u.LevelEditorSubsystem).is_in_play_in_editor()
    u.EditorAssetLibrary.make_directory(FOLDER)
    u.EditorAssetLibrary.make_directory(FOLDER + '/Materials')
    # Rebuilding the isolated map is repeatable and does not touch another level.
    if u.EditorAssetLibrary.does_asset_exist(MAP):
        world = u.EditorLoadingAndSavingUtils.load_map(MAP)
        assert world
        for actor in list(SUBSYSTEM.get_all_level_actors()):
            if 'DeepStation' in [str(tag) for tag in actor.tags]:
                SUBSYSTEM.destroy_actor(actor)
    else:
        assert u.EditorLoadingAndSavingUtils.new_blank_map(False)
    steel = simple_material('M_Station_BlueSteel', (.055, .105, .14), .7, .42)
    dark = simple_material('M_Station_DarkMachinery', (.018, .025, .031), .55, .68)
    amber = simple_material('M_Station_Amber', (.62, .26, .035), .15, .55, .4)
    teal = simple_material('M_Station_CoreLight', (.025, .57, .72), .2, .3, 3)
    yellow = simple_material('M_Station_SafetyPaint', (.42, .29, .045), .1, .85)
    paper = simple_material('M_Station_TargetPaper', (.4, .36, .26), 0, .9)
    windows = [simple_material('M_Habitat_Window_%d' % i, c, 0, .75, glow)
               for i, (c, glow) in enumerate([((.85, .42, .16), 2), ((.55, .35, .17), 1.1), ((.48, .59, .62), 1)])]
    concrete = architectural_material()
    floor = load('MI_Env_ConcreteFloor02a')
    build_shell(concrete, floor, steel, yellow)
    build_vista(concrete, steel, dark, windows)
    build_services(steel, dark, amber)
    build_device(steel, dark, teal, amber)
    build_utilities(steel, dark, amber)
    shooting_lane(concrete, steel, dark, paper)
    world = presentation()
    world.get_world_settings().set_editor_property('default_game_mode', load('/Game/PADO/Core/BP_PDStationGameMode').generated_class())
    gaps = [
        ('Transit field', (1020, -250, 240), 'REVIEW 01 / Transit membrane is a VFX study. Refine core machinery and destination treatment.'),
        ('Habitat facades', (-100, -650, 245), 'REVIEW 02 / Background housing is modular scenic geometry. Add inhabited facade and laundry assets.'),
        ('Range targets', (-560, 1940, 230), 'REVIEW 03 / Paper targets are visual stand-ins. Connect combat target actors for damage testing.'),
        ('NPC bodies', (-120, 555, 225), 'REVIEW 04 / All three service NPCs currently use the common mannequin. Supply character meshes and idle poses.'),
    ]
    for label, position, note in gaps:
        sign('ASSET REVIEW — ' + label, note, position, (0, 180, 0), 11,
             (255, 165, 45, 255), 'Review/Asset gaps', True)
    assert u.EditorLoadingAndSavingUtils.save_map(world, MAP)
    report = {'map': MAP, 'actor_count': len(CREATED), 'seed': 1105,
              'playable_bounds_cm': [-1100, 1200, -650, 700],
              'npc_roles': ['Blacksmith', 'Supplier', 'CoreSpecialist'],
              'arrival_points': 4, 'preparation_controls': 1,
              'asset_reviews': [item[2] for item in gaps],
              'source_asset_paths': sorted(LOADED),
              'cameras': [{'label': a.get_actor_label(), 'location': str(a.get_actor_location()),
                           'rotation': str(a.get_actor_rotation())}
                          for a in CREATED if isinstance(a, u.CameraActor)]}
    (OUT / 'build_report.json').write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding='utf-8')
    print('DEEP_STATION_SAVED', MAP, len(CREATED))


if __name__ == '__main__':
    main()
