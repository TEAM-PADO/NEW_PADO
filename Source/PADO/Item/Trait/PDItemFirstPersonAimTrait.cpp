#include "PADO/Item/Trait/PDItemFirstPersonAimTrait.h"

#include "Animation/AnimSequenceBase.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"

bool UPDItemFirstPersonAimTrait::Validate(FString& OutError) const
{
	OutError.Reset();
	// 저작 중인 빈 Trait은 막지 않는다. 일부만 채운 상태만 동작하지 않으므로 알린다.
	const bool bAuthored = !RigMesh.IsNull() || !IdleAnimation.IsNull() || !SightSocketName.IsNone();
	if (!bAuthored)
	{
		return true;
	}
	if (RigMesh.IsNull())
	{
		OutError = TEXT("First Person Aim에 RigMesh가 필요합니다.");
		return false;
	}
	if (IdleAnimation.IsNull())
	{
		OutError = TEXT("First Person Aim에 IdleAnimation이 필요합니다.");
		return false;
	}
	if (SightSocketName.IsNone())
	{
		OutError = TEXT("First Person Aim에 SightSocketName이 필요합니다.");
		return false;
	}
	for (const FPDFirstPersonAimPart& Part : Parts)
	{
		if (Part.Mesh.IsNull() || Part.SocketName.IsNone())
		{
			OutError = TEXT("First Person Aim의 부품에는 메시와 소켓이 모두 필요합니다.");
			return false;
		}
	}
	return true;
}

void UPDItemFirstPersonAimTrait::GatherAssetPaths(TArray<FSoftObjectPath>& OutPaths) const
{
	auto Add = [&OutPaths](const FSoftObjectPath& Path)
	{
		if (Path.IsValid())
		{
			OutPaths.AddUnique(Path);
		}
	};
	Add(RigMesh.ToSoftObjectPath());
	for (const TSoftObjectPtr<USkeletalMesh>& Visual : RigVisualMeshes)
	{
		Add(Visual.ToSoftObjectPath());
	}
	Add(IdleAnimation.ToSoftObjectPath());
	Add(MoveAnimation.ToSoftObjectPath());
	Add(FireAnimation.ToSoftObjectPath());
	Add(GunFireAnimation.ToSoftObjectPath());
	Add(FirstPersonMuzzleFlash.ToSoftObjectPath());
	if (ScopeMagnification > 0.0f)
	{
		Add(ScopeLensMesh.ToSoftObjectPath());
		Add(ScopeLensMaterial.ToSoftObjectPath());
	}
	for (const FPDFirstPersonAimPart& Part : Parts)
	{
		Add(Part.Mesh.ToSoftObjectPath());
	}
}
