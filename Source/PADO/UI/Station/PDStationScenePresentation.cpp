#include "UI/Station/PDStationScenePresentation.h"
#include "Core/Station/PDStationGameState.h"
#include "Components/LightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "EngineUtils.h"

APDStationScenePresentation::APDStationScenePresentation()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickInterval = .2f;
	bReplicates = false;
}

void APDStationScenePresentation::BeginPlay()
{
	Super::BeginPlay();
	if (GetNetMode() == NM_DedicatedServer) { SetActorTickEnabled(false); return; }
	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
	{
		if (It->ActorHasTag(TEXT("PD.Station.TransferLight")))
			if (auto* Light = It->FindComponentByClass<ULightComponent>()) GateLights.Add(Light);
		const bool bField = It->ActorHasTag(TEXT("PD.Station.TransferField"));
		const bool bEmitter = It->ActorHasTag(TEXT("PD.Station.TransferEmitter"));
		if (!bField && !bEmitter) continue;
		if (auto* Mesh = It->FindComponentByClass<UStaticMeshComponent>())
			for (int32 Index = 0; Index < Mesh->GetNumMaterials(); ++Index)
			{
				const auto* Material = Mesh->GetMaterial(Index);
				if (!Material || (!bField && !Material->GetName().Contains(TEXT("StationGate_Emitter")))) continue;
				if (auto* Dynamic = Mesh->CreateDynamicMaterialInstance(Index))
					(bField ? Fields : Emitters).Add(Dynamic);
			}
	}
}

void APDStationScenePresentation::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const auto* State = GetWorld()->GetGameState<APDStationGameState>();
	if (!State) return;
	const auto Phase = State->GetStationSnapshot().Phase;
	if (LastPhase == static_cast<int32>(Phase)) return;
	LastPhase = static_cast<int32>(Phase);
	const bool bDeparting = Phase == EPDStationPhase::Starting || Phase == EPDStationPhase::TravellingToRaid;
	const FLinearColor Color = bDeparting ? FLinearColor(.15f, 1.2f, 1.5f) : FLinearColor(.12f, .36f, .42f);
	for (const auto& Material : Emitters) if (Material) Material->SetVectorParameterValue(TEXT("Tint"), Color);
	for (const auto& Material : Fields) if (Material) Material->SetVectorParameterValue(TEXT("FieldTint"), Color * (bDeparting ? .35f : .055f));
	for (const auto& Light : GateLights) if (Light.IsValid()) Light->SetLightColor(Color.GetClamped());
}
