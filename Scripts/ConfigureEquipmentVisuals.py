"""Adds the Equipment Visual trait to the basic helmet, vest and backpack definitions.

Idempotent: an existing Equipment Visual trait is replaced, other traits are kept.
Run in the editor after the C++ class UPDItemEquipmentVisualTrait is built.
"""
import unreal

DEFINITIONS = '/Game/PADO/Item/Definition/Equipment/'
# Outfit meshes baked for the player body (Scripts/BuildEquipmentOutfits.py), not the vendor
# meshes, which were authored for a different body and float or clip on ours.
OUTFIT_MESHES = '/Game/PADO/Item/Equipment/Outfit/Meshes/'
VISUALS = {
    'DA_Item_Helmet_Basic': OUTFIT_MESHES + 'SKM_Helmet_Echo',
    'DA_Item_Vest_Basic': OUTFIT_MESHES + 'SKM_Vest_Echo',
    'DA_Item_Backpack_Basic': OUTFIT_MESHES + 'SKM_Backpack_Echo',
}
# Characters with another body shape wear meshes fitted to their own body mesh.
FRIGATE_BODY = '/Game/PADO/MHC/Frigate/Body/SKM_MHC_Frigate_BodyMesh'
BODY_VISUALS = {
    'DA_Item_Helmet_Basic': {FRIGATE_BODY: OUTFIT_MESHES + 'SKM_Helmet_Frigate'},
    'DA_Item_Vest_Basic': {FRIGATE_BODY: OUTFIT_MESHES + 'SKM_Vest_Frigate'},
    'DA_Item_Backpack_Basic': {FRIGATE_BODY: OUTFIT_MESHES + 'SKM_Backpack_Frigate'},
}


def configure(save=True):
    for name, mesh_path in VISUALS.items():
        definition = unreal.load_asset(DEFINITIONS + name)
        mesh = unreal.load_asset(mesh_path)
        assert definition and mesh, 'Missing ' + (name if not definition else mesh_path)
        traits = [t for t in definition.get_editor_property('traits')
                  if t and not isinstance(t, unreal.PDItemEquipmentVisualTrait)]
        visual = unreal.new_object(unreal.PDItemEquipmentVisualTrait, outer=definition)
        visual.set_editor_property('skeletal_mesh', mesh)
        visual.set_editor_property('use_leader_pose', True)
        per_body = {}
        for body_path, fitted_path in BODY_VISUALS.get(name, {}).items():
            body, fitted = unreal.load_asset(body_path), unreal.load_asset(fitted_path)
            assert body and fitted, 'Missing ' + (body_path if not body else fitted_path)
            per_body[body] = fitted
        visual.set_editor_property('body_skeletal_meshes', per_body)
        traits.append(visual)
        definition.modify()
        definition.set_editor_property('traits', traits)
        if save:
            unreal.EditorAssetLibrary.save_loaded_asset(definition, False)
        print('EQUIPMENT_VISUAL', name, [t.get_class().get_name() for t in definition.get_editor_property('traits')], mesh_path)


def report():
    for name in VISUALS:
        definition = unreal.load_asset(DEFINITIONS + name)
        for t in definition.get_editor_property('traits'):
            if isinstance(t, unreal.PDItemEquipmentVisualTrait):
                print('EQUIPMENT_VISUAL', name, t.get_editor_property('skeletal_mesh'), t.get_editor_property('use_leader_pose'),
                      {str(k): str(v) for k, v in t.get_editor_property('body_skeletal_meshes').items()})
