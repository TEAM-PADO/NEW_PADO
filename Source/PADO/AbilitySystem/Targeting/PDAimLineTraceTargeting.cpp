#include "PADO/AbilitySystem/Targeting/PDAimLineTraceTargeting.h"

#include "CollisionQueryParams.h"
#include "Components/ActorComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/MeshComponent.h"
#include "Components/PrimitiveComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "PADO/AbilitySystem/Component/PDAbilitySourceComponent.h"
#include "PADO/AbilitySystem/Definition/PDFireActionDefinition.h"
#include "PADO/AbilitySystem/Targeting/PDTargetingCollision.h"
#include "PADO/Core/PDCollisionChannels.h"
#include "PADO/Core/PDViewPoint.h"
#include "PADO/Item/Component/PDHeldItemComponent.h"
#include "PADO/Item/PDWorldItemActor.h"

DEFINE_LOG_CATEGORY_STATIC(LogPDTargeting, Log, All);

namespace PDAimLineTraceTargeting
{
	/** 2단계 판정이 끝점 너머로 더 보는 거리다. 표면을 넘을 만큼만 준다. */
	constexpr float SurfaceProbeDistance = 10.0f;

	/**
	 * 한 발이 다시 쏘는 판정 수의 상한이다. 관통(MaxTargets)과 가림 무시가 지나간
	 * 것을 빼고 다시 쏘므로, 겹친 충돌체가 많아도 여기서 멈춘다.
	 */
	constexpr int32 MaxShotTraceSteps = 64;

	/** 시점이 사수의 캡슐 안인가. 캡슐 양 끝의 반구는 원기둥으로 넉넉하게 본다. */
	bool IsInsideShooterBody(const AActor& Shooter, const FVector& ViewLocation)
	{
		const ACharacter* Character = Cast<ACharacter>(&Shooter);
		const UCapsuleComponent* Capsule = Character ? Character->GetCapsuleComponent() : nullptr;
		if (!Capsule)
		{
			return false;
		}

		// 역변환은 크기까지 되돌리므로 크기를 뺀 값과 비교한다.
		const FVector Local =
			Capsule->GetComponentTransform().InverseTransformPosition(ViewLocation);
		return FVector2D(Local.X, Local.Y).SizeSquared() <=
				FMath::Square(Capsule->GetUnscaledCapsuleRadius()) &&
			FMath::Abs(Local.Z) <= Capsule->GetUnscaledCapsuleHalfHeight();
	}
}

UPDAimLineTraceTargeting::UPDAimLineTraceTargeting()
{
	ShotTraceChannel = UEngineTypes::ConvertToTraceType(PDCollisionChannel::Weapon);
	TargetObjectTypes.Add(UEngineTypes::ConvertToObjectType(ECC_Pawn));
	// 부서지는 오브젝트(APDBreakableActor)다.
	TargetObjectTypes.Add(UEngineTypes::ConvertToObjectType(ECC_Destructible));
}

bool UPDAimLineTraceTargeting::Validate(FString& OutError) const
{
	OutError.Reset();
	if (!FMath::IsFinite(TraceDistance) || TraceDistance <= 0.0f)
	{
		OutError = TEXT("TraceDistance는 0보다 큰 유한한 값이어야 합니다.");
		return false;
	}
	if (!FMath::IsFinite(ShoulderedSpreadHalfAngle) || ShoulderedSpreadHalfAngle < 0.0f ||
		ShoulderedSpreadHalfAngle > 89.0f ||
		!FMath::IsFinite(AimingSpreadHalfAngle) || AimingSpreadHalfAngle < 0.0f ||
		AimingSpreadHalfAngle > 89.0f)
	{
		OutError = TEXT("탄 퍼짐 반각은 0 이상 89 이하의 유한한 값이어야 합니다.");
		return false;
	}
	if (!FMath::IsFinite(MovingSpreadMultiplier) || MovingSpreadMultiplier < 1.0f)
	{
		OutError = TEXT("이동 중 탄 퍼짐 배율은 1 이상의 유한한 값이어야 합니다.");
		return false;
	}
	if (!FMath::IsFinite(MovementSpeedThreshold) || MovementSpeedThreshold < 0.0f)
	{
		OutError = TEXT("탄 퍼짐 이동 속도 기준은 0 이상의 유한한 값이어야 합니다.");
		return false;
	}
	if (TraceOrigin == EPDAimTraceOrigin::ItemSocket && ItemSocketName.IsNone())
	{
		OutError = TEXT("ItemSocket Origin에는 ItemSocketName이 필요합니다.");
		return false;
	}
	if (UEngineTypes::ConvertToCollisionChannel(ShotTraceChannel.GetValue()) >= ECC_MAX)
	{
		OutError = TEXT("ShotTraceChannel이 유효하지 않습니다.");
		return false;
	}
	if (TargetObjectTypes.IsEmpty())
	{
		OutError = TEXT("TargetObjectTypes가 비어 있습니다.");
		return false;
	}
	if (MaxTargets < 1 || MaxTargets > 32)
	{
		OutError = TEXT("MaxTargets는 1 이상 32 이하여야 합니다.");
		return false;
	}
	return true;
}

