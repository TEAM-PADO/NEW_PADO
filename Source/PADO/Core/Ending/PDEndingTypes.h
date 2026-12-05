#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "PDEndingTypes.generated.h"

/** 엔딩 크레딧 한 줄의 표시 형식입니다. */
UENUM(BlueprintType)
enum class EPDCreditLineStyle : uint8
{
	/** 큰 제목(게임 이름, 구역 제목 등). */
	Title,
	/** 역할·부서 이름. */
	Role,
	/** 사람·단체 이름. */
	Name,
	/** 빈 줄. Text는 무시합니다. */
	Spacer
};

/**
 * 엔딩 크레딧 데이터 테이블(DT_EndingCredits)의 행입니다. 행 이름 순서가 아니라 테이블에 들어 있는 순서대로 위에서 아래로 표시합니다.
 * Text에 문자열 표(String Table) 항목을 연결하면 번역·수정을 한곳에서 관리할 수 있습니다.
 */
USTRUCT(BlueprintType)
struct PADO_API FPDCreditLine : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Credits")
	EPDCreditLineStyle Style = EPDCreditLineStyle::Name;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Credits", meta = (EditCondition = "Style != EPDCreditLineStyle::Spacer"))
	FText Text;
};
