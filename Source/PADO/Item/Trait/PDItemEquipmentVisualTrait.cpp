#include "PADO/Item/Trait/PDItemEquipmentVisualTrait.h"

#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"

FSoftObjectPath UPDItemEquipmentVisualTrait::GetMeshPath() const
{
	return !SkeletalMesh.IsNull() ? SkeletalMesh.ToSoftObjectPath() : StaticMesh.ToSoftObjectPath();
}

bool UPDItemEquipmentVisualTrait::Validate(FString& OutError) const
{
	OutError.Reset();

	// 둘 다 있으면 어느 쪽을 보일지 조용히 정하게 된다.
	if (SkeletalMesh.IsNull() == StaticMesh.IsNull())
	{
		OutError = TEXT("SkeletalMesh와 StaticMesh 중 정확히 하나만 지정해야 합니다.");
		return false;
	}
	if (bUseLeaderPose && SkeletalMesh.IsNull())
	{
		OutError = TEXT("Leader Pose는 SkeletalMesh에서만 쓸 수 있습니다. StaticMesh는 bUseLeaderPose를 끄고 소켓에 붙입니다.");
		return false;
	}

	// 크기가 0인 축이 있으면 메시가 보이지 않는다.
	if (!bUseLeaderPose &&
		(!RelativeTransform.IsValid() || RelativeTransform.GetScale3D().GetAbsMin() <= KINDA_SMALL_NUMBER))
	{
		OutError = TEXT("RelativeTransform은 유한하고 각 축 크기가 0보다 커야 합니다.");
		return false;
	}
	return true;
}
