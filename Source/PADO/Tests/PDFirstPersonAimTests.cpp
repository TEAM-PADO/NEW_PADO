#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Animation/AnimSequence.h"
#include "PADO/Character/PDFirstPersonAimComponent.h"
#include "PADO/Item/Trait/PDItemFirstPersonAimTrait.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDFirstPersonAimSightAlignmentTest,
	"PADO.Character.FirstPersonAim.SightAlignment",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDFirstPersonAimSightAlignmentTest::RunTest(const FString& Parameters)
{
	// 리그 애니메이션이 조준기를 어디에 두든, 리그를 놓은 뒤에는 조준기가 시선 위에서 정면을 본다.
	const TArray<FTransform> SightsInRig = {
		FTransform::Identity,
		FTransform(FRotator(0.0f, 90.0f, 0.0f), FVector(20.0f, -5.0f, 150.0f)),
		FTransform(FRotator(12.0f, -30.0f, 7.0f), FVector(-3.0f, 40.0f, 120.0f)),
	};
	const FTransform ViewTransform(FRotator(-20.0f, 135.0f, 0.0f), FVector(100.0f, -200.0f, 160.0f));
	for (const FTransform& SightInRig : SightsInRig)
	{
		const FTransform RigWorld = UPDFirstPersonAimComponent::MakeRigFromView(SightInRig, 10.0f) * ViewTransform;
		const FTransform SightWorld = SightInRig * RigWorld;
		const FVector SightInView = ViewTransform.InverseTransformPosition(SightWorld.GetLocation());
		TestEqual(TEXT("조준기는 시선 위 10cm 앞에 있다."), SightInView, FVector(10.0, 0.0, 0.0), 0.01);
		TestTrue(TEXT("조준기의 X축이 시선 방향이다."),
			FVector::DotProduct(SightWorld.GetUnitAxis(EAxis::X), ViewTransform.GetUnitAxis(EAxis::X)) > 0.9999);
		// 시선 방향으로 뻗은 점도 화면 중앙에 있다. 조준기가 가리키는 곳이 탄이 나가는 곳이다.
		const FVector Ahead = ViewTransform.InverseTransformPosition(SightWorld.TransformPosition(FVector(500.0, 0.0, 0.0)));
		TestEqual(TEXT("조준선 위의 점은 화면 중앙에 있다."), FVector(0.0, Ahead.Y, Ahead.Z), FVector::ZeroVector, 0.01);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDFirstPersonAimTraitValidationTest,
	"PADO.Item.Trait.FirstPersonAim.Validation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDFirstPersonAimTraitValidationTest::RunTest(const FString& Parameters)
{
	UPDItemFirstPersonAimTrait* Trait = NewObject<UPDItemFirstPersonAimTrait>(GetTransientPackage());
	FString Error;
	TestTrue(TEXT("막 넣은 빈 Trait은 저장을 막지 않는다."), Trait->Validate(Error));

	USkeletalMesh* Rig = NewObject<USkeletalMesh>(Trait);
	UAnimSequence* Idle = NewObject<UAnimSequence>(Trait);
	UStaticMesh* Sight = NewObject<UStaticMesh>(Trait);
	Trait->RigMesh = Rig;
	TestFalse(TEXT("리그만 있으면 대기 동작이 없어 동작하지 않는다."), Trait->Validate(Error));
	Trait->IdleAnimation = Idle;
	TestFalse(TEXT("조준기 소켓이 없으면 화면 중앙을 맞출 수 없다."), Trait->Validate(Error));
	Trait->SightSocketName = TEXT("Sight");
	TestTrue(TEXT("리그·대기 동작·조준기 소켓이 있으면 유효하다."), Trait->Validate(Error));

	FPDFirstPersonAimPart& Part = Trait->Parts.AddDefaulted_GetRef();
	Part.Mesh = Sight;
	TestFalse(TEXT("붙일 소켓이 없는 부품은 거절한다."), Trait->Validate(Error));
	Part.SocketName = TEXT("Rear_SightSocket");
	TestTrue(TEXT("메시와 소켓이 있는 부품은 유효하다."), Trait->Validate(Error));

	TArray<FSoftObjectPath> Paths;
	Trait->GatherAssetPaths(Paths);
	TestEqual(TEXT("비운 선택 동작은 불러오지 않는다(리그·대기·부품)."), Paths.Num(), 3);
	return true;
}

#endif