float UPDAimLineTraceTargeting::GetSpreadHalfAngleDegrees(const AActor* SourceActor) const
{
	const IPDAimStateProvider* AimProvider = Cast<IPDAimStateProvider>(SourceActor);
	const float BaseAngle = AimProvider && AimProvider->GetAimState() == EPDAimState::Aiming
		? AimingSpreadHalfAngle
		: ShoulderedSpreadHalfAngle;
	if (!FMath::IsFinite(BaseAngle) || BaseAngle <= 0.0f)
	{
		return 0.0f;
	}
	const bool bMoving = SourceActor && SourceActor->GetVelocity().SizeSquared2D() >
		FMath::Square(FMath::Max(MovementSpeedThreshold, 0.0f)) &&
		FMath::IsFinite(MovingSpreadMultiplier);
	const float MoveMultiplier = bMoving ? FMath::Max(MovingSpreadMultiplier, 1.0f) : 1.0f;
	float HalfAngle = BaseAngle * MoveMultiplier;
	const auto* Hand = SourceActor ? SourceActor->FindComponentByClass<UPDHeldItemComponent>() : nullptr;
	const APDWorldItemActor* Weapon = Hand ? Hand->GetHeldItem() : nullptr;
	const UPDFireActionDefinition* Fire = Hand ? Hand->GetFirstShotAccuracyAction(Weapon) : nullptr;
	if (Fire && Fire->ActionTargeting.Get() == this)
	{
		// 초탄에서는 연사 퍼짐이 0이다. 이동 중이면 기존 이동 오차만 더한다.
		HalfAngle = BaseAngle * (Hand->GetAccumulatedSpreadFraction(*Weapon) + (MoveMultiplier - 1.f));
	}
	// 시험값을 크게 설정해도 사수 뒤쪽으로 쏘지 않는다.
	return FMath::Clamp(HalfAngle, 0.0f, 89.0f);
}

