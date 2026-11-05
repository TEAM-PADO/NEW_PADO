"""Create physically detailed viewing-gallery and inhabited-facade modules."""
import bpy
import math
import json
from pathlib import Path
from mathutils import Vector

OUT = Path(__file__).resolve().parent
bpy.ops.object.select_all(action='SELECT')
bpy.ops.object.delete(use_global=False)
SCENE = bpy.context.scene
SCENE.unit_settings.system = 'METRIC'
SCENE.unit_settings.scale_length = 1
SCENE.render.engine = 'CYCLES'
SCENE.cycles.samples = 24
SCENE.cycles.use_denoising = True
SCENE.render.resolution_x = 1200
SCENE.render.resolution_y = 900
SCENE.render.resolution_percentage = 100
PARTS = []
GROUPS = {}
CURRENT = ''


def mat(name, color, metallic=0, roughness=.65, glow=0, alpha=1):
    material = bpy.data.materials.new(name)
    material.use_nodes = True
    shader = material.node_tree.nodes.get('Principled BSDF')
    shader.inputs['Base Color'].default_value = (*color, 1)
    shader.inputs['Metallic'].default_value = metallic
    shader.inputs['Roughness'].default_value = roughness
    shader.inputs['Alpha'].default_value = alpha
    shader.inputs['Emission Color'].default_value = (*color, 1)
    shader.inputs['Emission Strength'].default_value = glow
    return material


PAINT = mat('Vista_PaintedSteel', (.065,.08,.075), .75, .55)
METAL = mat('Vista_GalvanizedSteel', (.28,.30,.29), .9, .38)
CONCRETE = mat('Vista_CastConcrete', (.29,.29,.26), 0, .88)
DARK = mat('Vista_RubberAndGaskets', (.018,.022,.021), .05, .82)
OLD = mat('Vista_OldPaint', (.24,.22,.17), .25, .76)
CLOTH = mat('Vista_CurtainLinen', (.32,.29,.22), 0, .96)
LAUNDRY = mat('Vista_Laundry', (.09,.14,.17), 0, .96)
WARM = mat('Vista_WindowWarm', (.65,.36,.13), 0, .72, 1.4)
COOL = mat('Vista_WindowCool', (.28,.39,.44), 0, .72, .65)
BULB = mat('Vista_WorkLight', (.75,.55,.33), 0, .4, 2)
GLASS = mat('Vista_Glass', (.07,.09,.10), .05, .19, 0, .18)


def assembly(name):
    global CURRENT
    CURRENT = name
    GROUPS[name] = []


def finish(obj, name, material, bevel=.006):
    obj.name = name
    obj['assembly'] = CURRENT
    obj['bas_role'] = CURRENT
    obj.data.materials.append(material)
    if bevel:
        modifier = obj.modifiers.new('Manufactured edge radius', 'BEVEL')
        modifier.width = bevel
        modifier.segments = 3
        modifier.harden_normals = True
        weighted = obj.modifiers.new('Weighted normals', 'WEIGHTED_NORMAL')
        weighted.keep_sharp = True
    GROUPS[CURRENT].append(obj)
    PARTS.append(obj)
    return obj


def box(name, location, size, material=PAINT, bevel=.006, rotation=(0,0,0)):
    bpy.ops.mesh.primitive_cube_add(size=1, location=location)
    obj = bpy.context.object
    obj.scale = size
    bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)
    obj.rotation_euler = rotation
    return finish(obj, name, material, min(bevel, min(size)*.2))


def cylinder(name, location, radius, length, material=METAL, axis=(0,0,1), sides=32, bevel=.002):
    bpy.ops.mesh.primitive_cylinder_add(vertices=sides, radius=radius, depth=length, location=location)
    obj = bpy.context.object
    obj.rotation_mode = 'QUATERNION'
    obj.rotation_quaternion = Vector((0,0,1)).rotation_difference(Vector(axis))
    for polygon in obj.data.polygons:
        polygon.use_smooth = len(polygon.vertices) == 4
    return finish(obj, name, material, bevel)


def rod(name, a, b, radius, material=METAL):
    a, b = Vector(a), Vector(b)
    return cylinder(name, (a+b)/2, radius, (b-a).length, material, (b-a).normalized(), 24)


def bolt(name, center, radius=.011, axis=(0,-1,0)):
    axis = Vector(axis)
    cylinder(name+' washer',Vector(center)-axis*.004,radius*1.38,.004,METAL,axis,24,.0008)
    cylinder(name+' hex',center,radius,.012,METAL,axis,6,.001)


