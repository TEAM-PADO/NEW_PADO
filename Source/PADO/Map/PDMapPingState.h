// Copyright PADO. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Info.h"
#include "Map/Enum/PDMapPingResult.h"
#include "Map/Struct/PDMapPing.h"
#include "PDMapPingState.generated.h"

class APDRaidGameState;
class APlayerState;
class UPDMapData;

DECLARE_MULTICAST_DELEGATE(FPDMapPingsChanged);

/**
 * 레이드의 지도 위치 핑을 모든 참가자에게 복제합니다(UI 문서 §11, L-06). 서버가 처음 받은 핑 요청 때 만듭니다.
 * 요청은 각 플레이어의 `UPDMapPingComponent`가 받고, 판정·보관은 여기서 합니다. 맵을 옮기면 월드와 함께 사라집니다.
 */
UCLASS(NotPlaceable, Transient)
class PADO_API APDMapPingState : public AInfo
{
	GENERATED_BODY()

public:
	APDMapPingState();
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void Tick(float DeltaSeconds) override;

	static APDMapPingState* Find(const UWorld* World);
	/** 서버 전용: 없으면 만듭니다. */
	static APDMapPingState* FindOrSpawn(UWorld* World);

	/** 지금 레이드에서 Owner가 Location에 핑을 찍을 수 있는지입니다. 사망·관전 중에도 됩니다. */
	static EPDMapPingResult CanPing(const UWorld* World, const APlayerState* Owner, const FVector& Location, const UPDMapData* Map);
	/** 서버 전용: 판정을 통과하면 Owner의 핑을 바꿉니다(한 사람에 하나). */
	EPDMapPingResult SetPing(APlayerState* Owner, const FVector& Location);
	/** 서버 전용: Owner의 핑만 지웁니다. */
	bool ClearPing(const APlayerState* Owner);

	/** 지금 레이드의 핑입니다. 다른 레이드·나간 사람의 핑은 뺍니다. */
	void GetCurrentPings(TArray<FPDMapPing>& OutPings) const;
	const FPDMapPing* FindPing(const APlayerState* Owner) const;

	/** 복제된 핑이 바뀌었습니다(서버·클라이언트). */
	FPDMapPingsChanged OnPingsChanged;

private:
	friend class FPDMapPingServerTest;

	/** Raid participants that may keep a ping: present, not leaving, not extracted. Dead players keep theirs. */
	static bool IsActiveParticipant(const APDRaidGameState& Raid, const APlayerState* Owner);
	const UPDMapData* GetMap() const;
	/** Server: drops pings of players who left, extracted or are gone. */
	void PruneServer();

	UPROPERTY(ReplicatedUsing = OnRep_Pings)
	TArray<FPDMapPing> Pings;

	uint32 PingRevision = 0;

	UFUNCTION()
	void OnRep_Pings();

	/** Tests only: the map used instead of `UPDMapData::FindForWorld`. */
	UPROPERTY(Transient)
	TObjectPtr<const UPDMapData> MapOverride;
};
