#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "AI/PDAIAim.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "GameFramework/Character.h"
#include "Tests/PDTestWorldUtils.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDAIAimTest, "PADO.AI.Aim.VisibleBody",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPDAIAimTest::RunTest(const FString& Parameters)
{
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	ON_SCOPE_EXIT { PDTestWorldUtils::DestroyTestWorld(World); };
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	auto* Observer = World->SpawnActor<ACharacter>(Spawn);
	auto* Target = World->SpawnActor<ACharacter>(Spawn);
	Target->SetActorLocation(FVector(1000, 0, 100));
	const FVector Standing = PDAIAim::GetPoint(*Target, NAME_None);
	TestTrue(TEXT("Fallback is above capsule centre"), Standing.Z > Target->GetActorLocation().Z);
	Target->GetCapsuleComponent()->SetCapsuleHalfHeight(50.f);
	TestTrue(TEXT("Fallback follows capsule height"), PDAIAim::GetPoint(*Target, NAME_None).Z < Standing.Z);
	auto* Mesh = LoadObject<USkeletalMesh>(nullptr,
		TEXT("/Game/PADO/MHC/Hunter/MHC_Hunter/Body/SKM_MHC_Hunter_BodyMesh.SKM_MHC_Hunter_BodyMesh"));
	if (!TestNotNull(TEXT("MetaHuman body for pose-based aiming"), Mesh)) return false;
	Target->GetMesh()->SetSkeletalMesh(Mesh);
	Target->GetMesh()->RefreshBoneTransforms();
	const FName Bone = PDAIAim::SelectBone(*Observer, *Target);
	TestFalse(TEXT("Visible body selects an existing bone"), Bone.IsNone());
	TestTrue(TEXT("Aim uses actual bone position"), PDAIAim::GetPoint(*Target, Bone).Equals(Target->GetMesh()->GetSocketLocation(Bone)));
	const FVector Before = PDAIAim::GetPoint(*Target, Bone);
	Target->AddActorWorldOffset(FVector(0, 200, 0));
	TestTrue(TEXT("Same selected bone follows target without reselection"),
		PDAIAim::GetPoint(*Target, Bone).Equals(Before + FVector(0, 200, 0)));
	auto* Wall = World->SpawnActor<AActor>();
	auto* Box = NewObject<UBoxComponent>(Wall);
	Wall->SetRootComponent(Box);
	Box->SetBoxExtent(FVector(20, 1000, 1000));
	Box->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Box->SetCollisionResponseToAllChannels(ECR_Block);
	Box->RegisterComponent();
	Wall->SetActorLocation(FVector(500, 0, 100));
	TestTrue(TEXT("Fully covered bones are excluded"), PDAIAim::SelectBone(*Observer, *Target).IsNone());
	TestTrue(TEXT("Missing bone uses safe body-height fallback"),
		PDAIAim::GetPoint(*Target, TEXT("missing_bone")).Equals(PDAIAim::GetPoint(*Target, NAME_None)));
	return true;
}
#endif
