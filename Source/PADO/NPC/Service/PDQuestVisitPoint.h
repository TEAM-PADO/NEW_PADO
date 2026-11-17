#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "PDQuestVisitPoint.generated.h"

/** Optional authored visit detector. A registry row and an actual placed detector are both required. */
UCLASS()
class PADO_API APDQuestVisitPoint : public AActor
{
	GENERATED_BODY()
public:
	APDQuestVisitPoint();
	void RefreshPresentPlayers();
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="PADO|Quest") FName TargetId;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="PADO|Quest") TObjectPtr<class UBoxComponent> VisitBox;
protected:
	virtual void BeginPlay() override;
private:
	UFUNCTION() void HandleEnter(UPrimitiveComponent* Component,AActor* Other,UPrimitiveComponent* OtherComponent,int32 BodyIndex,bool bSweep,const FHitResult& Hit);
};
