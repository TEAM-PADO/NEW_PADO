"""Compare remaining landing predicates and verify native accessor bindings."""
import json
import math
from pathlib import Path
import unreal

FOLDER = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir())) / 'TPSMigration/ResidualLogic'
cdo = unreal.get_default_object(unreal.load_asset('/Game/PADO/Player/ABP_PADOPlayer').generated_class())
assert unreal.TPSPortLocomotionLibrary.prepare_animation_math_verification(unreal.load_asset('/Game/PADO/Player/ABP_PADOPlayer'))
keys = ['MovementMode','MovementMode_LastFrame','Trj_CurrentVelocity','Trj_FutureVelocity','InteractionTransform',
        'NotifyTransition_Re-Transition','NotifyTransition_ToLoop','Gait']
original = {k:cdo.get_editor_property(k) for k in keys}
enum = type(original['MovementMode'])
differences, comparisons = [], 0
try:
    for case in json.loads((FOLDER/'LandingBaseline.json').read_text()):
        cdo.set_editor_property('MovementMode',getattr(enum,case['current']))
        cdo.set_editor_property('MovementMode_LastFrame',getattr(enum,case['previous']))
        angle = math.radians(case['angle'])
        cdo.set_editor_property('Trj_CurrentVelocity',unreal.Vector(500,0,0))
        cdo.set_editor_property('Trj_FutureVelocity',unreal.Vector(500*math.cos(angle),500*math.sin(angle),0))
        for function in ['PlayLand','PlayMovingLand']:
            actual = cdo.call_method('TPS' + function)
            comparisons += 1
            if actual != case[function]:
                differences.append(dict(case=case,function=function,actual=actual))
    transform = unreal.Transform(location=unreal.Vector(12,34,56),rotation=unreal.Rotator(yaw=73))
    for setter,getter in [('SetInteractionTransform','GetInteractionTransform'),('TPSSetInteractionTransform','TPSGetInteractionTransform')]:
        cdo.call_method(setter,args=(transform,))
        assert cdo.call_method(getter).export_text() == transform.export_text(), setter
        comparisons += 1
    for function,field in [('SetNotifyTransitionReTransition','NotifyTransition_Re-Transition'),('SetNotifyTransitionToLoop','NotifyTransition_ToLoop')]:
        for value in [False,True]:
            cdo.call_method(function,args=(value,))
            assert cdo.get_editor_property(field) == value, function
            comparisons += 1
    for name in ['WALK','RUN','SPRINT']:
        value = getattr(type(original['Gait']),name)
        cdo.set_editor_property('Gait',value)
        assert cdo.call_method('GetGait') == getattr(unreal.TPSGait,name)
        comparisons += 1
finally:
    for k,v in original.items(): cdo.set_editor_property(k,v)
report = dict(success=not differences, comparisons=comparisons, differences=differences)
(FOLDER/'MathValidation.json').write_text(json.dumps(report,indent=2))
print('RESIDUAL_MATH',json.dumps(report))
assert report['success'], differences
