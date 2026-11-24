#include "PDOctoFX.h"

#include "Components/SceneComponent.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Particles/ParticleSystem.h"
#include "Particles/ParticleSystemComponent.h"

namespace PDOctoFX
{
	void SpawnAtLocation(const UObject* WorldContext, UFXSystemAsset* System, const FVector& Location, const FRotator& Rotation, const float Scale)
	{
		const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
		if (!System || !World || World->GetNetMode() == NM_DedicatedServer) return;
		// 판정과 무관한 일회성 FX: 풀에서 가져와 끝나면 자동으로 돌려준다.
		if (UNiagaraSystem* Niagara = Cast<UNiagaraSystem>(System))
		{
			UNiagaraFunctionLibrary::SpawnSystemAtLocation(WorldContext, Niagara, Location, Rotation, FVector(Scale), true, true,
				ENCPoolMethod::AutoRelease, true);
		}
		else if (UParticleSystem* Cascade = Cast<UParticleSystem>(System))
		{
			UGameplayStatics::SpawnEmitterAtLocation(WorldContext, Cascade, Location, Rotation, FVector(Scale), true,
				EPSCPoolMethod::AutoRelease, true);
		}
	}

	UFXSystemComponent* SpawnAttached(UFXSystemAsset* System, USceneComponent* Parent, const FName Socket, const float Scale)
	{
		const UWorld* World = Parent ? Parent->GetWorld() : nullptr;
		if (!System || !World || World->GetNetMode() == NM_DedicatedServer) return nullptr;
		// 붙인 FX는 부모가 사라지면 함께 사라진다. 호출자가 끄면 남은 입자만 마저 재생하고 정리된다.
		if (UNiagaraSystem* Niagara = Cast<UNiagaraSystem>(System))
		{
			return UNiagaraFunctionLibrary::SpawnSystemAttached(Niagara, Parent, Socket, FVector::ZeroVector, FRotator::ZeroRotator,
				FVector(Scale), EAttachLocation::KeepRelativeOffset, true, ENCPoolMethod::None, true, true);
		}
		if (UParticleSystem* Cascade = Cast<UParticleSystem>(System))
		{
			return UGameplayStatics::SpawnEmitterAttached(Cascade, Parent, Socket, FVector::ZeroVector, FRotator::ZeroRotator,
				FVector(Scale), EAttachLocation::KeepRelativeOffset, true, EPSCPoolMethod::None, true);
		}
		return nullptr;
	}
}