def tube(name, points, radius=.012, material=PAINT):
    bpy.ops.object.select_all(action='DESELECT')
    data = bpy.data.curves.new(name,'CURVE')
    data.dimensions = '3D'
    data.resolution_u = 12
    data.bevel_depth = radius
    data.bevel_resolution = 3
    data.use_fill_caps = True
    spline = data.splines.new('BEZIER')
    spline.bezier_points.add(len(points)-1)
    for point, position in zip(spline.bezier_points,points):
        point.co = position
        point.handle_left_type = 'AUTO'
        point.handle_right_type = 'AUTO'
    obj = bpy.data.objects.new(name,data)
    bpy.context.collection.objects.link(obj)
    bpy.context.view_layer.objects.active = obj
    obj.select_set(True)
    bpy.ops.object.convert(target='MESH')
    return finish(bpy.context.object,name,material,0)


def gusset(name, x):
    vertices=[]
    for offset in [-.006,.006]:
        vertices += [(x+offset,-.47,-.075),(x+offset,.28,-.075),(x+offset,.28,-.38)]
    data=bpy.data.meshes.new(name)
    data.from_pydata(vertices,[],[(0,2,1),(3,4,5),(0,1,4,3),(1,2,5,4),(2,0,3,5)])
    data.update()
    obj=bpy.data.objects.new(name,data)
    bpy.context.collection.objects.link(obj)
    finish(obj,name,PAINT,.003)


assembly('SM_VistaWindowBay')
for side in [-1,1]:
    x=side*2.40
    box('Rolled steel jamb',(x,.29,1.23),(.13,.72,2.55),PAINT,.012)
    box('Jamb front fastening flange',(x,-.105,1.23),(.23,.035,2.55),PAINT,.006)
    box('Return weather seal',(x-side*.087,.02,1.23),(.016,.065,2.32),DARK,.003)
    for z in [.15,.70,1.25,1.80,2.32]:
        bolt('Jamb concrete fixing',(x,-.131,z),.014)
    tube('Surface conduit',[(x+side*.04,.06,.2),(x+side*.04,.06,2.18),
                            (x+side*.04,.14,2.30),(x-side*.18,.20,2.37)],.013,METAL)
    for z in [.4,1.2,2.0]:
        box('Conduit saddle',(x+side*.04,.08,z),(.065,.025,.035),METAL,.003)
box('Recessed steel head',(0,.29,2.48),(4.93,.75,.17),PAINT,.012)
box('Head fastening flange',(0,-.105,2.50),(4.93,.035,.23),PAINT,.006)
box('Deep sill cap',(0,.13,-.015),(4.94,1.28,.095),PAINT,.012)
box('Sill drip edge',(0,-.50,-.06),(4.94,.035,.105),METAL,.004)
box('Head shadow reveal',(0,.10,2.36),(4.65,.075,.035),DARK,.003)
for x in [-2.18,-1.10,0,1.10,2.18]:
    bolt('Head anchor',(x,-.131,2.50),.014)
    bolt('Sill cover screw',(x,-.14,.04),.009,(0,0,1))
for x in [-1.8,0,1.8]:
    gusset('Welded sill corbel',x)
    box('Corbel attachment plate',(x,.29,-.23),(.11,.025,.34),PAINT,.005)
    for z in [-.34,-.13]:
        bolt('Corbel fixing',(x,.269,z),.012)
for x in [-1.20,1.20]:
    box('Linear light housing',(x,.01,2.35),(1.65,.19,.075),PAINT,.014)
    box('Linear diffuser',(x,-.012,2.307),(1.54,.125,.018),BULB,.008)
    for dx in [-.73,.73]:
        box('Lamp retaining clip',(x+dx,-.02,2.31),(.025,.17,.025),METAL,.003)


def curtain(name, left, right, z0, z1, y=.12, material=CLOTH):
    vertices=[]
    steps=20
    for z in [z0,z1]:
        for i in range(steps+1):
            x=left+(right-left)*i/steps
            vertices.append((x,y+math.sin(i*math.pi*.6)*.025,z))
    faces=[(i,i+1,i+steps+2,i+steps+1) for i in range(steps)]
    mesh=bpy.data.meshes.new(name)
    mesh.from_pydata(vertices,[],faces)
    mesh.update()
    obj=bpy.data.objects.new(name,mesh)
    bpy.context.collection.objects.link(obj)
    obj=finish(obj,name,material,0)
    solid=obj.modifiers.new('Fabric thickness','SOLIDIFY')
    solid.thickness=.002
    for face in mesh.polygons:
        face.use_smooth=True


