#include "PDAIAim.h"

#include "Character/PDCharacterBase.h"
#include "Character/PDHealthComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "PhysicsEngine/BodyInstance.h"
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
	{
		// 머리 뼈의 기준점은 목과 만나는 두개골 아래쪽이라 그대로 겨누면 목·몸 판정에 맞는다.
		// 머리 판정(물리 몸)이 있으면 그 중심을 겨눈다. 물리 상태가 없으면 기존처럼 뼈 위치다.
		if (Bone == TEXT("head"))
		{
			if (const FBodyInstance* Head = Body->GetBodyInstance(Bone, false); Head && Head->IsValidBodyInstance())
				return Head->GetBodyBounds().GetCenter();
		}
		return Body->GetSocketLocation(Bone);
	}
	// 공격 사이에도 현재 포즈의 몸을 주시한다. 엄폐물은 기존 총알 추적이 막는다.
	if (Body && Body->GetBoneIndex(ChestBone(*Body)) != INDEX_NONE)
		return Body->GetSocketLocation(ChestBone(*Body));
	float Radius, HalfHeight;
	Target.GetSimpleCollisionCylinder(Radius, HalfHeight);
	return Target.GetActorLocation() + FVector::UpVector * HalfHeight * .35f;
}

bool PDAIAim::SelectReachableBone(const AActor& Target, TFunctionRef<bool(const FVector&)> CanReach, FName* OutBone)
{
	const auto* Body = GetBody(Target);
	if (OutBone) *OutBone = NAME_None;
	if (!Body || Body->GetNumBones() == 0) return CanReach(GetPoint(Target, NAME_None));
	const struct { FName Bone; float Weight; } Candidates[] = {
		{ChestBone(*Body), 6.f}, {TEXT("pelvis"), 3.f},
		{TEXT("upperarm_l"), 2.f}, {TEXT("upperarm_r"), 2.f},
		{TEXT("thigh_l"), 1.f}, {TEXT("thigh_r"), 1.f},
		{TEXT("head"), 1.f}
	};
	float TotalWeight = 0.f;
	for (const auto& Candidate : Candidates)
	{
		if (Body->GetBoneIndex(Candidate.Bone) == INDEX_NONE || !CanReach(Body->GetSocketLocation(Candidate.Bone))) continue;
		if (!OutBone) return true;
		TotalWeight += Candidate.Weight;
		if (FMath::FRand() * TotalWeight < Candidate.Weight) *OutBone = Candidate.Bone;
	}
	return TotalWeight > 0.f;
}

FName PDAIAim::SelectBone(const AActor& Observer, const AActor& Target)
{
	FVector Eye; FRotator Rotation;
	Observer.GetActorEyesViewPoint(Eye, Rotation);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PDAIAim), true, &Observer);
	TArray<AActor*> Attached;
	Observer.GetAttachedActors(Attached, true, true);
	Params.AddIgnoredActors(Attached);
	FName Selected;
	SelectReachableBone(Target, [&](const FVector& Point)
	{
		FHitResult Hit;
		const bool bBlocked = Target.GetWorld()->LineTraceSingleByChannel(Hit, Eye, Point, ECC_GameTraceChannel1, Params);
		const AActor* HitActor = Hit.GetActor();
		return !bBlocked || HitActor == &Target || (HitActor && HitActor->IsOwnedBy(&Target));
	}, &Selected);
	return Selected;
}
