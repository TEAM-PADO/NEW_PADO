#include "PDLevelValidator.h"
#include "UI/PDUIAudioTuning.h"

#include "Core/GameFlow/PDGameFlowSettings.h"
#include "Editor.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Logging/MessageLog.h"
#include "Misc/App.h"
#include "Misc/DataValidation.h"
#include "Modules/ModuleManager.h"
#include "PADO.h"

namespace PDLevelCheck
{
	/** @brief 열린 에디터 맵 하나에 기본 Map Check와 공통 검사를 수행합니다. 저장·수정·월드 전환은 하지 않습니다. */
	void Run()
	{
		UWorld* World = GEditor && !GEditor->PlayWorld ? GEditor->GetEditorWorldContext().World() : nullptr;
		if (!World || !UPDLevelValidator::IsConfiguredWorld(*World, *GetDefault<UPDGameFlowSettings>()))
		{
			UE_LOG(LogPDSession, Warning, TEXT("PD.Level.Check: 등록된 메뉴·캠프·제공 지역의 에디터 맵을 열고 PIE를 종료해 주세요."));
			return;
		}
		GEditor->Exec(World, TEXT("MAP CHECK DONTDISPLAYDIALOG"), *GLog);
		FDataValidationContext Context;
		const EDataValidationResult Result = UPDLevelValidator::ValidateConfiguredWorld(*World, *GetDefault<UPDGameFlowSettings>(), Context);
		FMessageLog Log(TEXT("MapCheck"));
		const int32 NativeErrors = Log.NumMessages(EMessageSeverity::Error);
		for (const FDataValidationContext::FIssue& Issue : Context.GetIssues())
		{
			if (Issue.TokenizedMessage.IsValid()) { Log.AddMessage(Issue.TokenizedMessage.ToSharedRef()); }
			else { Log.Message(Issue.Severity, Issue.Message); }
		}
		UE_LOG(LogPDSession, Display, TEXT("PD.Level.Check: World=%s PADOValid=%d PADOErrors=%u PADOWarnings=%u EngineErrors=%d"),
			*World->GetPathName(), Result == EDataValidationResult::Valid, Context.GetNumErrors(), Context.GetNumWarnings(), NativeErrors);
		if (!IsRunningCommandlet() && !FApp::IsUnattended()) { Log.Open(EMessageSeverity::Info); }
	}
}

/** @brief 엔진이 기본 등록하는 네이티브 Data Validation 검증기와 에디터 명령만 제공합니다. */
class FPADOEditorModule final : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		if (!IsRunningCommandlet()) PDUIAudioTuning::Register();
		AudioTuningCommand=MakeUnique<FAutoConsoleCommand>(TEXT("PD.UI.AudioTuning"),TEXT("UI 사운드 튜닝 패널 열기"),FConsoleCommandDelegate::CreateStatic(&PDUIAudioTuning::Open));
		CheckCommand = MakeUnique<FAutoConsoleCommand>(TEXT("PD.Level.Check"),
			TEXT("열린 제공 맵의 기본 Map Check와 PADO 설정·레벨 구성을 읽기 전용 검사"), FConsoleCommandDelegate::CreateStatic(&PDLevelCheck::Run));
	}
	virtual void ShutdownModule() override { AudioTuningCommand.Reset(); if (!IsRunningCommandlet()) PDUIAudioTuning::Unregister(); CheckCommand.Reset(); }

private:
	TUniquePtr<FAutoConsoleCommand> CheckCommand;
	TUniquePtr<FAutoConsoleCommand> AudioTuningCommand;
};

IMPLEMENT_MODULE(FPADOEditorModule, PADOEditor)
