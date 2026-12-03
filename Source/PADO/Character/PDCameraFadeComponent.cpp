#include "PADO/Character/PDCameraFadeComponent.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "PADO/Character/PDFirstPersonAimComponent.h"
#include "TPSCharacterBase.h"

UPDCameraFadeComponent::UPDCameraFadeComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = true;
	PrimaryComponentTick.TickGroup = TG_PostUpdateWork;   // 이번 프레임 카메라가 정해진 뒤
	SetIsReplicatedByDefault(false);
}

void UPDCameraFadeComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	const APawn* Pawn = Cast<APawn>(GetOwner());
	const APlayerController* Controller = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
	if (!Controller || !Controller->IsLocalController() || !Controller->PlayerCameraManager || Controller->GetViewTarget() != Pawn)
	{
		ApplyFade(0.0f);
		return;
	}

	float TargetFade = 0.0f;
	const ATPSCharacterBase* Character = Cast<ATPSCharacterBase>(Pawn);
	const UPDFirstPersonAimComponent* FirstPerson = Character ? Character->GetFirstPersonAimComponent() : nullptr;
	const bool bFirstPerson = FirstPerson && (FirstPerson->IsFirstPersonViewActive() || FirstPerson->GetViewBlendAlpha() > 0.0f);
	const USkeletalMeshComponent* Body = Character ? Character->GetMesh() : nullptr;
	if (!bFirstPerson && Body)
	{
		const FVector Head = Body->DoesSocketExist(HeadBoneName) ? Body->GetSocketLocation(HeadBoneName) : Pawn->GetPawnViewLocation();
		const float Distance = FVector::Dist(Controller->PlayerCameraManager->GetCameraLocation(), Head);
		const float Range = FMath::Max(FadeStartDistance - FadeEndDistance, 1.0f);
		TargetFade = FMath::Clamp((FadeStartDistance - Distance) / Range, 0.0f, 1.0f) * MaxFade;
	}
	CurrentFade = FMath::FInterpTo(CurrentFade, TargetFade, DeltaTime, FadeInterpSpeed);
	ApplyFade(CurrentFade < 0.005f ? 0.0f : CurrentFade);
}

void UPDCameraFadeComponent::BeginPlay()
{
	Super::BeginPlay();
	if (APawn* Pawn = Cast<APawn>(GetOwner()))
	{
		Pawn->ReceiveControllerChangedDelegate.AddUniqueDynamic(this, &UPDCameraFadeComponent::HandleControllerChanged);
	}
	RefreshTickEnabled();
}

void UPDCameraFadeComponent::HandleControllerChanged(APawn* Pawn, AController* OldController, AController* NewController)
{
	RefreshTickEnabled();
}

void UPDCameraFadeComponent::RefreshTickEnabled()
{
	// 남의 캐릭터는 페이드가 늘 0이므로 틱을 끈다(서버의 원격 캐릭터, 클라이언트의 다른 참가자). 정조준 §25.
	const APawn* Pawn = Cast<APawn>(GetOwner());
	const bool bLocal = Pawn && Pawn->IsLocallyControlled();
	if (!bLocal)
	{
		ApplyFade(0.0f);
	}
	SetComponentTickEnabled(bLocal);
}

void UPDCameraFadeComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	ApplyFade(0.0f);
	Super::EndPlay(EndPlayReason);
}

void UPDCameraFadeComponent::ApplyFade(float Fade)
{
	if (FMath::IsNearlyEqual(Fade, AppliedFade, 0.002f))
	{
		return;
	}
	AppliedFade = Fade;
	CurrentFade = Fade;
	AActor* Owner = GetOwner();
	if (!Owner)
	{
		return;
	}
	// 몸·옷·머리 메시(같은 액터의 스켈레탈 메시)에 넣는다. 1인칭 총·리그는 재질이 이 값을 읽지 않아 영향이 없다.
	TArray<USkeletalMeshComponent*> Meshes;
	Owner->GetComponents(Meshes);
	for (USkeletalMeshComponent* Mesh : Meshes)
	{
		Mesh->SetCustomPrimitiveDataFloat(FadeDataIndex, Fade);
	}
	// MetaHuman 헤어(Groom) 재질은 디더 페이드를 못 받으므로, 많이 투명해질 때 사수 화면에서만 숨긴다.
	const bool bHideGroom = Fade >= GroomHideFade;
	TArray<UPrimitiveComponent*> Primitives;
	Owner->GetComponents(Primitives);
	for (UPrimitiveComponent* Primitive : Primitives)
	{
		const bool bHideTarget = Primitive->GetClass()->GetName().Contains(TEXT("Groom")) || HideWithGroomComponentNames.Contains(Primitive->GetFName());
		if (bHideTarget && Primitive->bOwnerNoSee != bHideGroom)
		{
			Primitive->SetOwnerNoSee(bHideGroom);
		}
	}
}
