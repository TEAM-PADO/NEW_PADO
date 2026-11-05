"""Finish the isolated station interior; the distant city is an image matte."""
import json
import math
import runpy
from pathlib import Path
import unreal as u

ROOT=Path(u.Paths.project_dir()).resolve()
MAP='/Game/PADO/Levels/Station/DeepStation/L_Station_Deep'
BASE='/Game/PADO/Levels/Station/DeepStation'
FOLDER=BASE+'/Interior'
WORLD=u.get_editor_subsystem(u.UnrealEditorSubsystem).get_editor_world()
assert WORLD.get_path_name().split('.')[0]==MAP,WORLD.get_path_name()
ACTORS=u.get_editor_subsystem(u.EditorActorSubsystem)
TOOLS=u.AssetToolsHelpers.get_asset_tools()
LIB=u.MaterialEditingLibrary
H=runpy.run_path(str(ROOT/'SourceArt/StationTransit/station_base.py'),run_name='station_helpers')
u.EditorAssetLibrary.make_directory(FOLDER+'/Materials')


def material(name,color,metal=0,rough=.65,base_texture=None,normal_texture=None,glow=0,opacity=1):
    path=FOLDER+'/Materials/'+name
    if u.EditorAssetLibrary.does_asset_exist(path):
        return u.load_asset(path)
    asset=TOOLS.create_asset(name,FOLDER+'/Materials',u.Material,u.MaterialFactoryNew())
    tint=LIB.create_material_expression(asset,u.MaterialExpressionConstant3Vector,-400,0)
    tint.set_editor_property('constant',u.LinearColor(*color,1))
    output=tint
    if base_texture:
        sample=LIB.create_material_expression(asset,u.MaterialExpressionTextureSample,-600,0)
        sample.set_editor_property('texture',u.load_asset(base_texture))
        coords=LIB.create_material_expression(asset,u.MaterialExpressionTextureCoordinate,-900,0)
        coords.set_editor_property('u_tiling',6.0)
        coords.set_editor_property('v_tiling',6.0)
        LIB.connect_material_expressions(coords,'',sample,'UVs')
        desaturate=LIB.create_material_expression(asset,u.MaterialExpressionDesaturation,-410,0)
        amount=LIB.create_material_expression(asset,u.MaterialExpressionConstant,-650,130)
        amount.set_editor_property('r',1.0)
        LIB.connect_material_expressions(amount,'',desaturate,'Fraction')
        assert LIB.connect_material_expressions(sample,'RGB',desaturate,'')
        multiply=LIB.create_material_expression(asset,u.MaterialExpressionMultiply,-150,0)
        LIB.connect_material_expressions(desaturate,'',multiply,'A')
        LIB.connect_material_expressions(tint,'',multiply,'B')
        output=multiply
    LIB.connect_material_property(output,'',u.MaterialProperty.MP_BASE_COLOR)
    for prop,value in [(u.MaterialProperty.MP_METALLIC,metal),(u.MaterialProperty.MP_ROUGHNESS,rough)]:
        scalar=LIB.create_material_expression(asset,u.MaterialExpressionConstant,-400,180)
        scalar.set_editor_property('r',value)
        LIB.connect_material_property(scalar,'',prop)
    if normal_texture:
        normal=LIB.create_material_expression(asset,u.MaterialExpressionTextureSample,-600,300)
        normal.set_editor_property('texture',u.load_asset(normal_texture))
        normal.set_editor_property('sampler_type',u.MaterialSamplerType.SAMPLERTYPE_NORMAL)
        if base_texture:
            LIB.connect_material_expressions(coords,'',normal,'UVs')
        LIB.connect_material_property(normal,'RGB',u.MaterialProperty.MP_NORMAL)
    if glow:
        emission=LIB.create_material_expression(asset,u.MaterialExpressionMultiply,-150,300)
        emission.set_editor_property('const_b',glow)
        LIB.connect_material_expressions(tint,'',emission,'A')
        LIB.connect_material_property(emission,'',u.MaterialProperty.MP_EMISSIVE_COLOR)
    if opacity<1:
        asset.set_editor_property('blend_mode',u.BlendMode.BLEND_TRANSLUCENT)
        asset.set_editor_property('two_sided',True)
        alpha=LIB.create_material_expression(asset,u.MaterialExpressionConstant,-100,400)
        alpha.set_editor_property('r',opacity)
        LIB.connect_material_property(alpha,'',u.MaterialProperty.MP_OPACITY)
    LIB.recompile_material(asset)
    u.EditorAssetLibrary.save_loaded_asset(asset,False)
    return asset


