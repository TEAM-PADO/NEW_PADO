"""Build the station relay and export grounded, editable industrial hardware."""
import bpy
import math
import json
from pathlib import Path
from mathutils import Vector

OUT = Path(__file__).resolve().parent
OUT.mkdir(parents=True, exist_ok=True)
bpy.ops.object.select_all(action='SELECT')
bpy.ops.object.delete(use_global=False)
scene = bpy.context.scene
scene.unit_settings.system = 'METRIC'
scene.unit_settings.scale_length = 1
scene.render.engine = 'CYCLES'
scene.cycles.samples = 24
scene.cycles.use_denoising = True
scene.render.resolution_x = 1200
scene.render.resolution_y = 1000
scene.render.resolution_percentage = 100
scene.world.color = (.08, .08, .08)
MESHES = []


def material(name, color, metal, roughness, emission=0):
    mat = bpy.data.materials.new(name)
    mat.use_nodes = True
    bsdf = mat.node_tree.nodes.get('Principled BSDF')
    bsdf.inputs['Base Color'].default_value = (*color, 1)
    bsdf.inputs['Metallic'].default_value = metal
    bsdf.inputs['Roughness'].default_value = roughness
    if emission:
        bsdf.inputs['Emission Color'].default_value = (*color, 1)
        bsdf.inputs['Emission Strength'].default_value = emission
    return mat


PAINT = material('Relay_PaintedSteel', (.065, .105, .12), .7, .47)
STEEL = material('Relay_BrushedSteel', (.32, .35, .36), .92, .32)
DARK = material('Relay_DarkSteel', (.035, .044, .048), .85, .52)
COPPER = material('Relay_Copper', (.36, .135, .055), .93, .31)
RUBBER = material('Relay_Rubber', (.012, .016, .018), .03, .76)
CERAMIC = material('Relay_Ceramic', (.53, .55, .51), .08, .48)
YELLOW = material('Relay_SafetyPaint', (.52, .32, .045), .25, .58)
LED = material('Relay_StatusLight', (.12, .55, .42), .05, .32, .6)
SCREEN = material('Relay_Display', (.035, .11, .13), .2, .27, .25)
RED = material('Relay_StopButton', (.35, .035, .025), .1, .4)
WOOD = material('Bench_Wood', (.23, .16, .09), 0, .78)


def finish(obj, name, mat, group='Relay', bevel=.008):
    obj.name = name
    obj['bas_role'] = group
    obj['assembly'] = group
    obj.data.materials.append(mat)
    if bevel:
        modifier = obj.modifiers.new('Manufactured edge radius', 'BEVEL')
        modifier.width = bevel
        modifier.segments = 3
        modifier.harden_normals = True
        normal = obj.modifiers.new('Weighted corner normals', 'WEIGHTED_NORMAL')
        normal.keep_sharp = True
    MESHES.append(obj)
    return obj


def box(name, center, size, mat=PAINT, bevel=.008, rotation=(0, 0, 0), group='Relay'):
    bpy.ops.mesh.primitive_cube_add(size=1, location=center)
    obj = bpy.context.object
    obj.scale = size
    bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)
    obj.rotation_euler = rotation
    return finish(obj, name, mat, group, min(bevel, min(size) * .2))


def cylinder(name, center, radius, length, mat=STEEL, axis=(0, 0, 1), vertices=48, group='Relay', bevel=.002):
    bpy.ops.mesh.primitive_cylinder_add(vertices=vertices, radius=radius, depth=length, location=center)
    obj = bpy.context.object
    obj.rotation_mode = 'QUATERNION'
    obj.rotation_quaternion = Vector((0, 0, 1)).rotation_difference(Vector(axis))
    for polygon in obj.data.polygons:
        polygon.use_smooth = len(polygon.vertices) == 4
    return finish(obj, name, mat, group, bevel)


def rod(name, start, end, radius, mat=STEEL, group='Relay'):
    a, b = Vector(start), Vector(end)
    return cylinder(name, (a + b) / 2, radius, (b - a).length, mat, (b - a).normalized(), group=group)


