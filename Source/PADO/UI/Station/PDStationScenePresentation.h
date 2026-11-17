#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "PDStationScenePresentation.generated.h"

class UMaterialInstanceDynamic;
class ULightComponent;

/** Local presentation of the replicated station phase; never initiates travel. */
UCLASS()
class PADO_API APDStationScenePresentation : public AActor
{
	GENERATED_BODY()
public:
	APDStationScenePresentation();
	virtual void Tick(float DeltaSeconds) override;
protected:
	virtual void BeginPlay() override;
private:
	UPROPERTY(Transient) TArray<TObjectPtr<UMaterialInstanceDynamic>> Emitters;
	UPROPERTY(Transient) TArray<TObjectPtr<UMaterialInstanceDynamic>> Fields;
	TArray<TWeakObjectPtr<ULightComponent>> GateLights;
	int32 LastPhase = INDEX_NONE;
};