def materials():
    metal_base='/Game/UndergroundTunnel/Textures/Metal/T_MetalSheet01a_BaseColor'
    metal_normal='/Game/UndergroundTunnel/Textures/Metal/T_MetalSheet01a_Normal'
    paint=material('M_PaintedIndustrialSteel_V2',(.19,.25,.23),.15,.60,metal_base,metal_normal)
    steel=material('M_WeatheredGalvanizedSteel_V2',(.66,.70,.69),.90,.43,metal_base,metal_normal)
    dark=material('M_OiledSteel_V2',(.085,.10,.11),.82,.53,metal_base,metal_normal)
    rubber=material('M_Rubber',(.015,.019,.018),.02,.84)
    old=material('M_OldEquipmentPaint_V2',(.26,.27,.23),.12,.70,metal_base,metal_normal)
    wood=material('M_WorkbenchWood',(.78,.72,.61),0,.80,
        '/Game/UndergroundTunnel/Textures/Wood/T_WoodSheet01a_Albedo',
        '/Game/UndergroundTunnel/Textures/Wood/T_WoodSheet01a_Normal')
    bulb=material('M_WarmDiffuser',(.75,.58,.37),0,.48,glow=1.4)
    mapping={
        'Vista_PaintedSteel':paint,'Vista_GalvanizedSteel':steel,'Vista_RubberAndGaskets':rubber,
        'Vista_WorkLight':bulb,'Vista_OldPaint':old,
        'Relay_PaintedSteel':paint,'Relay_BrushedSteel':steel,'Relay_DarkSteel':dark,'Relay_Rubber':rubber,
        'Relay_Copper':material('M_WornCopper',(.35,.12,.045),.94,.34),
        'Relay_Ceramic':material('M_CeramicInsulator',(.50,.51,.46),.02,.48),
        'Relay_StatusLight':material('M_RelayStatus',(.06,.30,.20),0,.4,glow=.9),
        'Relay_Display':material('M_RelayDisplay',(.025,.075,.09),.05,.24,glow=.3),
        'Relay_SafetyPaint':material('M_SafetyOchre',(.43,.27,.035),.05,.64),
        'Relay_StopButton':material('M_StopButton',(.28,.025,.018),.05,.48),
        'Bench_Wood':wood}
    for path in [FOLDER+'/SM_TransitRelay',FOLDER+'/SM_TransitConsole',FOLDER+'/SM_ServiceWorkbench',
                 BASE+'/Vista/SM_VistaWindowBay',BASE+'/Vista/SM_RoofVentPlant']:
        mesh=u.load_asset(path)
        assert mesh,path
        for index,slot in enumerate(mesh.static_materials):
            name=str(slot.get_editor_property('imported_material_slot_name'))
            assert name in mapping,(path,name)
            mesh.set_material(index,mapping[name])
        body=mesh.get_editor_property('body_setup')
        if body:
            body.set_editor_property('collision_trace_flag',u.CollisionTraceFlag.CTF_USE_COMPLEX_AS_SIMPLE)
        u.EditorAssetLibrary.save_loaded_asset(mesh,False)
    return mapping


def matte_material():
    path=FOLDER+'/Materials/M_UndergroundCityMatte'
    if u.EditorAssetLibrary.does_asset_exist(path):
        return u.load_asset(path)
    asset=TOOLS.create_asset('M_UndergroundCityMatte',FOLDER+'/Materials',u.Material,u.MaterialFactoryNew())
    asset.set_editor_property('shading_model',u.MaterialShadingModel.MSM_UNLIT)
    asset.set_editor_property('two_sided',True)
    sample=LIB.create_material_expression(asset,u.MaterialExpressionTextureSample,-400,0)
    sample.set_editor_property('texture',u.load_asset(FOLDER+'/T_UndergroundCity_Matte'))
    gain=LIB.create_material_expression(asset,u.MaterialExpressionMultiply,-100,0)
    gain.set_editor_property('const_b',1.1)
    LIB.connect_material_expressions(sample,'RGB',gain,'A')
    LIB.connect_material_property(gain,'',u.MaterialProperty.MP_EMISSIVE_COLOR)
    LIB.recompile_material(asset)
    u.EditorAssetLibrary.save_loaded_asset(asset,False)
    return asset


