"""Import only the gallery's authored static meshes into its dedicated folder."""
import json
from pathlib import Path
import unreal as u

ROOT=Path(u.Paths.project_dir()).resolve()
assert ROOT.name=='NEW_PADO'
FOLDER='/Game/PADO/Levels/Station/DeepStation/Vista'
SOURCE=ROOT/'SourceArt'/'StationVista'
u.EditorAssetLibrary.make_directory(FOLDER)
results={}
for name in ['SM_VistaWindowBay','SM_HabitatFacade_A','SM_HabitatFacade_B','SM_HabitatFacade_C','SM_RoofVentPlant']:
    options=u.FbxImportUI()
    options.set_editor_property('automated_import_should_detect_type',False)
    options.set_editor_property('mesh_type_to_import',u.FBXImportType.FBXIT_STATIC_MESH)
    options.set_editor_property('import_mesh',True)
    options.set_editor_property('import_materials',False)
    options.set_editor_property('import_textures',False)
    data=options.get_editor_property('static_mesh_import_data')
    data.set_editor_property('combine_meshes',True)
    data.set_editor_property('auto_generate_collision',False)
    data.set_editor_property('normal_import_method',u.FBXNormalImportMethod.FBXNIM_IMPORT_NORMALS_AND_TANGENTS)
    task=u.AssetImportTask()
    task.set_editor_property('filename',str(SOURCE/(name+'.fbx')))
    task.set_editor_property('destination_path',FOLDER)
    task.set_editor_property('destination_name',name)
    task.set_editor_property('automated',True)
    task.set_editor_property('replace_existing',True)
    task.set_editor_property('save',True)
    task.set_editor_property('options',options)
    u.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    mesh=u.load_asset(FOLDER+'/'+name)
    assert isinstance(mesh,u.StaticMesh),name
    bounds=mesh.get_bounding_box()
    results[name]={'min':list(bounds.min.to_tuple()),'max':list(bounds.max.to_tuple()),
                   'slots':[str(slot.get_editor_property('imported_material_slot_name'))
                            for slot in mesh.get_editor_property('static_materials')]}
    print('VISTA_MESH_IMPORTED',name)
(ROOT/'Saved'/'DeepStation'/'vista_import.json').write_text(json.dumps(results,indent=2),encoding='utf-8')
print(json.dumps(results,indent=2))
