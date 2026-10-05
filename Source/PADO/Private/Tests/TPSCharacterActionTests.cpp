#if WITH_DEV_AUTOMATION_TESTS

#include "TPSAnimationProfile.h"
#include "TPSCharacterBase.h"
#include "TPSCharacterMovementComponent.h"

#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#if WITH_EDITOR
#include "Animation/AnimData/IAnimationDataController.h"
#include "Animation/Skeleton.h"
#endif
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"

#include <limits>

namespace TPSActionTests
{
	/** A real authority actor/world, without a visual mesh or project asset dependencies. */
	struct FFixture
	{
		FTestWorldWrapper World;
		ATPSCharacterBase* Character = nullptr;
		UTPSAnimationProfile* Profile = nullptr;

		bool Initialize(FAutomationTestBase& Test)
		{
			if (!Test.TestTrue(TEXT("Create a temporary game world"), World.CreateTestWorld(EWorldType::Game))
				|| !Test.TestTrue(TEXT("Begin play in the temporary world"), World.BeginPlayInTestWorld()))
			{
				World.ForwardErrorMessages(&Test);
				return false;
			}
			FActorSpawnParameters SpawnParameters;
			SpawnParameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			SpawnParameters.ObjectFlags |= RF_Transient;
			Character = World.GetTestWorld()->SpawnActor<ATPSCharacterBase>(
				FVector::ZeroVector, FRotator::ZeroRotator, SpawnParameters);
			if (!Test.TestNotNull(TEXT("Spawn a native TPS character"), Character))
			{
				return false;
			}
			Character->SetActorTickEnabled(false);
			Character->GetTPSMovement()->SetComponentTickEnabled(false);
			Profile = NewObject<UTPSAnimationProfile>(Character);
			return Test.TestTrue(TEXT("Test character has authority"), Character->HasAuthority());
		}

		UAnimMontage* AddAction(FName Name, float Length = 1.f, float Rate = 1.f)
		{
			UAnimMontage* Montage = NewObject<UAnimMontage>(Profile);
			Montage->SetCompositeLength(Length);
			FTPSMontageDefinition Definition;
			Definition.Montage = Montage;
			Definition.PlayRate = Rate;
			Definition.bFullBody = true;
			Profile->Actions.Add(Name, Definition);
			return Montage;
		}

