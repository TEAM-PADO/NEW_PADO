#include "PDAIUtilityBrainComponent.h"

#include "PDAIUtilityOption.h"
#include "AIController.h"
#include "Engine/World.h"
#include "VisualLogger/VisualLogger.h"

DEFINE_LOG_CATEGORY_STATIC(LogPDAIUtilityBrain, Log, All);

namespace
{
	double RandomUtilitySeconds(const FVector2D& Range)
	{
		const double Min = FMath::Max(0.0, FMath::Min(Range.X, Range.Y));
		const double Max = FMath::Max(Min, FMath::Max(Range.X, Range.Y));
		return FMath::FRandRange(Min, Max);
	}
}

UPDAIUtilityBrainComponent::UPDAIUtilityBrainComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(false);
}

void UPDAIUtilityBrainComponent::OnRegister()
{
	Super::OnRegister();
	Options.Reset();
	GatherOptions(Options);
	Options.RemoveAll([](const TObjectPtr<UPDAIUtilityOption>& Option) { return Option == nullptr; });
}

double UPDAIUtilityBrainComponent::GetTime() const
{
	const UWorld* World = GetWorld();
	return World ? World->GetTimeSeconds() : 0.0;
}

AAIController* UPDAIUtilityBrainComponent::GetAIController() const
{
	return Cast<AAIController>(GetOwner());
}

void UPDAIUtilityBrainComponent::RequestDecision(const bool bUrgent)
{
	bDecisionRequested = true;
	bUrgentRequested = bUrgentRequested || bUrgent;
}

void UPDAIUtilityBrainComponent::Update(const float DeltaSeconds)
{
	const double Time = GetTime();
	if (bDecisionRequested || Time >= NextDecisionTime)
	{
		const bool bUrgent = bUrgentRequested;
		bDecisionRequested = false;
		bUrgentRequested = false;
		Decide(bUrgent);
		ScheduleNextDecision();
	}
	if (!Active) return;
	if (Active->Tick(*this, DeltaSeconds) == EPDAIOptionStatus::Finished)
	{
		UPDAIUtilityOption* Finished = Active;
		Switch(nullptr);
		Finished->CooldownUntil = Time + RandomUtilitySeconds(Finished->CooldownSeconds);
		// 끝난 행동 다음은 같은 프레임에 고른다. 멈춰 선 프레임이 생기지 않게 한다.
		Decide(false);
		ScheduleNextDecision();
		if (Active) Active->Tick(*this, 0.0f);
	}
}

void UPDAIUtilityBrainComponent::ScheduleNextDecision()
{
	NextDecisionTime = GetTime() + RandomUtilitySeconds(DecisionIntervalSeconds);
}

void UPDAIUtilityBrainComponent::Decide(const bool bUrgent)
{
	const double Time = GetTime();
	float Best = 0.0f;
	for (UPDAIUtilityOption* Option : Options)
	{
		if (!Option) continue;
		float Score = FMath::Clamp(Option->Score(*this), 0.0f, 1.0f) * FMath::Max(0.0f, Option->Weight);
		if (Option != Active && Option->CooldownUntil > Time) Score = 0.0f;
		if (Option == Active && Score > 0.0f) Score += Option->Inertia;
		Option->LastScore = Score;
		Best = FMath::Max(Best, Score);
	}
	if (Best <= 0.0f)
	{
		if (Active) Switch(nullptr);
		return;
	}
	// 지금 행동이 아직 유효하고 유지 시간 안이면 바꾸지 않는다. 급한 사건은 후보가 허용할 때만 예외다.
	if (Active && Active->LastScore > 0.0f && Time < CommitUntil && !(bUrgent && Active->bInterruptibleByUrgentEvents))
	{
		return;
	}
	TArray<UPDAIUtilityOption*, TInlineAllocator<12>> Candidates;
	TArray<float, TInlineAllocator<12>> Weights;
	float Total = 0.0f;
	for (UPDAIUtilityOption* Option : Options)
	{
		if (!Option || Option->LastScore <= 0.0f || Option->LastScore < Best - TopChoiceTolerance) continue;
		const float Weight = FMath::Pow(Option->LastScore, SelectionSharpness);
		Candidates.Add(Option);
		Weights.Add(Weight);
		Total += Weight;
	}
	UPDAIUtilityOption* Picked = Candidates.IsEmpty() ? nullptr : Candidates.Last();
	float Roll = FMath::FRand() * Total;
	for (int32 Index = 0; Index < Candidates.Num(); ++Index)
	{
		Roll -= Weights[Index];
		if (Roll <= 0.0f) { Picked = Candidates[Index]; break; }
	}
	if (Picked != Active) Switch(Picked);
}

void UPDAIUtilityBrainComponent::Switch(UPDAIUtilityOption* Next)
{
	if (Active)
	{
		UPDAIUtilityOption* Previous = Active;
		Active = nullptr;
		Previous->End(*this);
	}
	Active = Next;
	ActiveSince = GetTime();
	CommitUntil = Next ? ActiveSince + RandomUtilitySeconds(Next->CommitSeconds) : -1.0;
	if (Next)
	{
		UE_VLOG(GetOwner(), LogPDAIUtilityBrain, Log, TEXT("Begin %s (%s)"), *Next->GetDebugLabel(), *DescribeScores());
		Next->Begin(*this);
	}
}

void UPDAIUtilityBrainComponent::Stop()
{
	Switch(nullptr);
	bDecisionRequested = false;
	bUrgentRequested = false;
}

FString UPDAIUtilityBrainComponent::DescribeScores() const
{
	FString Text;
	for (const UPDAIUtilityOption* Option : Options)
	{
		if (!Option || Option->LastScore <= 0.0f) continue;
		if (!Text.IsEmpty()) Text += TEXT(" ");
		Text += FString::Printf(TEXT("%s%s=%.2f"), Option == Active ? TEXT("*") : TEXT(""), *Option->GetDebugLabel(), Option->LastScore);
	}
	return Text;
}

void UPDAIUtilityBrainComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	Stop();
	Super::EndPlay(EndPlayReason);
}