void UPDAimLineTraceTargeting::GatherTargets(
	const FPDActionTargetingContext& Context,
	FPDActionTargetingResult& OutResult) const
{
	if (!Context.SourceActor)
	{
		return;
	}

	UWorld* World = Context.SourceActor->GetWorld();
	if (!World)
	{
		return;
	}

	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(PDAimLineTrace), true);
	// 탄착 연출이 표면에 따라 달라질 수 있도록 멈춘 곳의 재질을 받아 둔다.
	QueryParams.bReturnPhysicalMaterial = true;
	PDTargetingCollision::AddIgnoredSourceActors(
		QueryParams, *Context.SourceActor, Context.SourceObject);

	FVector Start;
	FVector End;
	if (!ResolveTrace(Context, *World, QueryParams, false, Start, End))
	{
		return;
	}

	const FCollisionObjectQueryParams TargetObjects(TargetObjectTypes);
	const ECollisionChannel ShotChannel =
		UEngineTypes::ConvertToCollisionChannel(ShotTraceChannel.GetValue());

	// 끝점은 1단계 판정이 맞힌 표면 위에 있다. 딱 거기서 끝내면 부동소수 오차로 그
	// 표면을 놓쳐 벽에 쏜 탄이 허공에 멈춘 것으로 나온다. 표면 너머까지 조금 더 본다.
	const FVector Direction = (End - Start).GetSafeNormal();
	const FVector ProbeEnd = End + Direction * PDAimLineTraceTargeting::SurfaceProbeDistance;

	// 탄을 처음 막은 것이 대상이면 맞힌 것이고, 아니면 가림이다. 대상을 더 맞힐 수
	// 있거나 가림을 보지 않는 설정이면, 지나간 것을 빼고 같은 선을 다시 쏜다.
	FCollisionQueryParams ShotParams = QueryParams;
	TArray<FPDActionTarget>& OutTargets = OutResult.Targets;
	FHitResult StopHit;
	bool bStopped = false;
	for (int32 Step = 0;
		ShotChannel < ECC_MAX && Step < PDAimLineTraceTargeting::MaxShotTraceSteps;
		++Step)
	{
		FHitResult Hit;
		if (!World->LineTraceSingleByChannel(Hit, Start, ProbeEnd, ShotChannel, ShotParams))
		{
			break;
		}

		AActor* HitActor = Hit.GetActor();
		const UPrimitiveComponent* HitComponent = Hit.GetComponent();
		if (IsTargetHit(Hit, TargetObjects))
		{
			FPDActionTarget& Target = OutTargets.AddDefaulted_GetRef();
			Target.Actor = HitActor;
			Target.HitResult = Hit;
			Target.bHasHitResult = true;
			if (OutTargets.Num() >= MaxTargets)
			{
				StopHit = Hit;
				bStopped = true;
				break;
			}

			// 같은 대상의 다른 몸체에 다시 걸리지 않게 대상 전체를 뺀다.
			ShotParams.AddIgnoredActor(HitActor);
			continue;
		}

		if (bRequireUnobstructedPath)
		{
			StopHit = Hit;
			bStopped = true;
			break;
		}

		// 가림을 보지 않으면 탄도 벽을 지나간다. 큰 지형 액터 전체를 빼지 않도록
		// 막은 컴포넌트만 뺀다.
		ShotParams.AddIgnoredComponent(HitComponent);
	}

	// 탄이 멈춘 곳이다. 대상 수를 다 채웠으면 마지막 대상에서, 가려졌으면
	// 가린 곳에서 멈춘다. 둘 다 아니면 사거리 끝까지 날아간 것이다.
	FHitResult& Shot = OutResult.ShotResult;
	if (bStopped)
	{
		Shot = StopHit;
	}
	else
	{
		Shot = FHitResult(Start, End);
		Shot.Location = End;
		Shot.ImpactPoint = End;
		Shot.Distance = FVector::Dist(Start, End);
		// 허공에서 멈춘 탄은 표면이 없다. 쏜 쪽을 보는 면에 멈춘 것처럼 둔다.
		Shot.Normal = -Direction;
		Shot.ImpactNormal = -Direction;
	}
	Shot.TraceStart = Start;
	Shot.TraceEnd = End;
	OutResult.bHasShotResult = true;

#if ENABLE_DRAW_DEBUG
	if (bDrawDebugTrace)
	{
		DrawDebugLine(
			World,
			Start,
			End,
			OutTargets.IsEmpty() ? FColor::Silver : FColor::Red,
			false,
			DebugDrawDuration,
			0,
			1.0f);
		if (Shot.bBlockingHit)
		{
			DrawDebugPoint(
				World,
				Shot.ImpactPoint,
				8.0f,
				FColor::Yellow,
				false,
				DebugDrawDuration);
		}
	}
#endif
}

