"""Import the completed relay, console, workbench and generated city matte."""
from pathlib import Path
import json
import unreal as u

ROOT=Path(u.Paths.project_dir()).resolve()
FOLDER='/Game/PADO/Levels/Station/DeepStation/Interior'
u.EditorAssetLibrary.make_directory(FOLDER)
report={}
for name in ['SM_TransitRelay','SM_TransitConsole','SM_ServiceWorkbench']:
    options=u.FbxImportUI()
    options.set_editor_property('automated_import_should_detect_type',False)
    options.set_editor_property('mesh_type_to_import',u.FBXImportType.FBXIT_STATIC_MESH)
    options.set_editor_property('import_mesh',True)
    options.set_editor_property('import_materials',False)
    options.set_editor_property('import_textures',False)
    data=options.static_mesh_import_data
    data.set_editor_property('combine_meshes',True)
    data.set_editor_property('auto_generate_collision',False)
    data.set_editor_property('normal_import_method',u.FBXNormalImportMethod.FBXNIM_IMPORT_NORMALS_AND_TANGENTS)
    task=u.AssetImportTask()
    task.filename=str(ROOT/'SourceArt'/'StationTransit'/(name+'.fbx'))
    task.destination_path=FOLDER
    task.destination_name=name
    task.automated=True
    task.replace_existing=True
    task.save=True
    task.options=options
    u.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    mesh=u.load_asset(FOLDER+'/'+name)
    assert mesh,name
    bounds=mesh.get_bounding_box()
    report[name]={'min':list(bounds.min.to_tuple()),'max':list(bounds.max.to_tuple()),
                  'slots':[str(s.get_editor_property('imported_material_slot_name')) for s in mesh.static_materials]}
    print('INTERIOR_MESH_IMPORTED',name)
task=u.AssetImportTask()
task.filename=str(ROOT/'SourceArt'/'StationVista'/'T_UndergroundCity_Matte.png')
task.destination_path=FOLDER
task.destination_name='T_UndergroundCity_Matte'
task.automated=True
task.replace_existing=True
task.save=True
u.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
texture=u.load_asset(FOLDER+'/T_UndergroundCity_Matte')
assert texture
texture.set_editor_property('never_stream',True)
u.EditorAssetLibrary.save_loaded_asset(texture,False)
(ROOT/'Saved'/'DeepStation'/'interior_import.json').write_text(json.dumps(report,indent=2),encoding='utf-8')
print(json.dumps(report))
