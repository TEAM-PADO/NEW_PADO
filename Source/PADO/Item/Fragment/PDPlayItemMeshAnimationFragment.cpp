#include "PADO/Item/Fragment/PDPlayItemMeshAnimationFragment.h"

#include "Animation/AnimSequenceBase.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "PADO/AbilitySystem/Fragment/PDActionExecutionContext.h"
#include "PADO/Item/PDWorldItemActor.h"

bool UPDPlayItemMeshAnimationFragment::SupportsLocalPrediction() const
{
	// 되돌릴 필요가 없는 연출이라 쏜 머신이 서버를 기다리지 않는다.
	return true;
}

bool UPDPlayItemMeshAnimationFragment::IsPresentationOnly() const
{
	return true;
}

bool UPDPlayItemMeshAnimationFragment::CanExecute(
	const FPDActionExecutionContext& Context,
	FString& OutError) const
{
	OutError.Reset();
	if (!Context.CanPlayPresentation())
	{
		OutError = TEXT("이 머신에서는 연출을 재생하지 않습니다.");
		return false;
	}
	return true;
}

bool UPDPlayItemMeshAnimationFragment::Execute(const FPDActionExecutionContext& Context) const
{
	const APDWorldItemActor* Item = Cast<APDWorldItemActor>(Context.ResolveSourceObjectActor());
	USkeletalMeshComponent* Mesh = Item ? Cast<USkeletalMeshComponent>(Item->GetItemMesh()) : nullptr;
	const UWorld* World = Mesh ? Mesh->GetWorld() : nullptr;

	// 데디케이티드 서버에는 보는 사람이 없다. 스태틱 메시 아이템과 빈 칸은 재생할 것이 없다.
	if (!Animation || !Mesh || !World || World->GetNetMode() == NM_DedicatedServer)
	{
		return true;
	}

	Mesh->PlayAnimation(Animation, false);
	return true;
}
