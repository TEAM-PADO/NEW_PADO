// Copyright Epic Games, Inc. All Rights Reserved.

#include "PADO.h"
#include "Modules/ModuleManager.h"
#if WITH_EDITOR
#include "Core/GameFlow/PDGameFlowSettings.h"
#include "GameDelegates.h"
#endif

DEFINE_LOG_CATEGORY(LogPDSession);

/** @brief 기존 게임 모듈에서 에디터 쿠킹 콜백만 연결하며 런타임 로딩 관리자를 추가하지 않습니다. */
class FPADOModule final : public FDefaultGameModuleImpl
{
public:
	virtual void StartupModule() override
	{
		FDefaultGameModuleImpl::StartupModule();
#if WITH_EDITOR
		CookDelegateHandle = FGameDelegates::Get().GetModifyCookDelegate().AddStatic(&UPDGameFlowSettings::AppendCookPackages);
#endif
	}

	virtual void ShutdownModule() override
	{
#if WITH_EDITOR
		FGameDelegates::Get().GetModifyCookDelegate().Remove(CookDelegateHandle);
#endif
		FDefaultGameModuleImpl::ShutdownModule();
	}

private:
#if WITH_EDITOR
	FDelegateHandle CookDelegateHandle;
#endif
};

IMPLEMENT_PRIMARY_GAME_MODULE(FPADOModule, PADO, "PADO");
