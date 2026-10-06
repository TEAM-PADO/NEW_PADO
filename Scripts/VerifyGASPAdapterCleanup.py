"""Check that all ordinary BP adapters and their authored references are gone.

Only reads assets. Detailed result JSON is generated in Saved; the human-facing
inventory and explanations belong in Docs/GASP_CPP_Migration.md.
"""
import json
from pathlib import Path
import unreal

ROOT = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()))
FOLDER = ROOT/'Saved/TPSMigration/AdapterCleanup'
ANIM = '/Game/PADO/Player/ABP_PADOPlayer'


def dependencies():
    options = unreal.AssetRegistryDependencyOptions(
        include_soft_package_references=True, include_hard_package_references=True,
        include_searchable_names=True, include_soft_management_references=True,
        include_hard_management_references=True)
    paths = unreal.AssetRegistryHelpers.get_asset_registry().get_referencers(ANIM, options) or []
    assets = [unreal.load_asset(str(p)) for p in paths]
    assert all(assets), paths
    return assets


def verify():
    bp = unreal.load_asset(ANIM)
    assert 'UP_TO_DATE' in str(bp.get_editor_property('status'))
    report = json.loads(unreal.TPSPortLocomotionLibrary.describe_gasp_function_bindings(bp, dependencies()))
    before = json.loads((FOLDER/'BindingsBefore.json').read_text())
    retired = set(before['ordinary_functions'])
    assert len(retired) == 56
    assert not report['ordinary_functions'], report['ordinary_functions']
    stale = [b for b in report['bindings'] if b['name'] in retired]
    assert not stale, stale
    expected_interfaces = {'SetInteractionTransform_Old','GetInteractionTransform_Old','Get_PoseHistory_Old',
                           'Get_PoseHistory','Get_InteractionTransform','Set_InteractionTransform',
                           'Set_NotifyTransition_ReTransition','Set_NotifyTransition_ToLoop','Get_Gait','Get_Trajectory'}
    actual_interfaces = {f for i in report['interfaces'] for f in i['functions']}
    assert actual_interfaces == expected_interfaces, actual_interfaces
    graph_data = json.loads(unreal.TPSPortLocomotionLibrary.describe_gasp_graphs(bp))
    assert not any(g['name'] in retired for g in graph_data['graphs'])
    assert sum(n.get('function') == 'TPSEvaluateStateTransition' for g in graph_data['graphs'] for n in g['nodes']) == 17
    assert all(not g['nodes'] for g in graph_data['graphs'] if g['name'] == 'EventGraph')
    native_callbacks = sorted({b['name'] for b in report['bindings']
                               if b['name'].startswith(('TPSOnStateEntry','TPSOnUpdate','TPSOnMotionMatching'))})
    assert 'TPSOnUpdateMotionMatching' in native_callbacks
    assert 'TPSOnMotionMatchingStateUpdated' in native_callbacks
    assert len([n for n in native_callbacks if n.startswith('TPSOnStateEntry')]) == 7
    result = dict(success=True, removed_functions=len(retired), ordinary_functions=0,
                  interface_functions=len(actual_interfaces), stale_references=stale,
                  graphs=len(graph_data['graphs']),nodes=sum(len(g['nodes']) for g in graph_data['graphs']),
                  native_callbacks=native_callbacks, interfaces=report['interfaces'])
    (FOLDER/'BindingsAfter.json').write_text(json.dumps(report,ensure_ascii=False,indent=2),encoding='utf-8')
    (FOLDER/'StructureValidation.json').write_text(json.dumps(result,ensure_ascii=False,indent=2),encoding='utf-8')
    print('ADAPTER_STRUCTURE='+json.dumps(result,ensure_ascii=False))
    return result


if __name__ == '__main__':
    verify()