def cable(name, points, radius=.025, mat=RUBBER, group='Relay'):
    bpy.ops.object.select_all(action='DESELECT')
    curve = bpy.data.curves.new(name, 'CURVE')
    curve.dimensions = '3D'
    curve.resolution_u = 16
    curve.bevel_depth = radius
    curve.bevel_resolution = 3
    curve.use_fill_caps = True
    spline = curve.splines.new('BEZIER')
    spline.bezier_points.add(len(points) - 1)
    for point, position in zip(spline.bezier_points, points):
        point.co = position
        point.handle_left_type = 'AUTO'
        point.handle_right_type = 'AUTO'
    obj = bpy.data.objects.new(name, curve)
    bpy.context.collection.objects.link(obj)
    bpy.context.view_layer.objects.active = obj
    obj.select_set(True)
    bpy.ops.object.convert(target='MESH')
    obj = bpy.context.object
    obj.select_set(False)
    return finish(obj, name, mat, group, 0)


def bolt(name, center, axis=(0, -1, 0), radius=.012, group='Relay'):
    axis = Vector(axis)
    cylinder(name + ' washer', Vector(center) - axis * .004, radius * 1.35, .005, STEEL, axis, 24, group, .001)
    return cylinder(name + ' hex head', center, radius, .012, STEEL, axis, 6, group, .001)


def torus(name, center, radius, wire, mat=COPPER, axis=(1, 0, 0)):
    bpy.ops.mesh.primitive_torus_add(major_segments=64, minor_segments=10,
                                   major_radius=radius, minor_radius=wire, location=center)
    obj = bpy.context.object
    obj.rotation_mode = 'QUATERNION'
    obj.rotation_quaternion = Vector((0, 0, 1)).rotation_difference(Vector(axis))
    for polygon in obj.data.polygons:
        polygon.use_smooth = True
    return finish(obj, name, mat, bevel=0)


def beam(name, center, height, width=.26, depth=.42):
    t = .018
    outline = [(-width/2, -depth/2), (width/2, -depth/2), (width/2, -depth/2+t),
               (t/2, -depth/2+t), (t/2, depth/2-t), (width/2, depth/2-t),
               (width/2, depth/2), (-width/2, depth/2), (-width/2, depth/2-t),
               (-t/2, depth/2-t), (-t/2, -depth/2+t), (-width/2, -depth/2+t)]
    vertices = [(x+center[0], y+center[1], z+center[2])
                for z in [-height/2, height/2] for x, y in outline]
    count = len(outline)
    faces = [tuple(reversed(range(count))), tuple(range(count, count*2))]
    faces += [(i, (i+1)%count, (i+1)%count+count, i+count) for i in range(count)]
    data = bpy.data.meshes.new(name)
    data.from_pydata(vertices, [], faces)
    data.update()
    obj = bpy.data.objects.new(name, data)
    bpy.context.collection.objects.link(obj)
    return finish(obj, name, PAINT, bevel=.004)


