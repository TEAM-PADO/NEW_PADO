#include "PDBossAttackHitbox.h"

#include "PDBossCharacterBase.h"
#include "PADO/AbilitySystem/Component/PDAbilitySystemComponent.h"
#include "PADO/AbilitySystem/Effect/PDGE_Damage.h"
#include "PADO/Character/PDCharacterBase.h"
#include "Components/SceneComponent.h"
#include "Components/ShapeComponent.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"

APDBossAttackHitbox::APDBossAttackHitbox()
{
	bReplicates = false; // 판정은 서버 전용. 예고·피격 연출은 보스 BP가 표시한다.
	PrimaryActorTick.bCanEverTick = true;
	SetActorTickEnabled(false);
	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(SceneRoot);
}

void APDBossAttackHitbox::BeginPlay()
{
	Super::BeginPlay();
	TArray<UShapeComponent*> FoundShapes;
	GetComponents<UShapeComponent>(FoundShapes);
	for (UShapeComponent* Shape : FoundShapes) DamageShapes.Add(Shape);
	PreviousShapeLocations.Reserve(DamageShapes.Num());
	for (UShapeComponent* Shape : DamageShapes)
	{
		Shape->OnComponentBeginOverlap.AddDynamic(this, &ThisClass::HandleOverlap);
		Shape->SetGenerateOverlapEvents(true);
		Shape->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Shape->SetCollisionResponseToAllChannels(ECR_Ignore);
		Shape->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
		PreviousShapeLocations.Add(Shape->GetComponentLocation());
	}
}

void APDBossAttackHitbox::Configure(APDBossCharacterBase* InBoss, const float InDamage,
	const float HalfAngleDegrees)
{
	if (!HasAuthority() || bActive) return;
	Boss = InBoss;
	Damage = FMath::Max(0.0f, InDamage);
	MaxHalfAngleDegrees = FMath::Clamp(HalfAngleDegrees, 0.0f, 180.0f);
}

bool APDBossAttackHitbox::ActivateDamage()
{
	if (!HasAuthority() || bActive || !Boss.IsValid() || Damage <= 0.0f || DamageShapes.IsEmpty()) return false;
	bActive = true;
	DamagedActors.Reset();
	for (int32 Index = 0; Index < DamageShapes.Num(); ++Index)
	{
		UShapeComponent* Shape = DamageShapes[Index];
		PreviousShapeLocations[Index] = Shape->GetComponentLocation();
		Shape->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		Shape->UpdateOverlaps();
	}
	SampleCurrentOverlaps();
	SetActorTickEnabled(true);
	return true;
}

void APDBossAttackHitbox::DeactivateDamage()
{
	if (!bActive) return;
	bActive = false;
	SetActorTickEnabled(false);
	for (UShapeComponent* Shape : DamageShapes)
	{
		Shape->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}
}

void APDBossAttackHitbox::Tick(const float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	RefreshDamage();
}

void APDBossAttackHitbox::RefreshDamage()
{
	if (!bActive || !HasAuthority()) return;
	SampleTravelledSpace();
}

void APDBossAttackHitbox::HandleOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
	UPrimitiveComponent* OtherComponent, int32 OtherBodyIndex, bool bFromSweep,
	const FHitResult& SweepResult)
{
	if (bActive && HasAuthority()) TryDamage(OtherActor);
}

void APDBossAttackHitbox::SampleCurrentOverlaps()
{
	for (UShapeComponent* Shape : DamageShapes)
	{
		TArray<AActor*> OverlappingActors;
		Shape->GetOverlappingActors(OverlappingActors, APawn::StaticClass());
		for (AActor* Candidate : OverlappingActors) TryDamage(Candidate);
	}
}

void APDBossAttackHitbox::SampleTravelledSpace()
{
	FCollisionObjectQueryParams ObjectQuery;
	ObjectQuery.AddObjectTypesToQuery(ECC_Pawn);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PDBossAttackHitboxSweep), false, Boss.Get());
	for (int32 Index = 0; Index < DamageShapes.Num(); ++Index)
	{
		UShapeComponent* Shape = DamageShapes[Index];
		const FVector CurrentLocation = Shape->GetComponentLocation();
		const FVector PreviousLocation = PreviousShapeLocations[Index];
		PreviousShapeLocations[Index] = CurrentLocation;
		if (FVector::DistSquared(PreviousLocation, CurrentLocation) < 1.0f) continue;
		TArray<FHitResult> Hits;
		GetWorld()->SweepMultiByObjectType(Hits, PreviousLocation, CurrentLocation,
			Shape->GetComponentQuat(), ObjectQuery, Shape->GetCollisionShape(), Params);
		for (const FHitResult& Hit : Hits) TryDamage(Hit.GetActor());
	}
}

void APDBossAttackHitbox::TryDamage(AActor* Candidate)
{
	APDCharacterBase* Target = Cast<APDCharacterBase>(Candidate);
	const APawn* TargetPawn = Cast<APawn>(Target);
	if (!bActive || !Boss.IsValid() || !TargetPawn || !TargetPawn->IsPlayerControlled() ||
		Target->IsDead() || DamagedActors.Contains(Candidate)) return;
	if (MaxHalfAngleDegrees > 0.0f)
	{
		const FVector Direction = (Candidate->GetActorLocation() - Boss->GetActorLocation()).GetSafeNormal2D();
		const float Dot = FVector::DotProduct(Boss->GetActorForwardVector().GetSafeNormal2D(), Direction);
		if (Dot < FMath::Cos(FMath::DegreesToRadians(MaxHalfAngleDegrees))) return;
	}
	if (!HasClearSight(Candidate)) return;
	UPDAbilitySystemComponent* SourceASC = Boss->GetPDAbilitySystemComponent();
	UPDAbilitySystemComponent* TargetASC = Target->GetPDAbilitySystemComponent();
	if (SourceASC && TargetASC && UPDGE_Damage::ApplyDamage(*SourceASC, *TargetASC, Damage, this))
	{
		DamagedActors.Add(Candidate);
	}
}

bool APDBossAttackHitbox::HasClearSight(const AActor* Candidate) const
{
	const FVector Origin = (bUseBossAsSightOrigin && Boss.IsValid() ? Boss->GetActorLocation() : GetActorLocation()) +
		FVector(0.0f, 0.0f, SightOriginHeight);
	const FVector TargetPoint = Candidate->GetActorLocation() + FVector(0.0f, 0.0f, 70.0f);
	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PDBossAttackCover), false, Boss.Get());
	Params.AddIgnoredActor(this);
	return !GetWorld()->LineTraceSingleByChannel(Hit, Origin, TargetPoint, ECC_Visibility, Params) ||
		Hit.GetActor() == Candidate;
}
