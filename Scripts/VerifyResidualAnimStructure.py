"""Reject leftover BP arithmetic, branching and variable updates in control graphs."""
import json
from pathlib import Path
import unreal

root = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()))
folder = root/'Saved/TPSMigration/ResidualLogic'
bp = unreal.load_asset('/Game/PADO/Player/ABP_PADOPlayer')
assert 'UP_TO_DATE' in str(bp.get_editor_property('status'))
report = json.loads(unreal.TPSPortLocomotionLibrary.describe_gasp_graphs(bp))
control_classes = {'EdGraph','AnimationTransitionGraph'}
allowed = {'UK2Node_FunctionEntry','UK2Node_FunctionResult','K2Node_FunctionEntry','K2Node_FunctionResult',
           'K2Node_CallFunction','K2Node_AnimNodeReference','K2Node_CastByteToEnum','K2Node_MakeStruct',
           'K2Node_Knot','EdGraphNode_Comment','AnimGraphNode_TransitionResult','K2Node_AnimGetter'}
violations = [{'graph':g['path'],'class':n['class'],'title':n['title']}
              for g in report['graphs'] if g['class'] in control_classes
              for n in g['nodes'] if n['class'] not in allowed]
assert not violations, violations
assert all(not g['nodes'] for g in report['graphs'] if g['name']=='EventGraph')
assert all(g['name'] not in ['Debug_ExperimentalStateMachine','BlueprintThreadSafeUpdateAnimation','SM Transition Debug Events'] for g in report['graphs'])
assert sum(n.get('function')=='TPSEvaluateStateTransition' for g in report['graphs'] for n in g['nodes']) == 17
cdo = unreal.get_default_object(bp.generated_class())
assert cdo.get_editor_property('database_chooser') is not None
assert cdo.get_editor_property('state_animation_chooser') is not None
result = dict(success=True, graphs=len(report['graphs']), nodes=sum(len(g['nodes']) for g in report['graphs']),
              state_transition_predicates=17, leftover_control_logic=violations,
              database_chooser=cdo.get_editor_property('database_chooser').get_path_name(),
              state_animation_chooser=cdo.get_editor_property('state_animation_chooser').get_path_name())
(folder/'StructureValidation.json').write_text(json.dumps(result,indent=2))
print('RESIDUAL_STRUCTURE',json.dumps(result))