def habitat(index):
    assembly('SM_HabitatFacade_'+chr(65+index))
    for name,loc,size in [
        ('Left wall',(-1.55,.08,1.4),(.5,.20,2.8)),
        ('Under window',(-.6,.08,.46),(1.4,.20,.92)),
        ('Window header',(-.6,.08,2.55),(1.4,.20,.5)),
        ('Door pier',(.4,.08,1.4),(.6,.20,2.8)),
        ('Outer return',(1.68,.08,1.4),(.25,.20,2.8)),
        ('Door header',(1.13,.08,2.46),(.85,.20,.69))]:
        box(name,loc,size,CONCRETE,.012)
    window_material=WARM if index!=1 else COOL
    box('Recessed room illumination',(-.6,.29,1.61),(1.36,.018,1.31),window_material,.005)
    curtain('Left curtain',-1.25,-.89 if index!=2 else -.65,.97,2.23)
    curtain('Right curtain',-.12,.04,.97,2.23)
    box('Recessed glass',(-.6,.015,1.61),(1.31,.012,1.24),GLASS,.004)
    for x in [-1.30,.10]:
        box('Window side frame',(x,-.044,1.61),(.055,.09,1.41),PAINT,.005)
    for z in [.92,2.30]:
        box('Window horizontal frame',(-.6,-.044,z),(1.45,.09,.055),PAINT,.005)
    box('Window mullion',(-.6,-.052,1.61),(.038,.11,1.35),METAL,.004)
    box('Window drip sill',(-.6,-.12,.90),(1.52,.32,.06),METAL,.008)
    for z in [2.14,2.20]:
        box('Half-raised blind',(-.6,.065,z),(1.30,.026,.028),OLD,.003)
    box('Residential door',(1.13,-.02,1.05),(.84,.10,2.10),OLD,.014)
    box('Door inset panel',(1.13,-.078,.82),(.64,.025,1.12),PAINT,.008)
    box('Door transom dark seal',(1.13,-.08,1.70),(.40,.018,.40),DARK,.005)
    box('Door transom light',(1.13,-.094,1.70),(.32,.01,.32),window_material,.004)
    rod('Door pull',(1.40,-.105,.99),(1.40,-.105,1.15),.013,METAL)
    for z in [1.00,1.14]:
        rod('Pull standoff',(1.40,-.055,z),(1.40,-.105,z),.010,METAL)
    box('Balcony perimeter front',(0,-.91,.04),(3.85,.10,.14),PAINT,.012)
    for side in [-1,1]:
        box('Balcony edge',(side*1.86,-.48,.04),(.10,.91,.14),PAINT,.012)
    for i in range(27):
        box('Grated balcony floor',(-1.78+i*.137,-.47,.075),(.025,.82,.05),METAL,.003)
    for x in [-1.78,-.59,.59,1.78]:
        rod('Balcony upright',(x,-.91,.10),(x,-.91,1.12),.022,PAINT)
        box('Rail base plate',(x,-.91,.12),(.12,.12,.016),METAL,.003)
        bolt('Rail foot bolt',(x,-.89,.137),.008,(0,0,1))
    for z in [.57,1.12]:
        rod('Balcony horizontal rail',(-1.78,-.91,z),(1.78,-.91,z),.022,PAINT)
    for x in [-1.64,1.64]:
        rod('Awning brace',(x,-.02,2.32),(x,-.65,2.80),.018,METAL)
    box('Thin sheet awning',(0,-.33,2.85),(3.85,.90,.035),PAINT,.005,rotation=(math.radians(9),0,0))
    box('Awning gutter',(0,-.78,2.78),(3.85,.075,.07),METAL,.008)
    # A compact wall-mounted service unit gives the dwellings a practical scale.
    box('Air conditioner casing',(-1.12,-.20,.55),(.61,.36,.41),OLD,.016)
    cylinder('Ventilation fan recess',(-1.15,-.393,.55),.145,.018,DARK,(0,-1,0),48)
    for z in [.43,.48,.53,.58,.63,.68]:
        box('Ventilation guard',(-1.15,-.412,z),(.29,.012,.009),METAL,.002)
    for x in [-1.25,-1.06]:
        box('AC wall bracket',(x,-.09,.28),(.04,.34,.035),METAL,.004)
    if index==1:
        rod('Laundry line',(-1.5,-.93,2.2),(1.5,-.93,2.2),.005,DARK)
        curtain('Hanging shirt',-.05,.42,1.46,2.19,-.94,LAUNDRY)
        curtain('Hanging towel',.60,.90,1.23,2.19,-.94,CLOTH)
    if index==2:
        box('Weathered repair patch',(-1.56,-.036,1.50),(.31,.025,.66),PAINT,.007)
        for z in [1.23,1.77]:
            bolt('Patch screw',(-1.56,-.056,z),.007)


for variant in range(3):
    habitat(variant)

