# 총 조립 에셋의 Live Preview: 방금 구운 총 메시를 스켈레탈 메시 편집기 뷰포트에 띄운다(이미 열려 있으면 앞으로).
# 레벨에 액터를 두지 않으므로 맵이 바뀌지 않는다.
import unreal as u, sys, importlib
HERE = "C:/Unreal Project/NEW_PADO/Scripts/WeaponFactory"
sys.path.insert(0, HERE)
import wf_build; importlib.reload(wf_build)
B = wf_build.load(globals())
mesh = u.load_asset("/Game/PADO/Item/Mesh/%s/SKM_%s" % (B["name"], B["name"]))
if mesh:
    u.get_editor_subsystem(u.AssetEditorSubsystem).open_editor_for_assets([mesh])
    u.log("[PreviewWFGun] %s" % mesh.get_name())
