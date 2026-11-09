#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Engine/EngineTypes.h"
#include "PDTraversalWindow.generated.h"

class ACharacter;
class UArrowComponent;
class UBoxComponent;
class UPrimitiveComponent;
class UPDTraversalDefinition;

/** Authored window opening. The actor origin is the centre of the sill; local +X is the forward crossing. */
UCLASS(Blueprintable, meta=(DisplayName="파쿠르 창문 박스 (PDTraversalWindow)"))
class PADO_API APDTraversalWindow : public AActor
{
    GENERATED_BODY()
public:
    APDTraversalWindow();
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="파쿠르 창문", meta=(DisplayName="사용 (Enabled)", ToolTip="끄면 이 박스를 사용하지 않고 기존 자동 파쿠르 판정을 사용합니다. 변경 즉시 반영됩니다."))
    bool bEnabled = true;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="파쿠르 창문", meta=(DisplayName="창문 크기 (OpeningSize)", Units="cm", ClampMin="1", ToolTip="전체 크기(cm): X=벽 두께, Y=창문 폭, Z=열린 높이. 액터 원점을 창턱 위 중앙에 맞추고 화살표를 통과 방향으로 회전합니다. 양의 스케일과 수평 회전을 사용합니다."))
    FVector OpeningSize = FVector(30, 140, 130);
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="파쿠르 창문", meta=(DisplayName="양방향 통과 (Bidirectional)", ToolTip="켜면 화살표의 반대 방향에서도 넘을 수 있습니다. 끄면 화살표 방향으로만 진입할 수 있습니다."))
    bool bBidirectional = true;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="파쿠르 창문|착지", meta=(DisplayName="착지 위치 직접 지정 (OverrideLanding)", ToolTip="기본은 기존 애니메이션의 이동 거리로 착지점을 계산합니다. 켜면 아래 착지 위치를 사용하며 바닥과 이동 공간을 계속 검사합니다."))
    bool bOverrideLanding = false;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="파쿠르 창문|착지", meta=(DisplayName="착지 위치 (LandingOffset)", Units="cm", MakeEditWidget, EditCondition="bOverrideLanding", ToolTip="창턱 원점 기준 위치(cm). X는 출구 쪽 거리(양수), Y는 좌우 이동, Z는 바닥 높이입니다. 양방향 통과에서는 X를 진입 방향에 맞춰 반전합니다. 이 위치 근처의 실제 바닥을 확인합니다."))
    FVector LandingOffset = FVector(140, 0, -90);
    UPROPERTY(EditAnywhere, Category="파쿠르 창문", AdvancedDisplay, meta=(DisplayName="대상 충돌 부품 (ObstacleComponent)", UseComponentPicker, AllowAnyActor, AllowedClasses="/Script/Engine.PrimitiveComponent", ToolTip="비워 두면 창턱 아래의 충돌 부품을 자동 탐색합니다. 복합 메시에서 자동 연결이 어려울 때 창틀/벽의 실제 충돌 부품을 지정합니다. 다른 물체의 충돌은 무시하지 않습니다."))
    FComponentReference ObstacleComponent;
    UPROPERTY(EditAnywhere, Category="파쿠르 창문", AdvancedDisplay, meta=(DisplayName="추가 창틀 충돌 부품 (AdditionalFrameComponents)", UseComponentPicker, AllowAnyActor, AllowedClasses="/Script/Engine.PrimitiveComponent", ToolTip="창틀의 위·아래가 별도 충돌 부품일 때만 추가합니다. 몸을 접은 통과 공간은 이 부품까지 포함해 검사하고, 실행 중에는 지정한 창틀 부품만 이동 캡슐에서 제외합니다. 착지 공간에는 적용하지 않습니다."))
    TArray<FComponentReference> AdditionalFrameComponents;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="파쿠르 창문|자동 계산", meta=(DisplayName="통과 영역 (Opening)", ToolTip="창문 크기에서 자동 계산하는 표시용 박스입니다. 게임에서 숨겨지며 캐릭터 이동과 물리 충돌을 막지 않습니다."))
    TObjectPtr<UBoxComponent> Opening;

    bool GetLedges(const FVector& Feet, const FVector& Direction, float Radius, float Clearance, float Reach,
        FVector& Front, FVector& Back, bool bRequireAllowedDirection = true) const;
    FVector GetLandingTarget(const FVector& Direction) const;
    UPrimitiveComponent* GetSpecifiedObstacle() const;
    void GetAdditionalFrameComponents(TArray<TObjectPtr<UPrimitiveComponent>>& Components) const;
    bool HasValidOpening() const;

#if WITH_EDITORONLY_DATA
    UPROPERTY(EditAnywhere, Category="파쿠르 창문|공간 미리보기", meta=(DisplayName="기준 캐릭터 (PreviewCharacter)", ToolTip="공간 검사에 사용할 캐릭터 클래스입니다. 기본은 TPS 캐릭터이며 다른 캡슐 크기의 플레이어는 해당 Blueprint를 지정합니다. 실제 실행은 현재 캐릭터로 다시 검사합니다."))
    TSubclassOf<ACharacter> PreviewCharacter;
    UPROPERTY(EditAnywhere, Category="파쿠르 창문|공간 미리보기", meta=(DisplayName="기준 파쿠르 설정 (PreviewDefinition)", ToolTip="비우면 기준 캐릭터의 파쿠르 설정 또는 C++ 기본값으로 검사합니다. 실제 사용하는 Definition을 지정하면 같은 거리·높이·낙차 제한을 미리 볼 수 있습니다."))
    TObjectPtr<UPDTraversalDefinition> PreviewDefinition;
    UPROPERTY(VisibleInstanceOnly, Transient, Category="파쿠르 창문|공간 미리보기", meta=(DisplayName="공간 검사 결과 (PreviewStatus)", ToolTip="선택한 동안 갱신됩니다. 초록=양쪽 허용 방향의 공간 검사 통과, 빨강=설정 또는 공간 문제, 회색=사용 안 함. 애니메이션 선택 결과는 실행 시 확인합니다."))
    FString PreviewStatus;
private:
    UPROPERTY() TObjectPtr<UArrowComponent> ForwardArrow;
    UPROPERTY() TObjectPtr<UArrowComponent> ReverseArrow;
#endif
protected:
    virtual void BeginPlay() override;
    virtual void OnConstruction(const FTransform& Transform) override;
#if WITH_EDITOR
    virtual bool ShouldTickIfViewportsOnly() const override { return true; }
    virtual void Tick(float DeltaSeconds) override;
private:
    void UpdatePreview();
#endif
};