for side in [-1, 1]:
    x = side * 1.97
    prefix = 'Left' if side < 0 else 'Right'
    box(prefix + ' bolted skid', (x, .08, .11), (1.05, 1.5, .22), DARK, .025)
    box(prefix + ' load spreader', (x, .08, .24), (.72, .92, .08), STEEL, .012)
    beam(prefix + ' structural upright', (x, .22, 2.25), 4.0)
    for dx in [-.38, .38]:
        for y in [-.48, .62]:
            bolt(prefix + ' foundation anchor', (x+dx, y, .235), (0, 0, 1), .025)
    for tier, z in enumerate([1.03, 2.12, 3.21]):
        box(prefix + ' service housing %d' % tier, (x, -.02, z), (.58, .72, .98), PAINT, .045)
        box(prefix + ' panel gasket %d' % tier, (x, -.393, z), (.45, .025, .79), RUBBER, .018)
        box(prefix + ' removable cover %d' % tier, (x, -.414, z), (.415, .022, .75), PAINT, .012)
        for dx in [-.165, .165]:
            for dz in [-.31, .31]:
                bolt(prefix + ' captive panel fastener', (x+dx, -.434, z+dz), radius=.009)
        cable(prefix + ' panel handle', [(x-.08,-.44,z+.05),(x-.08,-.49,z+.05),
                                        (x+.08,-.49,z+.05),(x+.08,-.44,z+.05)], .009, STEEL)
        for slot in range(6):
            box(prefix + ' upper ventilation slot', (x, -.433, z+.20+slot*.018), (.21, .009, .006), DARK, .001)
        inner = side * 1.65
        cylinder(prefix + ' magnet backing flange', (inner, -.02, z), .29, .035, STEEL, (1,0,0))
        cylinder(prefix + ' ceramic isolator', (side*1.58, -.02, z), .105, .28, CERAMIC, (1,0,0))
        for winding in range(9):
            torus(prefix + ' copper winding', (side*(1.46+winding*.021), -.02, z), .205, .008)
        cylinder(prefix + ' pole flange', (side*1.45, -.02, z), .257, .028, DARK, (1,0,0))
        cylinder(prefix + ' field pole', (side*1.425, -.02, z), .118, .047, STEEL, (1,0,0))
        for angle in [45, 135, 225, 315]:
            theta = math.radians(angle)
            bolt(prefix + ' flange stud', (side*1.425, -.02+.225*math.cos(theta), z+.225*math.sin(theta)),
                 (-side,0,0), .012)
        box(prefix + ' status bezel', (x+.11, -.435, z-.21), (.046,.018,.026), DARK, .004)
        box(prefix + ' status lens', (x+.11, -.449, z-.21), (.026,.009,.012), LED, .003)
        cable(prefix + ' coolant service loop', [(x+side*.23,.26,z+.21),(x+side*.40,.38,z+.22),
                                               (x+side*.4,.42,z-.24),(x+side*.23,.26,z-.25)], .016)
    box(prefix + ' lower access chassis', (x, .12, .50), (.65,.83,.38), PAINT, .028)
    for dx in [-.22,.22]:
        bolt(prefix + ' lower chassis fixing', (x+dx,-.312,.5), radius=.016)
    rod(prefix + ' load brace', (x,.22,3.55), (x-side*.52,.22,4.13), .047, STEEL)
    cable(prefix + ' heavy rear harness', [(x,.55,.4),(x+side*.28,.72,.9),
                                         (x+side*.31,.7,3.5),(x,.5,4.22)], .037)
    for z in [.8,1.7,2.6,3.5]:
        box(prefix + ' harness clamp', (x+side*.30,.7,z), (.095,.09,.045), STEEL, .008)

box('Upper structural bridge', (0,.20,4.25), (4.45,.62,.36), PAINT, .035)
box('Bridge front gasket', (0,-.123,4.25), (3.45,.023,.22), RUBBER, .014)
box('Bridge removable electronics cover', (0,-.14,4.25), (3.36,.026,.17), DARK, .012)
for x in [-1.5,-.75,0,.75,1.5]:
    bolt('Bridge cover bolt', (x,-.165,4.25), radius=.012)
for x in [-1.95,1.95]:
    box('Bridge end reinforcement', (x,.2,4.24), (.50,.69,.45), DARK, .025)
    for dx in [-.17,.17]:
        bolt('Upper flange fastening', (x+dx,-.157,4.22), radius=.023)
for x in [-1.85,1.85]:
    rod('Cable tray support', (x,.24,4.40),(x,.24,4.62),.025,STEEL)
box('Overhead cable tray', (0,.28,4.62),(3.9,.44,.055),DARK,.012)
for index in range(16):
    box('Cable tray rung',(-1.8+index*.24,.28,4.66),(.03,.48,.03),STEEL,.004)
for offset in [-.10,0,.10]:
    cable('Overhead braided service line',[(-1.97,.28+offset,4.5),(-1.2,.28+offset,4.69),
                                         (1.2,.28+offset,4.69),(1.97,.28+offset,4.5)],.021)
box('Lower cross tie',(0,.39,.12),(3.5,.20,.16),DARK,.015)
for side in [-1,1]:
    box('Walkway perimeter stringer',(0,side*.60,.12),(3.4,.08,.14),STEEL,.008)
for index in range(29):
    box('Walkway grating slat',(-1.60+index*.115,0,.145),(.024,1.13,.075),DARK,.003)

