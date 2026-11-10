#include "PDAIAim.h"

#include "Character/PDCharacterBase.h"
#include "Character/PDHealthComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"

namespace
{
	const USkeletalMeshComponent* GetBody(const AActor& Target)
	{
		if (const auto* Character = Cast<APDCharacterBase>(&Target))
			return Character->GetHealthComponent()->GetRagdollMesh();
		const auto* Character = Cast<ACharacter>(&Target);
		return Character ? Character->GetMesh() : nullptr;
	}

	FName ChestBone(const USkeletalMeshComponent& Body)
	{
		return Body.GetBoneIndex(TEXT("spine_05")) != INDEX_NONE ? TEXT("spine_05") : TEXT("spine_03");
	}
}

FVector PDAIAim::GetPoint(const AActor& Target, const FName Bone)
{
	const auto* Body = GetBody(Target);
	if (Body && !Bone.IsNone() && Body->GetBoneIndex(Bone) != INDEX_NONE)
		return Body->GetSocketLocation(Bone);
	// 공격 사이에도 현재 포즈의 몸을 주시한다. 엄폐물은 기존 총알 추적이 막는다.
	if (Body && Body->GetBoneIndex(ChestBone(*Body)) != INDEX_NONE)
		return Body->GetSocketLocation(ChestBone(*Body));
	float Radius, HalfHeight;
	Target.GetSimpleCollisionCylinder(Radius, HalfHeight);
	return Target.GetActorLocation() + FVector::UpVector * HalfHeight * .35f;
}

FName PDAIAim::SelectBone(const AActor& Observer, const AActor& Target)
{
	const auto* Body = GetBody(Target);
	if (!Body) return NAME_None;
	const struct { FName Bone; float Weight; } Candidates[] = {
		{ChestBone(*Body), 6.f}, {TEXT("pelvis"), 3.f},
		{TEXT("upperarm_l"), 2.f}, {TEXT("upperarm_r"), 2.f},
		{TEXT("thigh_l"), 1.f}, {TEXT("thigh_r"), 1.f},
		{TEXT("head"), 1.f}
	};
	FVector Eye; FRotator Rotation;
	Observer.GetActorEyesViewPoint(Eye, Rotation);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PDAIAim), true, &Observer);
	TArray<AActor*> Attached;
	Observer.GetAttachedActors(Attached, true, true);
	Params.AddIgnoredActors(Attached);
	FName Selected = NAME_None;
	float TotalWeight = 0.f;
	for (const auto& Candidate : Candidates)
	{
		if (Body->GetBoneIndex(Candidate.Bone) == INDEX_NONE) continue;
		FHitResult Hit;
		const bool bBlocked = Target.GetWorld()->LineTraceSingleByChannel(Hit, Eye,
			Body->GetSocketLocation(Candidate.Bone), ECC_GameTraceChannel1, Params);
		const AActor* HitActor = Hit.GetActor();
		if (bBlocked && HitActor != &Target && !(HitActor && HitActor->IsOwnedBy(&Target))) continue;
		TotalWeight += Candidate.Weight;
		if (FMath::FRand() * TotalWeight < Candidate.Weight) Selected = Candidate.Bone;
	}
	return Selected;
}
