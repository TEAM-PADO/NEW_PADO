#include "Weapon/PDWeaponAssemblyAsset.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Engine/SkeletalMesh.h"
#include "IPythonScriptPlugin.h"
#include "Misc/Paths.h"

void UPDWeaponAssemblyAsset::BuildGun()
{
	RunScript(BaseKind == EPDWeaponAssemblyBase::KS1 ? TEXT("BuildKS1Gun.py") : TEXT("BuildWFGun.py"));
}

void UPDWeaponAssemblyAsset::PostEditChangeProperty(FPropertyChangedEvent& Event)
{
	Super::PostEditChangeProperty(Event);
	// 슬라이더 드래그 중에는 굽지 않는다(놓을 때 한 번). 이름·미리보기 켜고 끄기는 굽기와 상관없다.
	const FName Changed = Event.GetPropertyName();
	if (!bLivePreview || Event.ChangeType == EPropertyChangeType::Interactive
		|| Changed == GET_MEMBER_NAME_CHECKED(UPDWeaponAssemblyAsset, bLivePreview)
		|| Changed == GET_MEMBER_NAME_CHECKED(UPDWeaponAssemblyAsset, DisplayName)
		|| Changed == GET_MEMBER_NAME_CHECKED(UPDWeaponAssemblyAsset, OutputName))
	{
		return;
	}
	BuildGun();
	RunScript(TEXT("PreviewWFGun.py"));
}
void UPDWeaponAssemblyAsset::UpdateItemDefinition() { RunScript(TEXT("CreateWFGunItem.py")); }
void UPDWeaponAssemblyAsset::CaptureIcon() { RunScript(TEXT("MakeWFIcon.py")); }

void UPDWeaponAssemblyAsset::BuildAll()
{
	BuildGun();
	CaptureIcon();
	UpdateItemDefinition();
}

TArray<FName> UPDWeaponAssemblyAsset::ListParts(std::initializer_list<const TCHAR*> Folders)
{
	TArray<FName> Names{ NAME_None };
	const IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	for (const TCHAR* Folder : Folders)
	{
		TArray<FAssetData> Assets;
		Registry.GetAssetsByPath(FName(FString::Printf(TEXT("/Game/WeaponFactory/Meshes/%s"), Folder)), Assets, true);
		for (const FAssetData& Asset : Assets)
		{
			if (Asset.AssetClassPath == USkeletalMesh::StaticClass()->GetClassPathName() && Asset.AssetName.ToString().StartsWith(TEXT("SK_")))
			{
				Names.AddUnique(Asset.AssetName);
			}
		}
	}
	Names.Sort([](const FName& A, const FName& B) { return A.IsNone() || (!B.IsNone() && A.LexicalLess(B)); });
	return Names;
}

void UPDWeaponAssemblyAsset::RunScript(const TCHAR* Script) const
{
	IPythonScriptPlugin* Python = IPythonScriptPlugin::Get();
	if (!Python || !Python->IsPythonAvailable())
	{
		UE_LOG(LogTemp, Error, TEXT("총 조립: 파이썬 스크립트 플러그인을 쓸 수 없습니다."));
		return;
	}
	const FString Path = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("Scripts/WeaponFactory") / Script);
	Python->ExecPythonCommand(*FString::Printf(TEXT("exec(open(r'%s', encoding='utf-8').read(), {'wf_asset': r'%s'})"), *Path, *GetPathName()));
}
