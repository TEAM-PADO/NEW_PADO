"""Repair existing animation node lifecycle omissions without replacing nodes or poses."""
import importlib.util
import json
import re
from pathlib import Path
import unreal

ROOT = Path(unreal.Paths.project_dir()).resolve()
OUT = ROOT/'Saved/RifleLocomotionMigration/BindingRepair'
PLAYER = '/Game/PADO/Player/ABP_PADOPlayer'


def apply():
    assert not unreal.EditorLevelLibrary.get_pie_worlds(True), 'Stop PIE before compiling'
    bp = unreal.load_asset(PLAYER)
    protected = {name: json.loads(unreal.CURemoteLibrary.export_blueprint_nodes_to_text(PLAYER, name))['t3d_text']
                 for name in ['UEFN_AO_Rifle', 'UpperBodyPose']}
    nodes = [n for n in unreal.ObjectIterator(unreal.AnimGraphNode_Base)
             if n.get_path_name().startswith(PLAYER+'.ABP_PADOPlayer:')]
    def guids():
        result = {}
        for name in ['AnimGraph', 'TPSWeaponPose']:
            text = json.loads(unreal.CURemoteLibrary.export_blueprint_nodes_to_text(PLAYER, name))['t3d_text']
            for node, guid in re.findall(r'(?ms)^Begin Object Class=\S+ Name="([^"]+)"[^\n]*\n.*?^   NodeGuid=([A-F0-9]+)', text):
                result[name+'.'+node] = guid
        return result
    before = guids()
    missing = [n.get_path_name() for n in nodes if not n.get_editor_property('binding')]
    result = unreal.TPSPortAnimationLibrary.repair_animation_node_bindings(bp)
    (OUT/'RepairChanges.json').write_text(json.dumps({'result': result, 'missing_before': missing}, indent=2, default=list), encoding='utf-8')
    again = unreal.TPSPortAnimationLibrary.repair_animation_node_bindings(bp)
    assert again[0] == 0, again
    assert all(n.get_editor_property('binding') for n in nodes), 'Uninitialized node remains'
    assert before == guids()
    compile_result = json.loads(unreal.CURemoteLibrary.compile_blueprint(PLAYER))
    assert compile_result.get('success') and compile_result.get('error_count', 0) == 0, compile_result
    main = json.loads(unreal.CURemoteLibrary.export_blueprint_nodes_to_text(PLAYER, 'AnimGraph'))['t3d_text']
    (OUT/'AnimGraphAfter.t3d').write_text(main, encoding='utf-8')
    spec = importlib.util.spec_from_file_location('rifle_authoring', str(ROOT/'Scripts/ApplyRifleLocomotion.py'))
    authoring = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(authoring)
    for name, text in protected.items():
        assert authoring.stable_graph(authoring.graph(name)) == authoring.stable_graph(text), name+' changed'
    assert unreal.EditorAssetLibrary.save_loaded_asset(bp, False)
    report = {'changed': result, 'idempotent': True, 'node_guids_preserved': len(before),
              'missing_bindings_after': 0, 'compile': compile_result, 'protected_pose_graphs': list(protected)}
    (OUT/'Applied.json').write_text(json.dumps(report, indent=2, default=list), encoding='utf-8')
    print(json.dumps(report, default=list))