		void Advance(float Seconds)
		{
			// Small steps exercise real world timers without running editor frames or sleeping.
			while (Seconds > 0.f)
			{
				const float Step = FMath::Min(Seconds, 0.05f);
				World.TickTestWorld(Step);
				Seconds -= Step;
			}
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTPSCharacterActionLifecycleTest,
	"PADO.TPS.Actions.Lifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTPSCharacterActionLifecycleTest::RunTest(const FString& Parameters)
{
	TPSActionTests::FFixture Fixture;
	if (!Fixture.Initialize(*this)) return false;
	Fixture.AddAction(TEXT("Short"), 0.25f);
	Fixture.AddAction(TEXT("Long"), 1.f);
	Fixture.AddAction(TEXT("DoubleRateScale"), 1.f)->RateScale = 2.f;
	TestTrue(TEXT("Assign action profile"), Fixture.Character->SetAnimationProfile(Fixture.Profile));

	const int32 FirstToken = Fixture.Character->PlayAnimationAction(TEXT("Short"));
	if (!TestTrue(TEXT("A valid action returns a nonzero token"), FirstToken > 0)) return false;
	TestTrue(TEXT("Action state works without an AnimInstance"), Fixture.Character->IsFullBodyActionActive());
	TestFalse(TEXT("A mismatched token cannot cancel the action"), Fixture.Character->CancelAnimationAction(FirstToken + 1));
	TestTrue(TEXT("Rejected cancellation leaves the action active"), Fixture.Character->IsFullBodyActionActive());
	Fixture.Advance(0.05f);

	const int32 ReplacementToken = Fixture.Character->PlayAnimationAction(TEXT("Long"));
	TestTrue(TEXT("Replacing an active action creates a new token"), ReplacementToken > FirstToken);
	Fixture.Advance(0.4f);
	TestTrue(TEXT("The replaced action's timeout cannot finish the replacement"), Fixture.Character->IsFullBodyActionActive());
	TestFalse(TEXT("A stale cancellation cannot cancel the replacement"), Fixture.Character->CancelAnimationAction(FirstToken));
	TestTrue(TEXT("The replacement's own token cancels it"), Fixture.Character->CancelAnimationAction(ReplacementToken));
	TestFalse(TEXT("Cancellation clears action state"), Fixture.Character->IsFullBodyActionActive());
	TestFalse(TEXT("Repeated cancellation is rejected"), Fixture.Character->CancelAnimationAction(ReplacementToken));

	const int32 NaturalEndToken = Fixture.Character->PlayAnimationAction(TEXT("Short"));
	TestTrue(TEXT("A later action obtains a fresh token"), NaturalEndToken > ReplacementToken);
	Fixture.Advance(0.5f);
	TestFalse(TEXT("The server timer naturally ends a presentation without an AnimInstance"), Fixture.Character->IsFullBodyActionActive());
	TestFalse(TEXT("An already finished action cannot be canceled again"), Fixture.Character->CancelAnimationAction(NaturalEndToken));

	const int32 ScaledToken = Fixture.Character->PlayAnimationAction(TEXT("DoubleRateScale"));
	if (!TestTrue(TEXT("A positive montage RateScale is supported"), ScaledToken > 0)) return false;
	Fixture.Advance(0.3f);
	TestTrue(TEXT("RateScale 2 does not finish before half the montage duration"), Fixture.Character->IsFullBodyActionActive());
	Fixture.Advance(0.35f);
	TestFalse(TEXT("RateScale 2 finishes after half, rather than the entire, montage duration"), Fixture.Character->IsFullBodyActionActive());
	TestFalse(TEXT("The scaled action's token is finished"), Fixture.Character->CancelAnimationAction(ScaledToken));
	Fixture.World.ForwardErrorMessages(this);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTPSCharacterActionValidationTest,
	"PADO.TPS.Actions.Validation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTPSCharacterActionValidationTest::RunTest(const FString& Parameters)
{
	TPSActionTests::FFixture Fixture;
	if (!Fixture.Initialize(*this)) return false;
	TestEqual(TEXT("An action without a profile is rejected"), Fixture.Character->PlayAnimationAction(TEXT("Valid")), 0);
	TestFalse(TEXT("A pulse without a profile is rejected"), Fixture.Character->PlayAnimationPulse(TEXT("Valid")));
	Fixture.AddAction(TEXT("Valid"));
	Fixture.AddAction(TEXT("ZeroRate"), 1.f, 0.f);
	Fixture.AddAction(TEXT("NegativeRate"), 1.f, -1.f);
	Fixture.AddAction(TEXT("NotANumberRate"), 1.f, std::numeric_limits<float>::quiet_NaN());
	Fixture.AddAction(TEXT("InfiniteRate"), 1.f, std::numeric_limits<float>::infinity());
	Fixture.AddAction(TEXT("ZeroRateScale"))->RateScale = 0.f;
	Fixture.AddAction(TEXT("NotANumberRateScale"))->RateScale = std::numeric_limits<float>::quiet_NaN();
	UAnimMontage* LoopingMontage = Fixture.AddAction(TEXT("Looping"));
	LoopingMontage->CompositeSections.Reset();
	FCompositeSection& LoopingSection = LoopingMontage->CompositeSections.AddDefaulted_GetRef();
	LoopingSection.SectionName = TEXT("Loop");
	LoopingSection.NextSectionName = TEXT("Loop");
	Fixture.Profile->Actions.Add(TEXT("MissingMontage"), FTPSMontageDefinition());
	UAnimMontage* RootMotionMontage = Fixture.AddAction(TEXT("RootMotion"));
	UAnimSequence* RootMotionSequence = NewObject<UAnimSequence>(RootMotionMontage);
#if WITH_EDITOR
	// SetAnimReference queries the editor data model's length, so initialize the
	// sequence as the engine factory does before attaching it to the montage.
	RootMotionSequence->SetSkeleton(NewObject<USkeleton>(RootMotionSequence));
	RootMotionSequence->GetController().InitializeModel();
	RootMotionSequence->GetController().SetNumberOfFrames(1, false);
#endif
	RootMotionSequence->bEnableRootMotion = true;
	FSlotAnimationTrack& RootMotionTrack = RootMotionMontage->SlotAnimTracks.AddDefaulted_GetRef();
	RootMotionTrack.AnimTrack.AnimSegments.AddDefaulted_GetRef().SetAnimReference(RootMotionSequence);
	if (!TestTrue(TEXT("The root-motion fixture exercises the montage's real root-motion query"), RootMotionMontage->HasRootMotion())) return false;
	Fixture.Character->SetAnimationProfile(Fixture.Profile);

	const int32 ActiveToken = Fixture.Character->PlayAnimationAction(TEXT("Valid"));
	if (!TestTrue(TEXT("Start a valid action before invalid requests"), ActiveToken > 0)) return false;
	const FName InvalidActions[] = {
		TEXT("MissingAction"), TEXT("MissingMontage"), TEXT("ZeroRate"), TEXT("NegativeRate"),
		TEXT("NotANumberRate"), TEXT("InfiniteRate"), TEXT("RootMotion"),
		TEXT("ZeroRateScale"), TEXT("NotANumberRateScale"), TEXT("Looping")
	};
	for (const FName InvalidAction : InvalidActions)
	{
		TestEqual(FString::Printf(TEXT("Reject invalid action %s"), *InvalidAction.ToString()),
			Fixture.Character->PlayAnimationAction(InvalidAction), 0);
		TestTrue(TEXT("A rejected request does not interrupt the current action"), Fixture.Character->IsFullBodyActionActive());
	}
	TestTrue(TEXT("The original token remains usable after rejected requests"), Fixture.Character->CancelAnimationAction(ActiveToken));
	TestFalse(TEXT("A valid full-body definition cannot be used as an unreliable pulse"), Fixture.Character->PlayAnimationPulse(TEXT("Valid")));
	for (const FName InvalidAction : InvalidActions)
	{
		// Exercise each validation rule rather than the separate full-body pulse restriction.
		if (FTPSMontageDefinition* Definition = Fixture.Profile->Actions.Find(InvalidAction))
		{
			Definition->bFullBody = false;
		}
		TestFalse(FString::Printf(TEXT("Reject invalid pulse %s"), *InvalidAction.ToString()),
			Fixture.Character->PlayAnimationPulse(InvalidAction));
	}
	Fixture.World.ForwardErrorMessages(this);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTPSCharacterProfileReplacementTest,
	"PADO.TPS.Actions.ProfileReplacement",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTPSCharacterProfileReplacementTest::RunTest(const FString& Parameters)
{
	TPSActionTests::FFixture Fixture;
	if (!Fixture.Initialize(*this)) return false;
	Fixture.AddAction(TEXT("Reload"));
	Fixture.Character->SetAnimationProfile(Fixture.Profile);
	const int32 OldProfileToken = Fixture.Character->PlayAnimationAction(TEXT("Reload"));
	if (!TestTrue(TEXT("Start an action from the old profile"), OldProfileToken > 0)) return false;

	TestTrue(TEXT("Assigning the same profile succeeds"), Fixture.Character->SetAnimationProfile(Fixture.Profile));
	TestTrue(TEXT("Assigning the same profile preserves the current action"), Fixture.Character->IsFullBodyActionActive());
	UTPSAnimationProfile* ReplacementProfile = NewObject<UTPSAnimationProfile>(Fixture.Character);
	TestTrue(TEXT("Switching profiles succeeds"), Fixture.Character->SetAnimationProfile(ReplacementProfile));
	TestEqual(TEXT("The new profile becomes current"), Fixture.Character->GetAnimationProfile(), ReplacementProfile);
	TestFalse(TEXT("A profile switch interrupts the old full-body action"), Fixture.Character->IsFullBodyActionActive());
	TestFalse(TEXT("The old action token is no longer cancellable"), Fixture.Character->CancelAnimationAction(OldProfileToken));
	TestEqual(TEXT("Actions from the old profile are not available on the new profile"), Fixture.Character->PlayAnimationAction(TEXT("Reload")), 0);

	Fixture.Character->SetAnimationProfile(Fixture.Profile);
	const int32 NewToken = Fixture.Character->PlayAnimationAction(TEXT("Reload"));
	TestTrue(TEXT("Returning to a profile produces a fresh action token"), NewToken > OldProfileToken);
	TestTrue(TEXT("Clearing the profile is allowed"), Fixture.Character->SetAnimationProfile(nullptr));
	TestNull(TEXT("The profile has been cleared"), Fixture.Character->GetAnimationProfile());
	TestFalse(TEXT("Clearing the profile also cancels its action"), Fixture.Character->IsFullBodyActionActive());
	Fixture.Advance(1.2f);
	TestFalse(TEXT("Old timers cannot reactivate an action after a profile is cleared"), Fixture.Character->IsFullBodyActionActive());
	Fixture.World.ForwardErrorMessages(this);
	return true;
}

#endif