assembly('SM_RoofVentPlant')
box('Vent plant base',(0,0,.07),(1.85,1.25,.14),PAINT,.025)
box('Fan casing',(0,0,.43),(1.72,1.12,.62),OLD,.025)
box('Front gasket',(0,-.575,.43),(1.59,.03,.51),DARK,.012)
box('Service face',(0,-.598,.43),(1.53,.025,.45),PAINT,.012)
for x in [-.43,.43]:
    cylinder('Recessed extraction fan',(x,-.62,.43),.22,.025,DARK,(0,-1,0),64)
    for i in range(8):
        angle=i*math.pi/4
        rod('Radial fan guard',(x,-.647,.43),
            (x+math.cos(angle)*.218,-.647,.43+math.sin(angle)*.218),.004,METAL)
    cylinder('Fan center hub',(x,-.657,.43),.049,.025,METAL,(0,-1,0),32)
    for z in [.22,.65]:
        bolt('Fan cover fastening',(x,-.634,z),.010)
for x in [-.72,.72]:
    for z in [.26,.61]:
        bolt('Equipment face screw',(x,-.625,z),.010)
for y in [-.39,.39]:
    box('Raised plant support',(0,y,-.02),(1.6,.10,.16),PAINT,.012)

# Give each visible component an explicit UV channel before evaluated export.
for obj in PARTS:
    bpy.ops.object.select_all(action='DESELECT')
    bpy.context.view_layer.objects.active=obj
    obj.select_set(True)
    bpy.ops.object.mode_set(mode='EDIT')
    bpy.ops.mesh.select_all(action='SELECT')
    bpy.ops.uv.cube_project(cube_size=.50)
    bpy.ops.object.mode_set(mode='OBJECT')
    obj.select_set(False)

for name, objects in GROUPS.items():
    bpy.ops.object.select_all(action='DESELECT')
    for obj in objects:
        obj.select_set(True)
    bpy.ops.export_scene.fbx(filepath=str(OUT/(name+'.fbx')),use_selection=True,
        object_types={'MESH'},apply_unit_scale=True,apply_scale_options='FBX_SCALE_UNITS',
        axis_forward='-Y',axis_up='Z',mesh_smooth_type='FACE',use_mesh_modifiers=True,
        use_tspace=True,add_leaf_bones=False)

# The gallery is a diagnostic arrangement. Unreal receives each FBX at its own origin.
placements={'SM_VistaWindowBay':(-5,0,0),'SM_HabitatFacade_A':(0,0,0),
            'SM_HabitatFacade_B':(4.2,0,0),'SM_HabitatFacade_C':(8.4,0,0),
            'SM_RoofVentPlant':(0,-3,0)}
for name, objects in GROUPS.items():
    root=bpy.data.objects.new(name+'_Assembly',None)
    bpy.context.collection.objects.link(root)
    root['bas_role']=name
    for obj in objects:
        obj.parent=root
    root.location=placements[name]
bpy.ops.object.select_all(action='DESELECT')
for obj in PARTS:
    obj.select_set(True)
bpy.ops.export_scene.gltf(filepath=str(OUT/'vista_kit.glb'),export_format='GLB',use_selection=True,export_apply=True)
SCENE.world.use_nodes=True
background=SCENE.world.node_tree.nodes.get('Background')
background.inputs['Color'].default_value=(.15,.18,.22,1)
background.inputs['Strength'].default_value=.5
for name,position,power,size,color in [
    ('Large soft source',(0,-7,7),1700,7,(.83,.9,1)),
    ('Warm edge source',(10,-3,5),1300,6,(1,.8,.6)),
    ('Rear source',(2,5,6),1800,6,(.6,.76,1))]:
    data=bpy.data.lights.new(name,'AREA');data.energy=power;data.shape='DISK';data.size=size;data.color=color
    obj=bpy.data.objects.new(name,data);bpy.context.collection.objects.link(obj);obj.location=position
    obj.rotation_euler=(Vector((1,0,1.3))-obj.location).to_track_quat('-Z','Y').to_euler()
data=bpy.data.cameras.new('Kit review')
camera=bpy.data.objects.new('Kit review',data);bpy.context.collection.objects.link(camera)
camera.location=(12,-17,10);camera.rotation_euler=(Vector((1,0,1.3))-camera.location).to_track_quat('-Z','Y').to_euler()
data.lens=46;SCENE.camera=camera;SCENE.view_settings.view_transform='AgX'
bpy.ops.wm.save_as_mainfile(filepath=str(OUT/'vista_kit.blend'))
SCENE.render.filepath=str(OUT/'kit_preview.png')
bpy.ops.render.render(write_still=True)
depsgraph=bpy.context.evaluated_depsgraph_get()
report={}
for name,objects in GROUPS.items():
    triangles=0
    for obj in objects:
        evaluated=obj.evaluated_get(depsgraph);mesh=evaluated.to_mesh();mesh.calc_loop_triangles()
        triangles+=len(mesh.loop_triangles);evaluated.to_mesh_clear()
    report[name]={'meshes':len(objects),'triangles':triangles}
(OUT/'build_report.json').write_text(json.dumps(report,indent=2),encoding='utf-8')
print('VISTA_KIT_READY',report)