box('Power cabinet plinth',(2.95,.40,.11),(.95,1.10,.22),DARK,.025)
box('Power cabinet body',(2.95,.40,1.13),(.88,.97,1.86),PAINT,.035)
box('Power cabinet seal',(2.95,-.102,1.13),(.75,.025,1.67),RUBBER,.014)
box('Power cabinet hinged door',(2.95,-.124,1.13),(.70,.023,1.61),PAINT,.018)
for z in [.4,1.77]:
    cylinder('Cabinet hinge',(2.52,-.12,z),.026,.14,STEEL)
box('Cabinet latch',(3.22,-.154,1.22),(.045,.032,.18),STEEL,.008)
for z in [1.55+i*.045 for i in range(8)]:
    box('Cabinet cooling louvre',(2.91,-.147,z),(.41,.025,.018),DARK,.004,rotation=(.15,0,0))
for x in [2.70,2.90,3.10]:
    cylinder('Cabinet status lamp',(x,-.157,.73),.018,.011,LED,(0,-1,0))
cable('Grounded power umbilical',[(2.53,.65,.4),(2.36,.84,.26),(2.2,.84,.31),(2.1,.55,.60)],.045)
for x in [2.35,2.65]:
    bolt('Cable bridge anchor',(x,.84,.25),(0,0,1),.018)

# A separate console uses its own origin and export, so its native interaction
# collider can be placed independently in Unreal.
box('Console weighted foot',(0,0,.035),(.62,.53,.07),DARK,.02,group='Console')
box('Console pedestal',(0,.04,.50),(.16,.20,.94),PAINT,.025,group='Console')
box('Console fascia',(0,-.04,1.08),(.62,.43,.34),PAINT,.035,rotation=(math.radians(12),0,0),group='Console')
box('Console screen bezel',(-.06,-.265,1.15),(.37,.023,.19),RUBBER,.012,group='Console')
box('Console display glass',(-.06,-.280,1.15),(.33,.008,.15),SCREEN,.008,group='Console')
box('Console key mounting rail',(-.05,-.238,.99),(.37,.035,.078),DARK,.008,group='Console')
for x in [-.17,-.05,.07]:
    cylinder('Console tactile key',(x,-.275,.99),.022,.018,DARK,(0,-1,0),32,'Console')
cylinder('Console emergency stop',( .22,-.278,1.08),.044,.035,YELLOW,(0,-1,0),32,'Console')
cylinder('Console stop stem',( .22,-.285,1.08),.015,.04,DARK,(0,-1,0),32,'Console')
cylinder('Console stop mushroom',( .22,-.300,1.08),.031,.025,RED,(0,-1,0),32,'Console')
for x in [-.21,.21]:
    for y in [-.16,.16]:
        bolt('Console floor anchor',(x,y,.077),(0,0,1),.016,'Console')
cable('Console conduit',[(0,.14,.1),(0,.18,.4),(0,.18,.85),(0,.10,1.0)],.019,group='Console')

# Physical workstation with thin steel framing, a wood working surface and drawers.
box('Workbench wood top',(0,0,.84),(2.60,.82,.045),WOOD,.008,group='Workbench')
for y in [-.38,.38]:
    box('Workbench longitudinal rail',(0,y,.785),(2.48,.04,.055),DARK,.005,group='Workbench')
for x in [-1.19,1.19]:
    box('Workbench end rail',(x,0,.785),(.04,.76,.055),DARK,.005,group='Workbench')
    for y in [-.33,.33]:
        box('Workbench square tube leg',(x,y,.39),(.045,.045,.76),PAINT,.005,group='Workbench')
        box('Workbench foot plate',(x,y,.014),(.12,.12,.028),DARK,.005,group='Workbench')
        bolt('Workbench floor anchor',(x+.035,y,.036),(0,0,1),.010,'Workbench')
box('Workbench lower shelf',(-.35,0,.20),(1.55,.66,.028),WOOD,.005,group='Workbench')
for y in [-.31,.31]:
    box('Shelf supporting rail',(-.35,y,.17),(1.66,.035,.035),PAINT,.004,group='Workbench')
