"""Final interior dressing, practical fittings and physical service signs."""
from pathlib import Path
import runpy
import unreal as u

ROOT=Path(u.Paths.project_dir()).resolve()
F=runpy.run_path(str(ROOT/'SourceArt/StationTransit/finish_interior.py'),run_name='helpers')
A=F['ACTORS'];H=F['H'];BASE=F['BASE'];WORLD=F['WORLD'];MAP=F['MAP']
for actor in list(A.get_all_level_actors()):
    if 'StationDressing' in [str(t) for t in actor.tags]:A.destroy_actor(actor)
paint=u.load_asset(BASE+'/Interior/Materials/M_PaintedIndustrialSteel_V2')
steel=u.load_asset(BASE+'/Interior/Materials/M_OiledSteel_V2')
rubber=u.load_asset(BASE+'/Interior/Materials/M_Rubber')
wood=u.load_asset(BASE+'/Interior/Materials/M_WorkbenchWood')
bulb=u.load_asset(BASE+'/Interior/Materials/M_WarmDiffuser')

def tag(actor):
    actor.tags=[u.Name('DeepStation'),u.Name('StationDressing')]
    return actor

def box(label,p,size,mat,collision=False):
    return tag(H['box'](label,p,size,mat,folder='Interior dressing',collision=collision))

def prop(name,label,p,scale=(1,1,1),yaw=0,collision=True):
    return tag(H['mesh'](name,label,p,scale,(0,yaw,0),'Interior dressing',collision=collision))

def plaque(text,p,yaw,width=160):
    box(text+' painted signboard',p,(width,4,34),paint)
    label=tag(H['sign'](text+' fitted lettering',text,
        (p[0]+width/2-8 if yaw==90 else p[0]-width/2+8,
         p[1]+(-3 if yaw==-90 else 3),p[2]-7),
        (0,yaw,0),13,(215,215,197,255),'Interior dressing'))
    label.set_actor_hidden_in_game(False)

plaque('WORKSHOP / 01',(-630,-638,265),90,190)
plaque('SUPPLY / 02',(-120,680,260),-90,180)
plaque('CORE LAB / 03',(820,680,260),-90,190)
plaque('RANGE',(-905,680,240),-90,110)

for x in [-700,0,700]:
    for y in [-110,110]:
        fixture=prop('SM_Light02a','Ceiling caged work lamp',(x,y,551),collision=False)
        fixture.set_actor_rotation(u.Rotator(roll=90),False)
    box('Overhead service tray',(x,0,565),(340,23,8),steel)
    for y in [-110,110]:box('Lamp support stem',(x,y,566),(4,4,25),paint)

for name,p,scale,yaw in [
    ('SM_GasCan01a',(-105,-438,87),(.8,.8,.8),18),
    ('SM_OilBottle01a',(-540,-422,87),(.85,.85,.85),-12),
    ('SM_Paintcan01a',(-680,-435,87),(.65,.65,.65),0),
    ('SM_Bucket01a',(-420,-585,0),(.85,.85,.85),0),
    ('SM_Oildrum01a',(480,-530,0),(.8,.8,.8),15),
    ('SM_Oildrum01b',(395,-565,0),(.8,.8,.8),-7),
    ('SM_WoodCrate01a',(-200,-470,0),(.52,.52,.52),0),
    ('SM_WoodCrate02a',(-200,-470,59),(.40,.40,.40),8),
    ('SM_WoodCrate02a',(-290,-465,0),(.56,.56,.56),-12),
    ('SM_GasCan01a',(-40,436,87),(.8,.8,.8),6),
    ('SM_GasCan01a',(-40,406,87),(.8,.8,.8),-2),
    ('SM_Case_A',(865,418,87),(.28,.28,.28),0),
    ('SM_Case_A',(955,418,87),(.24,.24,.24),90),
]:
    actor=prop(name,'Grouped service equipment '+name,p,scale,yaw)
    # Place each bottom on its support after rotation and scale.
    center,extent=actor.get_actor_bounds(False)
    pos=actor.get_actor_location();pos.z+=p[2]-(center.z-extent.z)
    actor.set_actor_location(pos,False,False)

# Distinct lanes and a rubber backstop give the annex a purpose at first glance.
for x in [-732,-468]:
    box('Firing rest top',(x,1000,94),(94,42,8),wood,True)
    for dx in [-34,34]:box('Firing rest steel leg',(x+dx,1000,45),(6,30,90),steel,True)
box('Range rubber bullet trap',(-600,2050,160),(400,14,310),rubber,True)
for y in [1180,1580,1910]:
    for x in [-805,-395]:
        box('Range wall acoustic panel',(x,y,180),(12,200,170),rubber)
for x in [-785,-415]:
    box('Firing lane guide stripe',(x,1400,.5),(5,1100,1),paint)
for y in [1020,1680]:
    lamp=prop('SM_Light02a','Range ceiling light fitting',(-600,y,320),collision=False)
    lamp.set_actor_rotation(u.Rotator(roll=90),False)

assert u.EditorLoadingAndSavingUtils.save_map(WORLD,MAP)
print('STATION_DRESSING_SAVED')
