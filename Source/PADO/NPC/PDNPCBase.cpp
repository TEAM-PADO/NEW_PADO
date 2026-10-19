// Copyright PADO. All Rights Reserved.

#include "NPC/PDNPCBase.h"

#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/SkeletalMesh.h"
#include "NPC/PDNPCPromptComponent.h"
#include "UObject/ConstructorHelpers.h"

namespace PDNPCBase
{
	/** 외형이 정해지기 전까지 쓰는 임시 마네킹이다. 블루프린트에서 바꾼다. */
	const TCHAR* const MeshPath = TEXT("/Game/PADO/GASP/Characters/UEFN_Mannequin/Meshes/SKM_UEFN_Mannequin");
	constexpr float CapsuleRadius = 34.f;
	constexpr float CapsuleHalfHeight = 88.f;
	/** 이름표는 머리 위, 행동 카드는 몸 옆 가슴 높이다(루트인 몸통 가운데 기준). */
	constexpr float NameAboveHead = 22.f;
	constexpr float ActionHeight = 25.f;
}

APDNPCBase::APDNPCBase()
{
	PrimaryActorTick.bCanEverTick = false;

	Body = CreateDefaultSubobject<UCapsuleComponent>(TEXT("Body"));
	Body->InitCapsuleSize(PDNPCBase::CapsuleRadius, PDNPCBase::CapsuleHalfHeight);
	// 플레이어가 통과하지 않고, 상호작용 Sweep(Visibility)에도 걸리게 막는다.
	Body->SetCollisionProfileName(UCollisionProfile::BlockAllDynamic_ProfileName);
	RootComponent = Body;

	Mesh = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("Mesh"));
	Mesh->SetupAttachment(Body);
	Mesh->SetRelativeLocationAndRotation(FVector(0.f, 0.f, -PDNPCBase::CapsuleHalfHeight), FRotator(0.f, -90.f, 0.f));
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	static ConstructorHelpers::FObjectFinder<USkeletalMesh> MeshAsset(PDNPCBase::MeshPath);
	if (MeshAsset.Succeeded())
	{
		Mesh->SetSkeletalMesh(MeshAsset.Object);
	}

	Prompt = CreateDefaultSubobject<UPDNPCPromptComponent>(TEXT("Prompt"));
	Prompt->NameHeight = PDNPCBase::CapsuleHalfHeight + PDNPCBase::NameAboveHead;
	Prompt->ActionHeight = PDNPCBase::ActionHeight;
}
