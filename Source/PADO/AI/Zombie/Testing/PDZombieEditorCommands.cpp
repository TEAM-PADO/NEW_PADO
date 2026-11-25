// 좀비 에셋 정리용 에디터 전용 콘솔 명령(게임 빌드에는 들어가지 않는다). 승인안 §30 ⑳.
#if WITH_EDITOR

#include "Animation/MirrorDataTable.h"
#include "HAL/IConsoleManager.h"

namespace PDZombieEditorCommands
{
	// 미러 데이터 테이블을 스켈레톤에 다시 맞춘다(에디터의 'Reimport from skeleton'과 같음: 기존 행 갱신, 빠진 행 추가,
	// 없어진 행 끔). 스켈레톤에 뼈가 늘어 'out of date with its skeleton' 경고가 날 때 쓴다. 저장은 하지 않는다(호출한 쪽이 저장).
	// 사용: PD.Zombie.RefreshMirrorTable [/Game/.../MDT_X.MDT_X]  (기본 MDT_Zombie)
	static FAutoConsoleCommand RefreshMirrorTable(
		TEXT("PD.Zombie.RefreshMirrorTable"),
		TEXT("Re-sync a mirror data table with its skeleton (default: MDT_Zombie). Does not save."),
		FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
		{
			const FString Path = Args.Num() > 0 ? Args[0] : TEXT("/Game/PADO/AI/BluePrints/Animations/MDT_Zombie.MDT_Zombie");
			UMirrorDataTable* Table = LoadObject<UMirrorDataTable>(nullptr, *Path);
			if (!Table)
			{
				UE_LOG(LogTemp, Warning, TEXT("PD.Zombie.RefreshMirrorTable: %s not found"), *Path);
				return;
			}
			const auto Before = Table->GetSkeletonSyncStatus();
			Table->Modify();
			Table->UpdateFromFindReplaceExpressions(UMirrorDataTable::FFindReplaceOptions::Sync());
			Table->MarkPackageDirty();
			UE_LOG(LogTemp, Display, TEXT("PD.Zombie.RefreshMirrorTable: %s rows=%d synced %d -> %d"), *Table->GetName(),
				Table->GetRowMap().Num(), static_cast<int32>(Before), static_cast<int32>(Table->GetSkeletonSyncStatus()));
		}));
}

#endif
