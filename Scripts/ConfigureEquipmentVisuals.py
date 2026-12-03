"""Gives every helmet, vest and backpack tier its own worn meshes and connects them to the definitions.

Each tier (Basic, Advanced, Elite) wears a copy of the meshes fitted for the player bodies, so a tier's
look (materials) is changed on its own copy in /Game/PADO/Item/Equipment/Tiers without touching the
bakes. make_tier_meshes() only creates missing copies; copies that exist keep their edits. After a body
re-fit or re-bake, delete the copies to refresh them (their material edits go with them).
configure() replaces the Equipment Visual trait of each tier definition; other traits are kept.
Run in the editor or through the PythonScript commandlet after the C++ class UPDItemEquipmentVisualTrait is built.
"""
import unreal

DEFINITIONS = '/Game/PADO/Item/Definition/Equipment/'
# Outfit meshes baked for the player bodies (Scripts/BuildEquipmentOutfits.py), not the vendor meshes,
# which were authored for a different body and float or clip on ours.
OUTFIT_MESHES = '/Game/PADO/Item/Equipment/Outfit/Meshes/'
TIER_MESHES = '/Game/PADO/Item/Equipment/Tiers/'
ITEMS = ['Helmet', 'Vest', 'Backpack']
TIERS = ['Basic', 'Advanced', 'Elite']
# Echo is the default body; characters with another body shape wear meshes fitted to their own body mesh.
DEFAULT_BODY = 'Echo'
OTHER_BODIES = {'Frigate': '/Game/PADO/MHC/Frigate/Body/SKM_MHC_Frigate_BodyMesh'}
# Body components an item hides while worn. Hair pokes through the helmet shell, which sits about 2 cm above the scalp.
# SkeletalMesh4 is BP_PADOPlayer's cap with ponytail and glasses (Fitted/SKM_Haircut_Ponytail_Cap_Glasses_Echo).
HIDDEN_BODY_COMPONENTS = {'Helmet': ['Hair', 'SkeletalMesh4']}


def tier_mesh_path(item, tier, body):
    return TIER_MESHES + 'SKM_' + item + '_' + tier + '_' + body


def make_tier_meshes():
    for item in ITEMS:
        for tier in TIERS:
            for body in [DEFAULT_BODY] + list(OTHER_BODIES):
                target = tier_mesh_path(item, tier, body)
                if unreal.EditorAssetLibrary.does_asset_exist(target):
                    continue
                source = OUTFIT_MESHES + 'SKM_' + item + '_' + body
                if not unreal.EditorAssetLibrary.duplicate_asset(source, target):
                    raise RuntimeError('Could not duplicate ' + source + ' to ' + target)
                # save_loaded_asset can leave a new mesh unsaved; save it by path.
                if not unreal.EditorAssetLibrary.save_asset(target, only_if_is_dirty=False):
                    raise RuntimeError('Could not save ' + target)
                print('TIER_MESH', target)


def configure(save=True):
    make_tier_meshes()
    for item in ITEMS:
        for tier in TIERS:
            name = 'DA_Item_' + item + '_' + tier
            definition = unreal.load_asset(DEFINITIONS + name)
            mesh = unreal.load_asset(tier_mesh_path(item, tier, DEFAULT_BODY))
            assert definition and mesh, 'Missing ' + (name if not definition else tier_mesh_path(item, tier, DEFAULT_BODY))
            traits = [t for t in definition.get_editor_property('traits')
                      if t and not isinstance(t, unreal.PDItemEquipmentVisualTrait)]
            visual = unreal.new_object(unreal.PDItemEquipmentVisualTrait, outer=definition)
            visual.set_editor_property('skeletal_mesh', mesh)
            visual.set_editor_property('use_leader_pose', True)
            per_body = {}
            for body, body_path in OTHER_BODIES.items():
                body_mesh, fitted = unreal.load_asset(body_path), unreal.load_asset(tier_mesh_path(item, tier, body))
                assert body_mesh and fitted, 'Missing ' + (body_path if not body_mesh else tier_mesh_path(item, tier, body))
                per_body[body_mesh] = fitted
            visual.set_editor_property('body_skeletal_meshes', per_body)
            visual.set_editor_property('hidden_body_components', HIDDEN_BODY_COMPONENTS.get(item, []))
            traits.append(visual)
            definition.modify()
            definition.set_editor_property('traits', traits)
            if save:
                unreal.EditorAssetLibrary.save_loaded_asset(definition, False)
            print('EQUIPMENT_VISUAL', name, [t.get_class().get_name() for t in definition.get_editor_property('traits')],
                  tier_mesh_path(item, tier, DEFAULT_BODY))


def report():
    for item in ITEMS:
        for tier in TIERS:
            name = 'DA_Item_' + item + '_' + tier
            definition = unreal.load_asset(DEFINITIONS + name)
            for t in definition.get_editor_property('traits'):
                if isinstance(t, unreal.PDItemEquipmentVisualTrait):
                    print('EQUIPMENT_VISUAL', name, t.get_editor_property('skeletal_mesh'), t.get_editor_property('use_leader_pose'),
                          {str(k): str(v) for k, v in t.get_editor_property('body_skeletal_meshes').items()},
                          [str(n) for n in t.get_editor_property('hidden_body_components')])
