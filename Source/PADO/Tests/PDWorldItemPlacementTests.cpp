#if WITH_DEV_AUTOMATION_TESTS

#include "Components/BoxComponent.h"
#include "Components/MeshComponent.h"
#include "Components/SphereComponent.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Pawn.h"
#include "Misc/AutomationTest.h"
#include "PADO/Core/PDCollisionChannels.h"
#include "PADO/Item/Component/PDHeldItemComponent.h"
#include "PADO/Item/PDWorldItemActor.h"
#include "PADO/Tests/PDCharacterTestUtils.h"
#include "PADO/Tests/PDItemTestUtils.h"
#include "PADO/Tests/PDTestWorldUtils.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPDWorldItemGroundPlacementTest,
	"PADO.Inventory.World.GroundPlacement",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDWorldItemGroundPlacementTest::RunTest(const FString& Parameters)
{
	FWorldContext* Context = nullptr;
	UWorld* World = PDTestWorldUtils::CreateInitializedTestWorld(Context);
	if (!TestNotNull(TEXT("World를 만든다."), World))
	{
		return false;
	}

	auto AddBox = [](AActor* Actor, const FVector& Extent, ECollisionChannel ObjectType)
	{
		UBoxComponent* Box = NewObject<UBoxComponent>(Actor);
		Box->SetBoxExtent(Extent);
		Box->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		Box->SetCollisionObjectType(ObjectType);
		Box->SetCollisionResponseToAllChannels(ECR_Block);
		Actor->SetRootComponent(Box);
		Box->RegisterComponent();
		return Box;
	};
	AActor* Floor = World->SpawnActor<AActor>();
	AddBox(Floor, FVector(400.0f, 400.0f, 20.0f), ECC_WorldStatic);
	Floor->SetActorLocation(FVector(0.0f, 0.0f, 15.0f)); // 윗면은 Z=35다.

	// 플레이어와 겹침 볼륨이 바닥 위에 있어도 그 위에 아이템을 놓지 않는다.
	APawn* Pawn = World->SpawnActor<APawn>();
	UBoxComponent* PawnBox = AddBox(Pawn, FVector(20.0f), ECC_WorldDynamic);
	Pawn->SetActorLocation(FVector(0.0f, 0.0f, 180.0f));
	AActor* Trigger = World->SpawnActor<AActor>();
	UBoxComponent* TriggerBox = AddBox(Trigger, FVector(40.0f), ECC_WorldDynamic);
	TriggerBox->SetCollisionResponseToAllChannels(ECR_Overlap);
	Trigger->SetActorLocation(FVector(0.0f, 0.0f, 100.0f));

	UPDItemDefinition* Definition = PDItemTestUtils::MakeHeldItemDefinition(GetTransientPackage(), 12);
	Definition->Presentation.StaticMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	Definition->Presentation.MeshRelativeTransform = FTransform(
		FRotator(20.0f, 30.0f, 15.0f), FVector(12.0f, -8.0f, 45.0f), FVector(0.6f, 0.4f, 0.2f));
	Definition->Presentation.WorldRotationOffset = FRotator(0.0f, 0.0f, 90.0f);
	const FQuat ExpectedWorldRotation = Definition->Presentation.WorldRotationOffset.Quaternion() *
		Definition->Presentation.MeshRelativeTransform.GetRotation();
	// 이전 에셋이 물리를 켜 둔 값도 새 동작을 바꾸지 않아야 한다.
	Definition->Presentation.bSimulatePhysicsInWorld = true;
	Definition->Presentation.WorldCollisionProfile = TEXT("PhysicsActor");
	FPDItemInstance Instance = FPDItemInstance::MakeNew(Definition->ItemId, 1);
	Instance.LoadedAmmo = 4;
	const FTransform Requested(FRotator(0.0f, 35.0f, 0.0f), FVector(0.0f, 0.0f, 300.0f), FVector(1.25f));
	APDWorldItemActor* Item = APDWorldItemActor::SpawnFromInstance(
		World, APDWorldItemActor::StaticClass(), Definition, Instance, Requested);
	if (!TestNotNull(TEXT("스폰한 아이템이 있다."), Item) ||
		!TestNotNull(TEXT("실제 크기를 가진 시험용 메시다."), Definition->Presentation.StaticMesh.Get()))
	{
		PDTestWorldUtils::DestroyTestWorld(World);
		return false;
	}
	USphereComponent* Collision = Cast<USphereComponent>(Item->GetRootComponent());
	UMeshComponent* Mesh = Item->GetItemMesh();
	TestTrue(TEXT("월드에서는 기본 회전에 아이템별 바닥 회전을 추가한다."),
		Mesh->GetRelativeTransform().GetRotation().Equals(ExpectedWorldRotation));
	TestNotNull(TEXT("상호작용 구가 있다."), Collision);
	TestFalse(TEXT("이전 에셋의 설정과 무관하게 물리는 꺼진다."), Collision->IsSimulatingPhysics());
	TestFalse(TEXT("중력은 꺼진다."), Collision->IsGravityEnabled());
	TestEqual(TEXT("상호작용용 Query 충돌만 남긴다."), Collision->GetCollisionEnabled(), ECollisionEnabled::QueryOnly);
	TestEqual(TEXT("플레이어를 막지 않는다."), Collision->GetCollisionResponseToChannel(ECC_Pawn), ECR_Ignore);
	TestEqual(TEXT("탄을 막지 않는다."), Collision->GetCollisionResponseToChannel(PDCollisionChannel::Weapon), ECR_Ignore);
	TestEqual(TEXT("상호작용 탐색에는 보인다."), Collision->GetCollisionResponseToChannel(ECC_Visibility), ECR_Overlap);
	TestTrue(TEXT("ID와 장전 탄을 그대로 잇는다."), Item->GetItemInstance() == Instance);
	TestEqual(TEXT("충돌 구는 지면 위에 놓인다."), Item->GetActorLocation().Z, 60.0, 0.1);
	const FBoxSphereBounds Bounds = Mesh->CalcBounds(Mesh->GetComponentTransform());
	TestEqual(TEXT("원점·회전·스케일이 달라도 메시 아래는 지면에서 1cm다."),
		Bounds.Origin.Z - Bounds.BoxExtent.Z, 36.0, 0.1);

	// 실제 플레이어 충돌체가 통과해도 아이템 위치는 변하지 않는다.
	Pawn->SetActorLocation(FVector(-100.0f, 0.0f, 75.0f));
	FHitResult MovementHit;
	const FVector GroundLocation = Item->GetActorLocation();
	PawnBox->MoveComponent(FVector(200.0f, 0.0f, 0.0f), FQuat::Identity, true, &MovementHit);
	TestFalse(TEXT("플레이어 이동을 막지 않는다."), MovementHit.bBlockingHit);
	TestTrue(TEXT("플레이어가 지나가도 아이템은 움직이지 않는다."), Item->GetActorLocation().Equals(GroundLocation));
	TArray<FHitResult> InteractionHits;
	World->SweepMultiByChannel(InteractionHits, GroundLocation - FVector(100.0f, 0.0f, 0.0f),
		GroundLocation + FVector(100.0f, 0.0f, 0.0f), FQuat::Identity, ECC_Visibility,
		FCollisionShape::MakeSphere(5.0f));
	TestTrue(TEXT("지면에 놓인 뒤에도 상호작용 탐색이 아이템을 찾는다."),
		InteractionHits.ContainsByPredicate([Item](const FHitResult& Hit) { return Hit.GetActor() == Item; }));

	ATPSCharacterBase* Holder = PDCharacterTestUtils::SpawnPlayerCharacter(World);
	if (TestTrue(TEXT("손 소켓을 만든다."), PDCharacterTestUtils::ConfigureHolderSocket(Holder)))
	{
		UPDHeldItemComponent* Hand = Holder->GetHeldItemComponent();
		TestTrue(TEXT("아이템을 손에 든다."), Hand->TryPickUp(Item));
		TestTrue(TEXT("손에서는 원래 메시 변환을 쓴다."),
			Mesh->GetRelativeTransform().Equals(Definition->Presentation.MeshRelativeTransform));
		TestTrue(TEXT("큰 투척 힘을 받아도 지면에 내려놓는다."),
			Hand->DropHeldItem(Requested, FVector(100000.0f, 0.0f, 100000.0f)));
		TestTrue(TEXT("버린 뒤에도 같은 지면 위치다."), Item->GetActorLocation().Equals(GroundLocation, 0.1));
		TestFalse(TEXT("버린 아이템은 물리 운동하지 않는다."), Collision->IsSimulatingPhysics());
		TestTrue(TEXT("버린 뒤에도 인스턴스를 보존한다."), Item->GetItemInstance() == Instance);
		TestTrue(TEXT("다시 버리면 바닥 회전을 한 번만 적용한다."),
			Mesh->GetRelativeTransform().GetRotation().Equals(ExpectedWorldRotation));
		const FBoxSphereBounds DroppedBounds = Mesh->CalcBounds(Mesh->GetComponentTransform());
		TestEqual(TEXT("다시 버린 뒤에도 회전된 메시의 아래를 지면에 맞춘다."),
			DroppedBounds.Origin.Z - DroppedBounds.BoxExtent.Z, 36.0, 0.1);
	}

	// 같은 자리의 다른 아이템을 지면으로 착각하지 않는다.
	APDWorldItemActor* Second = APDWorldItemActor::SpawnFromInstance(
		World, APDWorldItemActor::StaticClass(), Definition, FPDItemInstance::MakeNew(Definition->ItemId, 1), Requested);
	if (TestNotNull(TEXT("같은 자리에 두 번째 아이템을 만든다."), Second))
	{
		TestTrue(TEXT("아이템 위에 쌓이지 않고 같은 지면에 놓인다."), Second->GetActorLocation().Equals(GroundLocation, 0.1));
		Second->SetActorLocation(FVector(0.0f, 0.0f, 500.0f));
		Second->DispatchBeginPlay();
		TestTrue(TEXT("레벨 배치·일반 스폰도 BeginPlay에서 지면에 놓인다."), Second->GetActorLocation().Equals(GroundLocation, 0.1));
		TestTrue(TEXT("BeginPlay에서 다시 배치해도 바닥 회전은 누적되지 않는다."),
			Second->GetItemMesh()->GetRelativeTransform().GetRotation().Equals(ExpectedWorldRotation));
	}

	AActor* Slope = World->SpawnActor<AActor>();
	AddBox(Slope, FVector(200.0f, 200.0f, 20.0f), ECC_WorldDynamic);
	Slope->SetActorLocationAndRotation(FVector(1000.0f, 0.0f, 0.0f), FRotator(0.0f, 0.0f, 20.0f));
	const FVector Normal = Slope->GetActorUpVector();
	APDWorldItemActor* SlopedItem = APDWorldItemActor::SpawnFromInstance(
		World, APDWorldItemActor::StaticClass(), Definition, FPDItemInstance::MakeNew(Definition->ItemId, 1),
		FTransform(FVector(1000.0f, 0.0f, 200.0f)));
	if (TestNotNull(TEXT("동적 오브젝트의 경사면에도 스폰한다."), SlopedItem))
	{
		TestTrue(TEXT("아이템의 위 방향을 경사면에 맞춘다."), SlopedItem->GetActorUpVector().Equals(Normal, 0.01));
		TestTrue(TEXT("경사면에서도 메시의 바닥 회전 설정을 유지한다."),
			SlopedItem->GetItemMesh()->GetRelativeTransform().GetRotation().Equals(ExpectedWorldRotation));
		// 큐브의 실제 모서리로 지면 관통·뜸을 검사한다.
		double Closest = TNumericLimits<double>::Max();
		for (int32 Corner = 0; Corner < 8; ++Corner)
		{
			const FVector Vertex((Corner & 1) ? 50.0 : -50.0, (Corner & 2) ? 50.0 : -50.0, (Corner & 4) ? 50.0 : -50.0);
			const FVector Point = SlopedItem->GetItemMesh()->GetComponentTransform().TransformPosition(Vertex);
			Closest = FMath::Min(Closest, FVector::DotProduct(Point - Slope->GetActorLocation(), Normal) - 20.0);
		}
		TestEqual(TEXT("경사면에서도 메시의 가장 낮은 모서리는 지면에서 1cm다."), Closest, 1.0, 0.1);
	}

	// 회전을 따로 지정하지 않은 기존 아이템은 저작한 기본 자세를 유지한다.
	UPDItemDefinition* UprightDefinition = DuplicateObject<UPDItemDefinition>(Definition, GetTransientPackage());
	UprightDefinition->Presentation.WorldRotationOffset = FRotator::ZeroRotator;
	APDWorldItemActor* UprightItem = APDWorldItemActor::SpawnFromInstance(
		World, APDWorldItemActor::StaticClass(), UprightDefinition,
		FPDItemInstance::MakeNew(UprightDefinition->ItemId, 1), Requested);
	if (TestNotNull(TEXT("바닥 회전이 없는 아이템도 스폰한다."), UprightItem))
	{
		TestTrue(TEXT("바닥 회전이 0이면 기존 메시 회전을 유지한다."),
			UprightItem->GetItemMesh()->GetRelativeTransform().GetRotation().Equals(
				UprightDefinition->Presentation.MeshRelativeTransform.GetRotation()));
	}

	const FVector NoGround(10000.0f, 0.0f, 300.0f);
	APDWorldItemActor* Unsupported = APDWorldItemActor::SpawnFromInstance(
		World, APDWorldItemActor::StaticClass(), Definition, FPDItemInstance::MakeNew(Definition->ItemId, 1), FTransform(NoGround));
	if (TestNotNull(TEXT("지면이 없는 시험 월드에서도 스폰은 유지한다."), Unsupported))
	{
		TestTrue(TEXT("지면이 없으면 요청한 위치를 유지한다."), Unsupported->GetActorLocation().Equals(NoGround));
	}
	PDTestWorldUtils::DestroyTestWorld(World);
	return true;
}

#endif
