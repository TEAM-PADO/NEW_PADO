#if WITH_DEV_AUTOMATION_TESTS

#include "Environment/PDStationScatterActor.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture.h"
#include "Engine/TextureStreamingTypes.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#if WITH_EDITOR
#include "AssetCompilingManager.h"
#include "RenderingThread.h"
#endif

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDStationScatterBoundsTest,
	"PADO.Station.Scatter.TextureStreamingBounds",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPDStationScatterBoundsTest::RunTest(const FString&)
{
	UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr,
		TEXT("/Game/UndergroundTunnel/Meshes/Decals/SM_Decal_ConcreteDebris01a.SM_Decal_ConcreteDebris01a"));
	if (!TestNotNull(TEXT("Existing debris mesh"), Mesh)) return false;
#if WITH_EDITOR
	FAssetCompilingManager::Get().FinishAllCompilation();
	FlushRenderingCommands();
#endif
	const UWorld::InitializationValues Initialization = UWorld::InitializationValues().AllowAudioPlayback(false)
		.CreatePhysicsScene(false).CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false);
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true,
		ERHIFeatureLevel::SM6, &Initialization);
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	APDStationScatterActor* Actor = World->SpawnActor<APDStationScatterActor>();
	UPDStationScatterComponent* Component = Actor->Instances;
	Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Component->SetStaticMesh(Mesh);
	const FTransform First(FRotator(0, 35, 0), FVector(-4000, 0, 0), FVector::OneVector);
	const FTransform Second(FRotator(0, -15, 0), FVector(4000, 0, 0), FVector(3));
	Component->AddInstance(First);
	Component->AddInstance(Second);
	Component->UpdateBounds();
	FStreamingTextureLevelContext Context(EMaterialQualityLevel::High, ERHIFeatureLevel::SM6, false);
	TArray<FStreamingRenderAssetPrimitiveInfo> Infos;
	Component->GetStreamingRenderAssetInfo(Context, Infos);
	UStreamableRenderAsset* Texture = nullptr;
	for (const auto& Info : Infos)
		if (Cast<UTexture>(Info.RenderAsset) && Info.TexelFactor > 0) { Texture = Info.RenderAsset; break; }
	if (!TestNotNull(TEXT("The real material supplies a streamable texture"), Texture)) return false;
	TArray<FStreamingRenderAssetPrimitiveInfo> Pieces;
	for (const auto& Info : Infos) if (Info.RenderAsset == Texture) Pieces.Add(Info);
	if (!TestEqual(TEXT("Each piece contributes its own texture bound"), Pieces.Num(), 2)) return false;
	TestTrue(TEXT("The gap between distant pieces does not become a nearby surface"),
		Pieces[0].Bounds.SphereRadius < Component->Bounds.SphereRadius * .1
		&& Pieces[1].Bounds.SphereRadius < Component->Bounds.SphereRadius * .1);
	TestTrue(TEXT("First piece uses its actual mesh extent and rotation"),
		Pieces[0].Bounds.Origin.Equals(Mesh->GetBounds().TransformBy(First).Origin, .01));
	TestTrue(TEXT("Second piece uses its actual mesh extent and rotation"),
		Pieces[1].Bounds.Origin.Equals(Mesh->GetBounds().TransformBy(Second).Origin, .01));
	TestTrue(TEXT("Larger instances retain proportionally greater texture density"),
		FMath::IsNearlyEqual(Pieces[1].TexelFactor / Pieces[0].TexelFactor, 3.f, .01f));
	TestTrue(TEXT("Static level loading has valid packed relative bounds"),
		Pieces[0].PackedRelativeBox != 0 && Pieces[1].PackedRelativeBox != 0
		&& Pieces[0].PackedRelativeBox != Pieces[1].PackedRelativeBox);
	FTransform Retained;
	Component->GetInstanceTransform(0, Retained);
	TestTrue(TEXT("Texture queries preserve rendered instance transforms"), Retained.Equals(First));
	TestFalse(TEXT("Station scatter has no actor tick"), Actor->PrimaryActorTick.bCanEverTick);
	return true;
}

#endif
