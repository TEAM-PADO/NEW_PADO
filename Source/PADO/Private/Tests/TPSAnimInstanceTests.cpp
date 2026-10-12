#if WITH_DEV_AUTOMATION_TESTS

#include "TPSAnimInstance.h"
#include "TPSCharacterMovementComponent.h"

#include "Components/SkeletalMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Item/Component/PDHeldItemComponent.h"
#include "Item/Definition/PDItemDefinition.h"
#include "Item/PDWorldItemActor.h"
#include "Item/Tag/PDItemGameplayTags.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Tests/PDCharacterTestUtils.h"
#include "Tests/PDTestWorldUtils.h"
#include "UObject/UnrealType.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTPSAnimInstanceHeldPoseTest,
	"PADO.TPS.Animation.HeldPose",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTPSAnimInstanceHeldPoseTest::RunTest(const FString& Parameters)
{
	const FEnumProperty* Property = FindFProperty<FEnumProperty>(UTPSAnimInstance::StaticClass(), TEXT("HeldPose"));
	if (!TestNotNull(TEXT("AnimBP inherits HeldPose"), Property)) return false;
	TestTrue(TEXT("AnimBP can read HeldPose"), Property->HasAllPropertyFlags(CPF_BlueprintVisible | CPF_BlueprintReadOnly));
	TestEqual(TEXT("HeldPose uses the item presentation enum"), Property->GetEnum(), StaticEnum<EPDHeldPose>());

	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	if (!TestNotNull(TEXT("Create test world"), World)) return false;
	ON_SCOPE_EXIT { PDTestWorldUtils::DestroyTestWorld(World); };
	ATPSCharacterBase* Character = PDCharacterTestUtils::SpawnPlayerCharacter(World);
	if (!TestNotNull(TEXT("Spawn character"), Character)
		|| !TestTrue(TEXT("Configure hand attachment"), PDCharacterTestUtils::ConfigureHolderSocket(Character))) return false;

	UTPSAnimInstance* Anim = NewObject<UTPSAnimInstance>(Character->GetMesh());
	Anim->NativeInitializeAnimation();
	Anim->NativeUpdateAnimation(1.f / 60.f);
	TestEqual(TEXT("Empty hands use Default"), Anim->HeldPose, EPDHeldPose::Default);

	UPDHeldItemComponent* Hand = Character->GetHeldItemComponent();
	auto PickUp = [&](EPDHeldPose Pose)
	{
		APDWorldItemActor* Item = World->SpawnActor<APDWorldItemActor>();
		if (!TestNotNull(TEXT("Spawn held item"), Item)) return static_cast<APDWorldItemActor*>(nullptr);
		UPDItemDefinition* Definition = NewObject<UPDItemDefinition>(Item);
		Definition->ItemId = TAG_PD_Item_Id_Weapon_AssaultRifle;
		Definition->Presentation.StaticMesh = NewObject<UStaticMesh>(Definition);
		Definition->Presentation.bSimulatePhysicsInWorld = false;
		Definition->Presentation.HeldPose = Pose;
		if (!TestTrue(TEXT("Initialize item"), Item->InitializeItem(Definition))
			|| !TestTrue(TEXT("Pick up item"), Hand->TryPickUp(Item))) return static_cast<APDWorldItemActor*>(nullptr);
		Anim->NativeUpdateAnimation(1.f / 60.f);
		return Item;
	};

	APDWorldItemActor* First = PickUp(EPDHeldPose::TwoHanded);
	if (!First) return false;
	TestEqual(TEXT("Pickup supplies the item's pose"), Anim->HeldPose, EPDHeldPose::TwoHanded);
	Character->StartShouldering();
	Anim->NativeUpdateAnimation(1.f / 60.f);
	TestTrue(TEXT("Shouldering releases the root rotation offset"), Anim->TPSGetOffsetRootRotationMode() == EOffsetRootBoneMode::Release);
	TestEqual(TEXT("Shouldering blends out root rotation in 0.05 seconds"), Anim->TPSGetOffsetRootRotationHalfLife(), 0.05);
	TestEqual(TEXT("Shouldering uses the raised-weapon turn rate"), Character->GetTPSMovement()->RotationRate.Yaw, 1440.0);
	Character->ToggleAiming();
	Anim->NativeUpdateAnimation(1.f / 60.f);
	TestTrue(TEXT("Switching from shouldered to aiming keeps root rotation released"), Anim->TPSGetOffsetRootRotationMode() == EOffsetRootBoneMode::Release);
	Character->ToggleAiming();
	Anim->NativeUpdateAnimation(1.f / 60.f);
	TestTrue(TEXT("Releasing aim restores accumulated root rotation"), Anim->TPSGetOffsetRootRotationMode() == EOffsetRootBoneMode::Accumulate);
	TestEqual(TEXT("Releasing aim restores the original root rotation half-life"), Anim->TPSGetOffsetRootRotationHalfLife(), 0.1);
	TestEqual(TEXT("Releasing aim restores the original body turn rate"), Character->GetTPSMovement()->RotationRate.Yaw, 540.0);
	if (!TestTrue(TEXT("Drop first item"), Hand->DropHeldItem(First->GetActorTransform(), FVector::ZeroVector))) return false;
	Anim->NativeUpdateAnimation(1.f / 60.f);
	TestEqual(TEXT("Drop clears the previous pose"), Anim->HeldPose, EPDHeldPose::Default);

	APDWorldItemActor* Second = PickUp(EPDHeldPose::Heavy);
	if (!Second) return false;
	TestEqual(TEXT("A different item replaces the previous pose"), Anim->HeldPose, EPDHeldPose::Heavy);
	Anim->NativeInitializeAnimation();
	TestEqual(TEXT("Reinitialization clears cached pose"), Anim->HeldPose, EPDHeldPose::Default);
	Anim->NativeUpdateAnimation(1.f / 60.f);
	TestEqual(TEXT("Update restores the current item's pose"), Anim->HeldPose, EPDHeldPose::Heavy);
	Second->Destroy();
	Anim->NativeUpdateAnimation(1.f / 60.f);
	TestEqual(TEXT("Item destruction clears the pose"), Anim->HeldPose, EPDHeldPose::Default);

	UTPSAnimInstance* Preview = NewObject<UTPSAnimInstance>(NewObject<USkeletalMeshComponent>());
	Preview->HeldPose = EPDHeldPose::Heavy;
	Preview->NativeUpdateAnimation(1.f / 60.f);
	TestEqual(TEXT("An ownerless preview clears cached pose"), Preview->HeldPose, EPDHeldPose::Default);
	return true;
}

#endif