bool UPDAimLineTraceTargeting::FindShotObstruction(
	const FPDActionTargetingContext& Context,
	FHitResult& OutObstruction) const
{
	const UWorld* World = Context.SourceActor ? Context.SourceActor->GetWorld() : nullptr;
	const ECollisionChannel ShotChannel =
		UEngineTypes::ConvertToCollisionChannel(ShotTraceChannel.GetValue());
	// 가림을 보지 않는 설정이면 탄이 벽을 지나간다. 시점에서 쏘면 조준선과 탄이 같은 선이라
	// 겨눈 곳보다 먼저 막힐 수 없다.
	if (!World || ShotChannel >= ECC_MAX || !bRequireUnobstructedPath ||
		(ResolveOriginForAimState(Context) == EPDAimTraceOrigin::SourceViewPoint &&
			OriginOffset.IsNearlyZero()))
	{
		return false;
	}

	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(PDAimShotObstruction), true);
	PDTargetingCollision::AddIgnoredSourceActors(
		QueryParams, *Context.SourceActor, Context.SourceObject);

	FVector Start;
	FVector End;
	if (!ResolveTrace(Context, *World, QueryParams, true, Start, End))
	{
		return false;
	}

	// 발사 판정과 같이 표면 너머까지 조금 더 본다. 겨눈 표면에 닿은 것과 그 앞에서 막힌 것을 가린다.
	const FVector ProbeEnd =
		End + (End - Start).GetSafeNormal() * PDAimLineTraceTargeting::SurfaceProbeDistance;
	FHitResult Hit;
	if (!World->LineTraceSingleByChannel(Hit, Start, ProbeEnd, ShotChannel, QueryParams) ||
		FVector::DistSquared(Hit.ImpactPoint, End) <=
			FMath::Square(PDAimLineTraceTargeting::SurfaceProbeDistance))
	{
		return false;
	}

	// 대상에 먼저 맞으면 가림이 아니라 명중이다.
	if (IsTargetHit(Hit, FCollisionObjectQueryParams(TargetObjectTypes)))
	{
		return false;
	}

	OutObstruction = Hit;
	return true;
}

bool UPDAimLineTraceTargeting::IsTargetHit(
	const FHitResult& Hit,
	const FCollisionObjectQueryParams& TargetObjects) const
{
	const AActor* HitActor = Hit.GetActor();
	return IsValid(HitActor) &&
		PDTargetingCollision::IsTargetObjectType(Hit.GetComponent(), TargetObjects) &&
		(!TargetActorClass || HitActor->IsA(TargetActorClass));
}

EPDAimTraceOrigin UPDAimLineTraceTargeting::ResolveOriginForAimState(
	const FPDActionTargetingContext& Context) const
{
	const IPDAimStateProvider* AimProvider =
		Cast<IPDAimStateProvider>(Context.SourceActor);
	if (!AimProvider)
	{
		return TraceOrigin;
	}

	const EPDAimTraceOrigin* Override =
		OriginByAimState.Find(AimProvider->GetAimState());
	return Override ? *Override : TraceOrigin;
}

bool UPDAimLineTraceTargeting::ResolveAimPoint(
	const FPDActionTargetingContext& Context,
	const UWorld& World,
	const FCollisionQueryParams& QueryParams,
	const bool bPreview,
	FVector& OutViewStart,
	FRotator& OutAimRotation,
	FVector& OutAimPoint) const
{
	AActor* SourceActor = Context.SourceActor;
	if (!SourceActor)
	{
		return false;
	}

	// 3인칭 카메라는 캐릭터 뒤 위쪽에 있다. Controller 시점을 써야
	// 화면 중앙이 가리키는 지점과 판정이 일치한다.
	PDViewPoint::GetActorViewPoint(*SourceActor, OutViewStart, OutAimRotation);
	const FVector AimDirection = OutAimRotation.Vector();

	// 카메라와 사수 사이에 있는 것(뒤에 선 사람 등)은 겨눈 대상이 아니다. 시선 위에서
	// 사수의 몸과 같은 깊이부터 잰다. 시점이 사수의 몸 안이면(1인칭 조준 카메라, AI 눈높이)
	// 그 사이에 아무것도 없으므로 시점에서 바로 잰다. 아래를 볼 때 시작점이 앞으로 밀리지 않는다.
	if (!PDAimLineTraceTargeting::IsInsideShooterBody(*SourceActor, OutViewStart))
	{
		const float BodyDepth = FMath::Max(
			0.0f,
			FVector::DotProduct(SourceActor->GetActorLocation() - OutViewStart, AimDirection));
		OutViewStart += AimDirection * BodyDepth;
	}
	// 몸 깊이 보정은 원래 시선으로 한다. 퍼짐 때문에 시작점이 흔들려 카메라와
	// 사수 사이의 물체를 다시 맞히지 않도록, 보정 후 발마다 방향만 한 번 뽑는다.
	const float SpreadHalfAngle = bPreview ? 0.0f : GetSpreadHalfAngleDegrees(SourceActor);
	const FVector ShotDirection = SpreadHalfAngle > 0.0f
		? FMath::VRandCone(AimDirection, FMath::DegreesToRadians(SpreadHalfAngle))
		: AimDirection;
	const FVector ViewEnd = OutViewStart + ShotDirection * TraceDistance;

	// 2단계와 같은 채널로 찾는다. 다르면 조준점이 대상의 몸을 지나쳐 뒤에 잡혀서,
	// 총구에서 쏜 탄이 대상을 비껴간다. 아무것도 맞지 않으면 사거리 끝이 조준점이다.
	const ECollisionChannel ShotChannel =
		UEngineTypes::ConvertToCollisionChannel(ShotTraceChannel.GetValue());
	FHitResult ViewHit;
	const bool bViewHit = ShotChannel < ECC_MAX &&
		World.LineTraceSingleByChannel(
			ViewHit, OutViewStart, ViewEnd, ShotChannel, QueryParams);
	OutAimPoint = bViewHit ? ViewHit.ImpactPoint : ViewEnd;
	return !OutViewStart.ContainsNaN() && !OutAimPoint.ContainsNaN();
}

