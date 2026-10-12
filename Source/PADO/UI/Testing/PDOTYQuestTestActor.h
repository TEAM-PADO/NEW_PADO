#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "UI/Testing/PDOTYQuestTestRole.h"
#include "UI/NPC/Quest/PDQuestSnapshot.h"
#include "UI/NPC/Quest/PDQuestRequest.h"
#include "PDOTYQuestTestActor.generated.h"
class USkeletalMeshComponent;
class UStaticMeshComponent;
class UTextRenderComponent;
class UWidgetComponent;
class UDataTable;
class UPDQuestViewModel;
class UPDNPCTradeWidget;

/** Local disposable fixture. Never reads or writes production inventory/save data. */
UCLASS(Blueprintable)
class PADO_API APDOTYQuestTestActor : public AActor
{
 GENERATED_BODY()
public:
 APDOTYQuestTestActor();
 UPROPERTY(EditAnywhere, BlueprintReadOnly) EPDOTYQuestTestRole TestRole = EPDOTYQuestTestRole::NPC;
 UPROPERTY(EditAnywhere, BlueprintReadOnly) TObjectPtr<UDataTable> QuestTable;
 UPROPERTY(EditAnywhere, BlueprintReadOnly) FName QuestRowName = TEXT("FirstRecovery");
 UPROPERTY(VisibleAnywhere) TObjectPtr<USkeletalMeshComponent> Mannequin;
 UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Material;
 UPROPERTY(VisibleAnywhere) TObjectPtr<UTextRenderComponent> Label;
 UPROPERTY(VisibleAnywhere) TObjectPtr<UWidgetComponent> WorldLabel;
 UPROPERTY(VisibleAnywhere) TObjectPtr<UWidgetComponent> WorldInteraction;
 UFUNCTION(BlueprintCallable) void ConfigureTestActor();
 bool Interact(APlayerController* Player);
 bool IsAvailable() const { return !bCollected; }
 bool IsScreenOpen() const;
 void SetInteractionHighlighted(bool bHighlighted);
 bool IsInteractionHighlighted() const;
 FPDQuestSnapshot GetTestSnapshot() const;
 /** Validated fixture state transitions, shared by the interaction handler and automation. */
 bool ApplyTestRequest(const FPDQuestRequest& Request);
 bool AddTestMaterial(EPDOTYQuestTestRole Source);
protected:
 virtual void BeginPlay() override;
 virtual void Tick(float DeltaTime) override;
 virtual void OnConstruction(const FTransform& Transform) override;
 virtual void EndPlay(const EEndPlayReason::Type Reason) override;
private:
 bool IsTestWorld() const;
 bool IsAnchorVisible(const APlayerController* Player, const FVector& Anchor) const;
 void HandleRequest(const FPDQuestRequest& Request);
 int64 Revision = 0;
 int32 InventoryCount = 0;
 int32 WarehouseCount = 0;
 int32 RewardCount = 0;
 bool bAccepted = false;
 bool bCompleted = false;
 bool bCollected = false;
 TWeakObjectPtr<APlayerController> RequestPlayer;
 TWeakObjectPtr<UPDQuestViewModel> Model;
 TWeakObjectPtr<UPDNPCTradeWidget> Screen;
};
