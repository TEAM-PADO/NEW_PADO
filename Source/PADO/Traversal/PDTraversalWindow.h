#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Engine/EngineTypes.h"
#include "PDTraversalWindow.generated.h"

class ACharacter;
class UAnimMontage;
class UArrowComponent;
class UBoxComponent;
class UPrimitiveComponent;
class UPDTraversalDefinition;

/** Authored traversal region. Local +X is the forward crossing; a sill inside the box supplies the warp height and wall faces. */
UCLASS(Blueprintable, meta=(DisplayName="파쿠르 창문 박스 (PDTraversalWindow)"))
class PADO_API APDTraversalWindow : public AActor
{
    GENERATED_BODY()
public:
    APDTraversalWindow();
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="파쿠르 창문", meta=(DisplayName="사용 (Enabled)", ToolTip="끄면 이 박스를 사용하지 않고 기존 자동 파쿠르 판정을 사용합니다. 변경 즉시 반영됩니다."))
    bool bEnabled = true;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="파쿠르 창문", meta=(DisplayName="지정 영역 크기 (OpeningSize)", Units="cm", ClampMin="1", ToolTip="전체 크기(cm): X=벽을 감쌀 두께, Y=통과할 폭, Z=창턱을 찾을 높이 범위. 박스 안에 넘을 턱이 들어오게 배치하면 실제 윗면과 앞뒤 면에 경로를 맞춥니다. 턱이 없으면 박스 면을 기준으로 합니다. Z는 머리 공간 제한이 아니며 실제 충돌로 통과 공간을 확인합니다."))
    FVector OpeningSize = FVector(30, 140, 130);
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="파쿠르 창문", meta=(DisplayName="양방향 통과 (Bidirectional)", ToolTip="켜면 화살표의 반대 방향에서도 넘을 수 있습니다. 끄면 화살표 방향으로만 진입할 수 있습니다."))
    bool bBidirectional = true;
    // Soft on purpose: this CDO is built while the PADO module loads, before plugins such as MovieSceneAnimMixer.
    // A hard default would load ABP_PADOPlayer too early, dropping its SequencerMixer subsystem and crashing PIE.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="파쿠르 창문|지정 동작", meta=(DisplayName="넘기 몽타주 (TraversalMontage)", ToolTip="지정 박스에서 직접 재생할 넘기 동작입니다. 기본 메타휴먼 Hurdle이 지정되어 있으며 기존 자동 선택표의 높이·두께·보행 조건을 거치지 않습니다. Root Motion과 FrontLedge·BackFloor 워프 구간이 있는 몽타주를 사용합니다."))
    TSoftObjectPtr<UAnimMontage> TraversalMontage;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="파쿠르 창문|착지", meta=(DisplayName="착지 위치 직접 지정 (OverrideLanding)", ToolTip="기본은 박스 출구 뒤에서 서 있을 수 있는 바닥을 찾습니다. 켜면 아래 착지 위치를 사용합니다. 지정한 경로와 착지점에 실제로 다른 물체가 있는지는 계속 검사합니다."))
    bool bOverrideLanding = false;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="파쿠르 창문|착지", meta=(DisplayName="착지 위치 (LandingOffset)", Units="cm", MakeEditWidget, EditCondition="bOverrideLanding", ToolTip="창턱 원점 기준 위치(cm). X는 출구 쪽 거리(양수), Y는 좌우 이동, Z는 바닥 높이입니다. 양방향 통과에서는 X를 진입 방향에 맞춰 반전합니다. 이 위치 근처의 실제 바닥을 확인합니다."))
    FVector LandingOffset = FVector(140, 0, -90);
    UPROPERTY(EditAnywhere, Category="파쿠르 창문", AdvancedDisplay, meta=(DisplayName="대상 충돌 부품 (ObstacleComponent)", UseComponentPicker, AllowAnyActor, AllowedClasses="/Script/Engine.PrimitiveComponent", ToolTip="비워 두면 박스 안의 창턱과 창틀 부품을 자동 연결합니다. 자동 연결을 보완할 때만 지정합니다. 몸을 접은 통과 공간과 서 있는 착지 공간은 실제 충돌을 포함해 확인합니다."))
    FComponentReference ObstacleComponent;
    UPROPERTY(EditAnywhere, Category="파쿠르 창문", AdvancedDisplay, meta=(DisplayName="추가 창틀 충돌 부품 (AdditionalFrameComponents)", UseComponentPicker, AllowAnyActor, AllowedClasses="/Script/Engine.PrimitiveComponent", ToolTip="박스의 벽 두께 안에 있는 정지한 창틀 부품은 자동 연결됩니다. 추가 보완이 필요할 때만 지정합니다. 몸을 접은 통과 경로와 서 있는 착지 공간의 실제 충돌 검사는 유지됩니다."))
    TArray<FComponentReference> AdditionalFrameComponents;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="파쿠르 창문|자동 계산", meta=(DisplayName="통과 영역 (Opening)", ToolTip="창문 크기에서 자동 계산하는 표시용 박스입니다. 게임에서 숨겨지며 캐릭터 이동과 물리 충돌을 막지 않습니다."))
    TObjectPtr<UBoxComponent> Opening;

    bool GetLedges(const FVector& Feet, const FVector& Direction, float Radius, float Clearance, float Reach,
        FVector& Front, FVector& Back, bool bRequireAllowedDirection = true) const;
    FVector GetLandingTarget(const FVector& Direction) const;
    UPrimitiveComponent* GetSpecifiedObstacle() const;
    void GetAdditionalFrameComponents(TArray<TObjectPtr<UPrimitiveComponent>>& Components) const;
    bool HasValidOpening() const;
    UFUNCTION(BlueprintCallable, CallInEditor, Category="파쿠르 창문|공간 미리보기", meta=(DisplayName="경로 갱신", ToolTip="현재 충돌 상태로 지정 경로와 몽타주 설정을 다시 확인합니다. 실시간 뷰포트가 꺼져 있을 때도 사용할 수 있으며 PIE나 동작 재생을 시작하지 않습니다."))
    void RefreshPreview();

#if WITH_EDITORONLY_DATA
    UPROPERTY(EditAnywhere, Category="파쿠르 창문|공간 미리보기", meta=(DisplayName="기준 캐릭터 (PreviewCharacter)", ToolTip="공간 검사에 사용할 캐릭터 클래스입니다. 기본은 TPS 캐릭터이며 다른 캡슐 크기의 플레이어는 해당 Blueprint를 지정합니다. 실제 실행은 현재 캐릭터로 다시 검사합니다."))
    TSubclassOf<ACharacter> PreviewCharacter;
    UPROPERTY(EditAnywhere, Category="파쿠르 창문|공간 미리보기", meta=(DisplayName="기준 파쿠르 설정 (PreviewDefinition)", ToolTip="비우면 기준 캐릭터의 설정 또는 C++ 기본값을 사용합니다. 발동 거리·바닥 탐색 거리·여유 공간을 미리 확인합니다. 자동 파쿠르의 높이·두께 제한은 지정 박스에 적용하지 않습니다."))
    TObjectPtr<UPDTraversalDefinition> PreviewDefinition;
    UPROPERTY(VisibleInstanceOnly, Transient, Category="파쿠르 창문|공간 미리보기", meta=(DisplayName="지정 경로 검사 (PreviewStatus)", ToolTip="선택한 동안 갱신됩니다. 초록=허용 방향의 경로와 지정 몽타주 구조 검사 통과, 빨강=실제 충돌 또는 설정 문제, 회색=사용 안 함. 표시되는 점이 실제로 사용할 창턱과 착지 위치입니다."))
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