bool UPDAimLineTraceTargeting::ResolveTrace(
	const FPDActionTargetingContext& Context,
	const UWorld& World,
	const FCollisionQueryParams& QueryParams,
	const bool bPreview,
	FVector& OutStart,
	FVector& OutEnd) const
{
	AActor* SourceActor = Context.SourceActor;
	FVector ViewStart;
	FRotator AimRotation;
	FVector AimPoint;
	if (!SourceActor ||
		!ResolveAimPoint(Context, World, QueryParams, bPreview, ViewStart, AimRotation, AimPoint))
	{
		return false;
	}

	// 1단계에서 퍼짐까지 적용한 조준점으로 2단계 판정을 쏜다. 총구 판정이나
	// 트레이서에서 방향을 다시 뽑으면 보이는 궤적과 피해 위치가 달라진다.
	OutStart = ViewStart;
	switch (ResolveOriginForAimState(Context))
	{
	case EPDAimTraceOrigin::SourceViewPoint:
		break;

	case EPDAimTraceOrigin::ItemSocket:
		{
			const UPDAbilitySourceComponent* SourceComponent =
				Cast<UPDAbilitySourceComponent>(Context.SourceObject);
			const APDWorldItemActor* ItemActor = SourceComponent
				? Cast<APDWorldItemActor>(SourceComponent->GetOwner())
				: nullptr;
			const UMeshComponent* ItemMesh = ItemActor
				? ItemActor->GetItemMesh()
				: nullptr;
			if (ItemMesh && ItemMesh->DoesSocketExist(ItemSocketName))
			{
				// 대상에 바짝 붙으면 총구가 조준점보다 앞에 나간다. 총구에서 쏘면 조준점을
				// 향해 뒤로 쏘게 되므로 이때는 시점 기준으로 쏜다.
				const FVector MuzzleLocation = ItemMesh->GetSocketLocation(ItemSocketName);
				if (FVector::DotProduct(AimPoint - MuzzleLocation, AimRotation.Vector()) > 0.0f)
				{
					OutStart = MuzzleLocation;
				}
				break;
			}

			// 소켓이 없다고 발사를 막지는 않는다. 검증용 메시에는 총구 소켓이
			// 없는 경우가 흔하므로 시점 기준으로 내려서 쏜다.
			if (!bPreview)
			{
				UE_LOG(
					LogPDTargeting,
					Warning,
					TEXT("'%s'에 소켓 '%s'가 없어 시점 기준으로 대체합니다."),
					*GetNameSafe(ItemActor),
					*ItemSocketName.ToString());
			}
			break;
		}

	case EPDAimTraceOrigin::SourceActor:
	default:
		OutStart = SourceActor->GetActorLocation();
		break;
	}

	OutStart += AimRotation.RotateVector(OriginOffset);
	OutEnd = AimPoint;
	return !OutStart.ContainsNaN() && !OutEnd.ContainsNaN();
}
