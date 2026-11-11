#include "PADO/AbilitySystem/Fragment/PDReportNoiseFragment.h"

#include "Components/ActorComponent.h"
#include "Components/SceneComponent.h"
#include "GameFramework/Actor.h"
#include "GameFramework/GameplayMessageSubsystem.h"
#include "GameFramework/Pawn.h"
#include "PADO/AI/Noise/PDNoiseMessage.h"
#include "Perception/AIPerceptionSystem.h"
#include "Perception/AISense_Hearing.h"

UPDReportNoiseFragment::UPDReportNoiseFragment()
{
	ApplicationScope = EPDActionScope::Source;
}

bool UPDReportNoiseFragment::Validate(FString& OutError) const
{
	OutError.Reset();
	if (!FMath::IsFinite(Loudness) || Loudness <= 0.0f ||
		!FMath::IsFinite(MaxRange) || MaxRange < 0.0f)
	{
		OutError = TEXT("소음 크기는 0보다 큰 유한한 값, 거리는 0 이상의 유한한 값이어야 합니다.");
		return false;
	}
	if (LocationMode != EPDNoiseLocationMode::Actor &&
		LocationMode != EPDNoiseLocationMode::SourceObject &&
		LocationMode != EPDNoiseLocationMode::HitLocation)
	{
		OutError = TEXT("소음 위치 방식이 유효하지 않습니다.");
		return false;
	}
	if (LocationMode == EPDNoiseLocationMode::HitLocation && !SocketName.IsNone())
	{
		OutError = TEXT("명중 위치와 소켓 위치는 함께 지정할 수 없습니다.");
		return false;
	}
	return true;
}

bool UPDReportNoiseFragment::SupportsDeferredExecution() const
{
	// Ability 인스턴스를 사용하지 않고 전달받은 문맥만 읽는다.
	return true;
}

bool UPDReportNoiseFragment::CanExecute(
	const FPDActionExecutionContext& Context, FString& OutError) const
{
	OutError.Reset();
	const bool bServerScope = Context.ExecutionScope == EPDActionExecutionScope::Authority ||
		Context.ExecutionScope == EPDActionExecutionScope::ResultsOnly;
	if (!bServerScope || !Context.IsAuthoritative() ||
		!IsValid(Context.SourceActor) || !Context.SourceActor->HasAuthority())
	{
		OutError = TEXT("AI 소음은 서버의 행동 결과 처리에서만 발생시킬 수 있습니다.");
		return false;
	}
	if (!Validate(OutError))
	{
		return false;
	}
	FVector Location;
	if (!ResolveNoiseLocation(Context, Location))
	{
		OutError = TEXT("소음 발생 위치나 요청한 소켓·명중 결과가 유효하지 않습니다.");
		return false;
	}
	if (!UAIPerceptionSystem::GetCurrent(Context.SourceActor))
	{
		OutError = TEXT("현재 월드에 AI Perception System이 없습니다.");
		return false;
	}
	return true;
}

bool UPDReportNoiseFragment::Execute(const FPDActionExecutionContext& Context) const
{
	FString Error;
	FVector Location;
	if (!CanExecute(Context, Error) || !ResolveNoiseLocation(Context, Location))
	{
		return false;
	}
	// 발생자는 소리를 낸 행동의 주체다. 행동한 액터가 투사체 같은 Pawn이 아닌 액터면 그 Instigator(던진 사람)다.
	AActor* NoiseInstigator = Context.SourceActor;
	if (!Context.SourceActor->IsA<APawn>() && Context.SourceActor->GetInstigator())
	{
		NoiseInstigator = Context.SourceActor->GetInstigator();
	}
	UAISense_Hearing::ReportNoiseEvent(
		Context.SourceActor, Location, Loudness, NoiseInstigator, MaxRange, NoiseTag);
	// 청각 반응과 별도로 소음을 집계하는 시스템(카르카스 소음 구역 점수)도 받을 수 있게 같은 소음을 메시지로 보낸다.
	if (UGameplayMessageSubsystem::HasInstance(Context.SourceActor))
	{
		FPDNoiseMessage Message;
		Message.Location = Location;
		Message.Instigator = NoiseInstigator;
		Message.NoiseTag = NoiseTag;
		Message.Loudness = Loudness;
		Message.MaxRange = MaxRange;
		UGameplayMessageSubsystem::Get(Context.SourceActor).BroadcastMessage(TAG_PD_Message_AI_Noise, Message);
	}
	return true;
}

bool UPDReportNoiseFragment::ResolveNoiseLocation(
	const FPDActionExecutionContext& Context, FVector& OutLocation) const
{
	if (LocationMode == EPDNoiseLocationMode::HitLocation)
	{
		OutLocation = Context.HitResult.ImpactPoint;
		return Context.bHasHitResult && !OutLocation.ContainsNaN();
	}

	const AActor* Origin = Context.ResolveScopedActor(ApplicationScope);
	if (LocationMode == EPDNoiseLocationMode::SourceObject)
	{
		Origin = Cast<AActor>(Context.EffectSourceObject);
		if (const UActorComponent* Component = Cast<UActorComponent>(Context.EffectSourceObject))
		{
			Origin = Component->GetOwner();
		}
	}
	if (!IsValid(Origin) || !IsValid(Context.SourceActor) ||
		Origin->GetWorld() != Context.SourceActor->GetWorld())
	{
		return false;
	}
	if (SocketName.IsNone())
	{
		OutLocation = Origin->GetActorLocation();
		return !OutLocation.ContainsNaN();
	}

	TInlineComponentArray<USceneComponent*> Components;
	Origin->GetComponents(Components);
	for (const USceneComponent* Component : Components)
	{
		if (IsValid(Component) && Component->DoesSocketExist(SocketName))
		{
			OutLocation = Component->GetSocketLocation(SocketName);
			return !OutLocation.ContainsNaN();
		}
	}
	return false;
}
