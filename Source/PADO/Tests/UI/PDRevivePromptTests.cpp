#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "UI/Raid/ViewModel/PDRaidHUDViewModel.h"
#include "UI/Raid/PDRaidHUDWidget.h"
#include "Tests/PDCharacterTestUtils.h"
#include "AbilitySystem/Effect/PDGE_Damage.h"
#include "Character/PDHealthComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/PlayerController.h"
#include "Components/BoxComponent.h"
#include "ImageUtils.h"
#include "Misc/App.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "Serialization/BufferArchive.h"
#include "Slate/WidgetRenderer.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPDRevivePromptTest,"PADO.UI.RaidHUD.RevivePrompt",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FPDRevivePromptTest::RunTest(const FString&)
{
 TStrongObjectPtr<UGameInstance> Instance(NewObject<UGameInstance>(GEngine));
 Instance->InitializeStandalone();
 UWorld* World=Instance->GetWorld();
 World->InitializeActorsForPlay(FURL());
 auto* Source=PDCharacterTestUtils::SpawnPlayerCharacter(World,FVector(0,0,100));
 auto* Target=PDCharacterTestUtils::SpawnPlayerCharacter(World,FVector(150,0,100));
 auto* PC=World->SpawnActor<APlayerController>();
 PC->PlayerState=Source->GetPlayerState(); PC->SetPawn(Source);
 TStrongObjectPtr<ULocalPlayer> Player(NewObject<ULocalPlayer>(GEngine)); Player->PlayerController=PC;
 TStrongObjectPtr<UPDRaidHUDViewModel> VM(NewObject<UPDRaidHUDViewModel>()); VM->InitializeViewModel(Player.Get());
 Target->GetPlayerState()->SetPlayerName(TEXT("Ally"));
 auto* Health=Target->GetHealthComponent();
 VM->RefreshRevivePrompt(); TestFalse(TEXT("Healthy ally has no revive prompt"),VM->bShowRevivePrompt);
 FindFProperty<FBoolProperty>(UPDHealthComponent::StaticClass(),TEXT("bCanBeDowned"))->SetPropertyValue_InContainer(Health,true);
 UPDGE_Damage::ApplyDamage(*Source->GetPDAbilitySystemComponent(),*Target->GetPDAbilitySystemComponent(),100.f,nullptr);
 TestTrue(TEXT("Actual damage downs the ally"),Health->IsDowned());
 VM->Refresh();
 TestTrue(TEXT("Actual E interaction target produces revive prompt"),VM->bShowRevivePrompt);
 TestEqual(TEXT("Revive prompt identifies selected ally"),VM->ReviveTargetName.ToString(),FString(TEXT("Ally")));
 TestTrue(TEXT("Unmapped test context uses E"),VM->ReviveInteractKey==EKeys::E);
 if(FApp::CanEverRender())
 {
  TStrongObjectPtr<UPDRaidHUDWidget> Screen(CreateWidget<UPDRaidHUDWidget>(Instance.Get(),UPDRaidHUDWidget::StaticClass()));
  auto Slate=Screen->TakeWidget();
  FindFProperty<FObjectProperty>(UPDRaidHUDWidget::StaticClass(),TEXT("ViewModel"))->SetObjectPropertyValue_InContainer(Screen.Get(),VM.Get());
  FWidgetRenderer Renderer(false);
  auto* RenderTarget=Renderer.DrawWidget(Slate,FVector2D(1280,720));
  if(TestNotNull(TEXT("Revive HUD rendered"),RenderTarget))
  {
   FBufferArchive Bytes; const FString Dir=FPaths::ProjectSavedDir()/TEXT("Automation/RaidHUD");IFileManager::Get().MakeDirectory(*Dir,true);
   TestTrue(TEXT("Revive HUD captured"),FImageUtils::ExportRenderTarget2DAsPNG(RenderTarget,Bytes)&&FFileHelper::SaveArrayToFile(Bytes,*(Dir/TEXT("HUD_RevivePrompt.png"))));
  }
 }
 TestTrue(TEXT("Core starts revival through existing API"),Source->GetHealthComponent()->TryStartRevive(Target));
 VM->RefreshRevivePrompt(); TestFalse(TEXT("Prompt hides while revival is already running"),VM->bShowRevivePrompt);
 Source->GetHealthComponent()->CancelRevive();
 VM->RefreshRevivePrompt(); TestTrue(TEXT("Cancel restores the usable prompt"),VM->bShowRevivePrompt);
 auto* Wall=World->SpawnActor<AActor>(); auto* Box=NewObject<UBoxComponent>(Wall);Wall->SetRootComponent(Box);Box->SetBoxExtent(FVector(10,60,150));Box->SetCollisionEnabled(ECollisionEnabled::QueryOnly);Box->SetCollisionResponseToAllChannels(ECR_Ignore);Box->SetCollisionResponseToChannel(ECC_Visibility,ECR_Block);Box->RegisterComponent();Wall->SetActorLocation(FVector(75,0,150));
 VM->RefreshRevivePrompt(); TestFalse(TEXT("Wall blocks the prompt using core visibility checks"),VM->bShowRevivePrompt);Wall->Destroy();
 Target->SetActorLocation(FVector(1000,0,100));VM->RefreshRevivePrompt();TestFalse(TEXT("Out-of-range ally has no prompt"),VM->bShowRevivePrompt);
 Target->SetActorLocation(FVector(150,0,100));Health->Revive();VM->RefreshRevivePrompt();TestFalse(TEXT("Revived ally has no prompt"),VM->bShowRevivePrompt);
 VM->DeinitializeViewModel();Instance->Shutdown();GEngine->DestroyWorldContext(World);World->DestroyWorld(false);
 return true;
}
#endif