box('Workbench drawer cabinet',(.76,0,.45),(.69,.68,.66),PAINT,.014,group='Workbench')
for index in range(3):
    z=.24+index*.20
    box('Drawer front',(.76,-.352,z),(.63,.025,.18),DARK,.009,group='Workbench')
    cable('Drawer pull',[(.62,-.371,z),(.62,-.414,z),(.90,-.414,z),(.90,-.371,z)],.009,STEEL,'Workbench')

# Apply geometry refinements and UVs in the durable source before exports.
for obj in MESHES:
    bpy.context.view_layer.objects.active = obj
    obj.select_set(True)
    for modifier in list(obj.modifiers):
        bpy.ops.object.modifier_apply(modifier=modifier.name)
    bpy.ops.object.mode_set(mode='EDIT')
    bpy.ops.mesh.select_all(action='SELECT')
    bpy.ops.uv.cube_project(cube_size=.5)
    bpy.ops.object.mode_set(mode='OBJECT')
    obj.select_set(False)

for group, filename in [('Relay','SM_TransitRelay'),('Console','SM_TransitConsole'),('Workbench','SM_ServiceWorkbench')]:
    bpy.ops.object.select_all(action='DESELECT')
    for obj in MESHES:
        obj.select_set(obj.get('assembly') == group)
    bpy.ops.export_scene.fbx(filepath=str(OUT/(filename+'.fbx')),use_selection=True,
        object_types={'MESH'},apply_unit_scale=True,apply_scale_options='FBX_SCALE_UNITS',
        axis_forward='-Y',axis_up='Z',mesh_smooth_type='FACE',use_tspace=True,add_leaf_bones=False)

# Move the preview console beside the relay only after standalone exports.
for obj in MESHES:
    if obj.get('assembly') == 'Console':
        obj.location += Vector((-2.8,-1.2,0))
    if obj.get('assembly') == 'Workbench':
        obj.location += Vector((-2.8,-3.0,0))
bpy.ops.object.select_all(action='DESELECT')
for obj in MESHES:
    obj.select_set(True)
bpy.ops.export_scene.gltf(filepath=str(OUT/'transit_relay.glb'),use_selection=True,
                          export_format='GLB',export_apply=True)
scene.world.use_nodes = True
scene.world.node_tree.nodes['Background'].inputs['Color'].default_value = (.16,.19,.23,1)
scene.world.node_tree.nodes['Background'].inputs['Strength'].default_value = .4
for name, location, energy, color, size in [
    ('Large soft key',(-4,-5,7),1400,(.83,.9,1),5),
    ('Warm equipment fill',(5,-2,4),900,(1,.79,.57),4),
    ('Rear separation',(1,4,6),1600,(.62,.78,1),3),
]:
    data=bpy.data.lights.new(name,'AREA');data.energy=energy;data.color=color;data.shape='DISK';data.size=size
    obj=bpy.data.objects.new(name,data);bpy.context.collection.objects.link(obj);obj.location=location
    obj.rotation_euler=(Vector((0,0,2))-obj.location).to_track_quat('-Z','Y').to_euler()
camera_data=bpy.data.cameras.new('Relay review camera')
camera=bpy.data.objects.new('Relay review camera',camera_data);bpy.context.collection.objects.link(camera)
camera.location=(7,-10,6);camera.rotation_euler=(Vector((.1,0,2.1))-camera.location).to_track_quat('-Z','Y').to_euler()
camera_data.type='PERSP';camera_data.lens=47;scene.camera=camera
scene.view_settings.view_transform='AgX'
bpy.ops.wm.save_as_mainfile(filepath=str(OUT/'transit_relay.blend'))
scene.render.filepath=str(OUT/'relay_authored_preview.png')
bpy.ops.render.render(write_still=True)
for obj in MESHES:
    obj.data.calc_loop_triangles()
metrics={'objects':len(MESHES),'triangles':sum(len(o.data.loop_triangles) for o in MESHES),
         'blender':bpy.app.version_string,'outputs':['SM_TransitRelay.fbx','SM_TransitConsole.fbx','SM_ServiceWorkbench.fbx','transit_relay.glb']}
(OUT/'build_summary.json').write_text(json.dumps(metrics,indent=2),encoding='utf-8')
print('TRANSIT_RELAY_READY',len(MESHES))
