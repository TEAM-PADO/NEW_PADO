#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "TimerManager.h"
#include "PDRaidExtractionPoint.generated.h"

class APawn;
class APlayerController;
class UBoxComponent;
class UPrimitiveComponent;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_FiveParams(FPDRaidExtractionStarted,
	APlayerController*, PlayerController, APawn*, Pawn, FName, ExitId,
	float, Duration, double, EndServerTime);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FPDRaidExtractionEvent,
	APlayerController*, PlayerController, APawn*, Pawn, FName, ExitId);

/** 서버에서 진입·이탈과 개인 체류 시간을 감지합니다. 탈출 규칙과 완료 확정은 요청 수신자가 담당합니다. */
UCLASS(Blueprintable)
class PADO_API APDRaidExtractionPoint : public AActor
{
	GENERATED_BODY()

public:
	APDRaidExtractionPoint();
	virtual void Tick(float DeltaSeconds) override;
	/** Raid start rechecks players already standing in an authored extraction box. */
	void RefreshQuestVisits();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PADO|Raid|Extraction")
	TObjectPtr<UBoxComponent> ExtractionBox;

	/** 맵에 배치한 탈출구마다 고유한 값을 지정합니다. None이면 요청을 발생시키지 않습니다. */
	UPROPERTY(EditInstanceOnly, BlueprintReadOnly, Category = "PADO|Raid|Extraction")
	FName ExitId;

	/** Localized name shown on the raid map. Empty uses the existing exit ID label. */
	UPROPERTY(EditInstanceOnly, BlueprintReadOnly, Category = "PADO|Raid|Extraction")
	FText ExitDisplayName;

	/** 개인별 연속 체류 시간입니다. 플레이 중 ExitId와 함께 변경하지 않습니다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "PADO|Raid|Extraction", meta = (ClampMin = "0.01"))
	float ExtractionDuration = 5.0f;

	/** 서버 로컬 시작 이벤트입니다. 수신자가 시간 정보를 소유 클라이언트의 UI에 전달합니다. */
	UPROPERTY(BlueprintAssignable, Category = "PADO|Raid|Extraction")
	FPDRaidExtractionStarted OnExtractionStartRequested;

	/** 서버 로컬 취소 요청입니다. Pawn 파괴·빙의 해제 시 Pawn 또는 PlayerController가 null일 수 있습니다. */
	UPROPERTY(BlueprintAssignable, Category = "PADO|Raid|Extraction")
	FPDRaidExtractionEvent OnExtractionCancelRequested;

	/** 연속 체류를 충족하면 한 번 발생합니다. 최종 탈출 판정과 Completed 메시지는 수신자가 담당합니다. */
	UPROPERTY(BlueprintAssignable, Category = "PADO|Raid|Extraction")
	FPDRaidExtractionEvent OnExtractionStayCompleted;

	/** 서버에서 현재 Controller가 진입 기록과 동일하고 계속 영역 안에 있는지 확인합니다. 생존 판정은 하지 않습니다. */
	UFUNCTION(BlueprintPure, Category = "PADO|Raid|Extraction")
	bool IsPlayerInside(APlayerController* PlayerController) const;

	/** 서버 기준 남은 체류 시간입니다. 기록이 없거나 체류가 완료되었으면 0입니다. */
	UFUNCTION(BlueprintPure, Category = "PADO|Raid|Extraction")
	float GetPlayerRemainingSeconds(APlayerController* PlayerController) const;

	/** UI 초기 동기화용 종료 시각입니다. 기록이 없거나 체류가 완료되었으면 0입니다. */
	UFUNCTION(BlueprintPure, Category = "PADO|Raid|Extraction")
	double GetPlayerEndServerTime(APlayerController* PlayerController) const;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	/** Specialized exits can enter the same stay pipeline after a different admission condition. */
	virtual bool TracksPlayersOnOverlap() const { return true; }
	void TrackPlayer(APawn* Pawn);
	double GetServerTime() const;

private:
	struct FPlayerStay
	{
		TWeakObjectPtr<APawn> Pawn;
		FTimerHandle TimerHandle;
		double EndServerTime = 0.0;
		bool bStayCompleted = false;
	};

	TMap<TWeakObjectPtr<APlayerController>, FPlayerStay> PlayerStays;
	bool bEndingPlay = false;
	bool CanDetectPlayers() const;
	bool IsCurrentStay(APlayerController* Controller, const FPlayerStay& Stay) const;
	void ReportQuestVisit(APawn& Pawn);
	void CancelPlayer(const TWeakObjectPtr<APlayerController>& Controller);
	void CompletePlayerStay(TWeakObjectPtr<APlayerController> Controller);

	UFUNCTION()
	void HandleBeginOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
		UPrimitiveComponent* OtherComponent, int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult);

	UFUNCTION()
	void HandleEndOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
		UPrimitiveComponent* OtherComponent, int32 OtherBodyIndex);
};
