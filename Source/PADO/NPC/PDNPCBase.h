// Copyright PADO. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "PDNPCBase.generated.h"

class UCapsuleComponent;
class UPDNPCPromptComponent;
class USkeletalMeshComponent;

/**
 * 맵에 배치하는 서비스 NPC의 공통 몸이다. 상호작용 판정용 몸통, 외형, 머리 위 이름표와 "[E]" 안내를 갖춘다.
 * 맵에 놓인 고정 액터라 서버와 클라이언트가 같은 액터를 갖고 복제하지 않는다. 기능은 파생 클래스나
 * 상호작용 컴포넌트(창고 등)가 맡고, 상호작용 요청은 서버에서 처리된다.
 */
UCLASS(Abstract, Blueprintable)
class PADO_API APDNPCBase : public AActor
{
	GENERATED_BODY()

public:
	APDNPCBase();

	UPDNPCPromptComponent* GetPrompt() const { return Prompt; }

protected:
	/** 상호작용 대상 판정에 쓰는 몸통이다. 상호작용은 Visibility 채널로 대상을 찾는다. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PADO|NPC")
	TObjectPtr<UCapsuleComponent> Body;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PADO|NPC")
	TObjectPtr<USkeletalMeshComponent> Mesh;

	/** 다가가면 머리 위 이름표와 "[E]" 안내를 띄운다. 이름은 이 컴포넌트의 Display Name 또는 Name Key로 바꾼다. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PADO|NPC")
	TObjectPtr<UPDNPCPromptComponent> Prompt;
};