def spawn_mesh(path,label,position,rotation=(0,0,0),scale=(1,1,1),folder='Finish'):
    actor=H['mesh'](path,label,position,scale,rotation,'Interior finish/'+folder,collision=False)
    actor.tags=[u.Name('DeepStation'),u.Name('InteriorFinish')]
    return actor


def box(label,position,size,mat,folder='Finish',collision=False):
    actor=H['box'](label,position,size,mat,folder='Interior finish/'+folder,collision=collision)
    actor.tags=[u.Name('DeepStation'),u.Name('InteriorFinish')]
    return actor


def rect_light(label,position,rotation,power,width,height,color):
    actor=H['spawn'](u.RectLight,label,position,rotation,'Interior finish/Lighting')
    actor.tags=[u.Name('DeepStation'),u.Name('InteriorFinish')]
    component=actor.get_component_by_class(u.RectLightComponent)
    component.set_mobility(u.ComponentMobility.MOVABLE)
    component.set_editor_property('intensity_units',u.LightUnits.LUMENS)
    component.set_intensity(power)
    component.set_source_width(width)
    component.set_source_height(height)
    component.set_editor_property('attenuation_radius',2200)
    component.set_light_color(u.LinearColor(*color,1))
    return actor


def layout(mapping):
    original=list(ACTORS.get_all_level_actors())
    removed=0
    for actor in original:
        folder=str(actor.get_folder_path())
        label=actor.get_actor_label()
        if ('InteriorFinish' in [str(tag) for tag in actor.tags]
            or folder.startswith('DeepStation/Vista/Habitat')
            or folder in ['DeepStation/Vista/Life','DeepStation/Vista/Cavern','DeepStation/Vista/Lift']
            or folder.startswith('DeepStation/Transit/')
            or label.startswith('Vault ambient work light')
            or label.startswith('Roof ventilation housing')
            or any(label.startswith(role+suffix) for role in ['Blacksmith','Supplier','CoreSpecialist']
                   for suffix in [' worktop',' table leg'])):
            ACTORS.destroy_actor(actor)
            removed+=1
    remaining=list(ACTORS.get_all_level_actors())
    for actor in remaining:
        label=actor.get_actor_label()
        if label.startswith('Vault concrete'):
            segment=int(label.split()[-1]);a=segment*math.pi/12;b=(segment+1)*math.pi/12
            ya,za=730*math.cos(a),435+160*math.sin(a)
            yb,zb=730*math.cos(b),435+160*math.sin(b)
            olda,oldb=335+260*math.sin(a),335+260*math.sin(b)
            scale=actor.get_actor_scale3d();scale.x=(math.hypot(yb-ya,zb-za)+8)/100
            p=actor.get_actor_location();p.y=(ya+yb)/2;p.z=(za+zb)/2
            r=u.MathLibrary.find_look_at_rotation(u.Vector(0,ya,za),u.Vector(0,yb,zb))
            actor.set_actor_location_and_rotation(p,r,False,False);actor.set_actor_scale3d(scale)
        elif label.startswith('Vault rib'):
            actor.set_actor_hidden_in_game(True)
        elif label=='View lintel':
            actor.set_actor_location(u.Vector(0,-730,448),False,False)
        elif label.startswith('View pier'):
            p=actor.get_actor_location();p.z=225
            scale=actor.get_actor_scale3d();origin,extent=actor.get_actor_bounds(False)
            scale.z*=450/(extent.z*2);actor.set_actor_scale3d(scale)
            origin,extent=actor.get_actor_bounds(False);p=actor.get_actor_location();p.z+=225-origin.z
            actor.set_actor_location(p,False,False)
        elif label.startswith('Kit right wall'):
            scale=actor.get_actor_scale3d();scale.z=1.76;actor.set_actor_scale3d(scale)
        elif label=='Back wall':
            actor.set_actor_location(u.Vector(1210,0,300),False,False)
            actor.set_actor_scale3d(u.Vector(.35,14.4,6.0))
        elif label=='Transit machinery plinth':
            actor.set_actor_location(u.Vector(900,0,10),False,False)
            actor.set_actor_scale3d(u.Vector(4.5,7.3,.20))
        elif label.startswith('Warm wall pool'):
            actor.point_light_component.set_intensity(120)
            actor.point_light_component.set_light_color(u.LinearColor(1,.83,.65,1))
        elif label=='Settlement distance atmosphere':
            actor.component.set_editor_property('fog_density',.002)
        elif label.startswith('Target scoring circle'):
            actor.set_actor_rotation(u.Rotator(roll=90),False)
        elif label.endswith(' toolbox') or label.startswith('Bench tool'):
            p=actor.get_actor_location();p.z=87
            actor.set_actor_location(p,False,False)
        elif label.endswith(' task lamp'):
            actor.point_light_component.set_intensity(150)
        elif isinstance(actor,u.TextRenderActor) and not label.startswith('ASSET REVIEW'):
            actor.set_actor_hidden_in_game(True)
        if label.startswith('Parapet corrugated infill'):
            actor.static_mesh_component.set_material(0,mapping['Vista_PaintedSteel'])
    concrete=u.load_asset(BASE+'/Materials/M_Station_CastConcrete')
    box('Relay foundation',(900,0,10),(450,730,20),concrete,folder='Transit',collision=True)
    box('Relay approach tread',(650,0,5),(50,420,10),mapping['Vista_PaintedSteel'],folder='Transit',collision=True)
    box('Upper entry closure',(-1110,0,517),(35,1440,154),concrete,collision=True)
    for x in [-820,-275,275,820]:
        spawn_mesh(BASE+'/Vista/SM_VistaWindowBay','Bolted recessed viewing bay',(x,-645,166),folder='Gallery')
    for x in [-860,700]:
        spawn_mesh(BASE+'/Vista/SM_RoofVentPlant','Roof ventilation plant',(x,-1200,153),folder='Gallery')
    card=spawn_mesh('/Engine/BasicShapes/Plane','Distant underground city — generated image matte',
                    (0,-4500,600),(0,0,90),(90,50.625,1),'Background matte')
    card.static_mesh_component.set_material(0,matte_material())
    card.static_mesh_component.set_cast_shadow(False)
    relay=spawn_mesh(FOLDER+'/SM_TransitRelay','Grounded dimensional transit relay',(900,0,20),(0,90,0),folder='Transit')
    relay.static_mesh_component.set_collision_enabled(u.CollisionEnabled.QUERY_AND_PHYSICS)
    control=next(a for a in remaining if isinstance(a,u.PDStationPreparationDoor))
    control.set_actor_scale3d(u.Vector(1,1,1))
    control.set_actor_location_and_rotation(u.Vector(595,350,0),u.Rotator(yaw=90),False,False)
    component=control.get_component_by_class(u.StaticMeshComponent)
    component.set_static_mesh(u.load_asset(FOLDER+'/SM_TransitConsole'))
    component.set_relative_scale3d(u.Vector(1,1,1))
    prompt=control.get_component_by_class(u.PDNPCPromptComponent)
    prompt.set_editor_property('name_height',175)
    prompt.set_editor_property('action_height',100)
    for role,position,yaw in [('Blacksmith',(-630,-425,0),0),('Supplier',(-120,425,0),180),('CoreSpecialist',(820,415,0),180)]:
        workbench=spawn_mesh(FOLDER+'/SM_ServiceWorkbench',role+' detailed workbench',position,(0,yaw,0),folder='Work areas')
        workbench.static_mesh_component.set_collision_enabled(u.CollisionEnabled.QUERY_AND_PHYSICS)
    for x in [-700,0,700]:
        rect_light('Soft overhead work light',(x,0,525),(-90,0,0),650,340,140,(.86,.91,1))
    rect_light('Gallery bounced light',(-200,40,360),(-12,-90,0),450,370,120,(1,.86,.7))
    rect_light('Transit key light',(450,-260,370),(-5,20,0),650,230,170,(.83,.89,1))
    print('INTERIOR_LAYOUT_FINISHED',removed)


def main():
    mapping=materials()
    layout(mapping)
    u.get_editor_subsystem(u.UnrealEditorSubsystem).set_level_viewport_camera_info(
        u.Vector(-820,350,190),u.Rotator(pitch=0,yaw=-22))
    assert u.EditorLoadingAndSavingUtils.save_map(WORLD,MAP)
    report={'map':MAP,'city_background':'generated image matte',
            'new_meshes':['SM_VistaWindowBay','SM_RoofVentPlant','SM_TransitRelay','SM_TransitConsole','SM_ServiceWorkbench'],
            'remaining':['NPC appearance replacement','firing target damage response','PIE verification'],
            'actors':len(ACTORS.get_all_level_actors())}
    (ROOT/'Saved'/'DeepStation'/'interior_finish.json').write_text(json.dumps(report,indent=2),encoding='utf-8')
    print('INTERIOR_FINISH_SAVED')


if __name__=='__main__':main()
