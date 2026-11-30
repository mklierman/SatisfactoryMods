#include "Engine/CupSledAudioAdapter.h"

#if !UE_SERVER
#include "AkAudioEvent.h"
#include "AkComponent.h"
#include "AkGameplayStatics.h"
#include "AkGameplayTypes.h"
#include "Components/SceneComponent.h"
#include "CupSledLog.h"
#include "Engine/World.h"
#include "WheeledVehicles/FGWheeledVehicle.h"

namespace
{
const TCHAR* GetSoundCueAssetPath(ECupSledSoundCue Cue)
{
	switch (Cue)
	{
	case ECupSledSoundCue::LandSlide:
		return TEXT("/Game/WwiseAudio/Events/Character/Player/Movement/Slide/Play_P_StartSlide.Play_P_StartSlide");
	case ECupSledSoundCue::LandCartImpact:
		return TEXT(
		    "/Game/WwiseAudio/Events/Buildable/Vehicle/GolfCart/Rework/Play_Vehicle_GolfKart_Impact.Play_Vehicle_GolfKart_Impact");
	case ECupSledSoundCue::LandStar1:
		return TEXT("/Game/WwiseAudio/Events/Interface/XmasMiniGame/Play_XmasMiniGame_Star1.Play_XmasMiniGame_Star1");
	case ECupSledSoundCue::LandStar2:
		return TEXT("/Game/WwiseAudio/Events/Interface/XmasMiniGame/Play_XmasMiniGame_Star2.Play_XmasMiniGame_Star2");
	case ECupSledSoundCue::LandBonus:
		return TEXT(
		    "/Game/WwiseAudio/Events/Interface/XmasMiniGame/Play_XmasMiniGame_BonusClaimed.Play_XmasMiniGame_BonusClaimed");
	case ECupSledSoundCue::LandCashier:
		return TEXT("/Game/WwiseAudio/Events/Interface/Shop/Play_Shop_SpaceCashier.Play_Shop_SpaceCashier");
	case ECupSledSoundCue::LandWhoosh:
		return TEXT(
		    "/Game/WwiseAudio/Events/Interface/UpgradeVisuals/Play_UI_UnlockUpgradeJuice_Whoosh.Play_UI_UnlockUpgradeJuice_Whoosh");
	case ECupSledSoundCue::WipeoutFuseBlown:
		return TEXT(
		    "/Game/WwiseAudio/Events/Interface/PowerStatus/Play_UI_PowerLossWarning_PowerLoss.Play_UI_PowerLossWarning_PowerLoss");
	case ECupSledSoundCue::GrindActivate:
		return TEXT(
		    "/Game/WwiseAudio/Events/Equipment/Zipline/Play_Zipline_ActivateSparks.Play_Zipline_ActivateSparks");
	case ECupSledSoundCue::GrindLoop:
		return TEXT("/Game/WwiseAudio/Events/Equipment/Zipline/Play_Zipline_Travelling.Play_Zipline_Travelling");
	case ECupSledSoundCue::GrindDeactivate:
		return TEXT("/Game/WwiseAudio/Events/Equipment/Zipline/Play_Zipline_UnTravelling.Play_Zipline_UnTravelling");
	default:
		return nullptr;
	}
}
} // namespace
#endif

UAkAudioEvent* FCupSledAudioAdapter::LoadCueEvent(ECupSledSoundCue Cue)
{
#if UE_SERVER
	return nullptr;
#else
	if (const TWeakObjectPtr<UAkAudioEvent>* Found = CachedEvents.Find(Cue))
	{
		if (Found->IsValid())
		{
			return Found->Get();
		}
	}

	const TCHAR* AssetPath = GetSoundCueAssetPath(Cue);
	if (AssetPath == nullptr)
	{
		return nullptr;
	}

	UAkAudioEvent* Ev = LoadObject<UAkAudioEvent>(nullptr, AssetPath);
	if (IsValid(Ev))
	{
		CachedEvents.Add(Cue, Ev);
		return Ev;
	}

	if (!WarnedMissing.Contains(Cue))
	{
		WarnedMissing.Add(Cue);
		UE_LOG(LogFactoryCartSledding, Warning, TEXT("CupSled sound cue unavailable at %s"), AssetPath);
	}
	return nullptr;
#endif
}

void FCupSledAudioAdapter::PlayCueAtLocation(UWorld* World, ECupSledSoundCue Cue, const FVector& WorldLocation,
                                             float Volume)
{
#if UE_SERVER
	(void)World;
	(void)Cue;
	(void)WorldLocation;
	(void)Volume;
	return;
#else
	const float ClampedVol = FMath::Clamp(Volume, 0.0f, 1.0f);
	if (ClampedVol <= 0.001f || IsRunningDedicatedServer() || !IsValid(World) || World->bIsTearingDown)
	{
		return;
	}

	if (UAkAudioEvent* Ev = LoadCueEvent(Cue); IsValid(Ev))
	{
		UAkComponent* AkComp = UAkGameplayStatics::SpawnAkComponentAtLocation(World, Ev, WorldLocation,
		                                                                      FRotator::ZeroRotator, false, true);
		if (IsValid(AkComp))
		{
			AkComp->SetOutputBusVolume(ClampedVol);
			const FOnAkPostEventCallback EmptyCb;
			if (AkComp->PostAssociatedAkEvent(0, EmptyCb) == AK_INVALID_PLAYING_ID)
			{
				AkComp->DestroyComponent();
			}
		}
	}
#endif
}

void FCupSledAudioAdapter::PlayRandomLandingCue(UWorld* World, const FVector& WorldLocation, bool bHasTricksInCombo,
                                                float Volume)
{
#if UE_SERVER
	(void)World;
	(void)WorldLocation;
	(void)bHasTricksInCombo;
	(void)Volume;
	return;
#else
	static constexpr ECupSledSoundCue kSimplePool[2] = {ECupSledSoundCue::LandSlide, ECupSledSoundCue::LandCartImpact};
	static constexpr ECupSledSoundCue kTrickPool[6] = {ECupSledSoundCue::LandBonus,  ECupSledSoundCue::LandStar1,
	                                                   ECupSledSoundCue::LandStar2,  ECupSledSoundCue::LandCashier,
	                                                   ECupSledSoundCue::LandWhoosh, ECupSledSoundCue::LandSlide};

	const ECupSledSoundCue* Pool = bHasTricksInCombo ? kTrickPool : kSimplePool;
	const int32 PoolSize = bHasTricksInCombo ? 6 : 2;
	int32& LastIdx = bHasTricksInCombo ? LastTrickLandingIdx : LastSimpleLandingIdx;

	int32 PickedIdx = FMath::RandRange(0, PoolSize - 1);
	if (PoolSize > 1 && PickedIdx == LastIdx)
	{
		PickedIdx = (PickedIdx + 1) % PoolSize;
	}
	LastIdx = PickedIdx;

	PlayCueAtLocation(World, Pool[PickedIdx], WorldLocation, Volume);
#endif
}

void FCupSledAudioAdapter::StartGrindAudio(AFGWheeledVehicle* Cart, float Volume)
{
#if UE_SERVER
	(void)Cart;
	(void)Volume;
	return;
#else
	const float ClampedVol = FMath::Clamp(Volume, 0.0f, 1.0f);
	if (ClampedVol <= 0.001f || IsRunningDedicatedServer() || !IsValid(Cart) || Cart->IsActorBeingDestroyed())
	{
		return;
	}

	StopGrindAudio(Cart, 0.0f);

	UWorld* World = Cart->GetWorld();
	PlayCueAtLocation(World, ECupSledSoundCue::GrindActivate, Cart->GetActorLocation(), ClampedVol);

	USceneComponent* RootComp = Cart->GetRootComponent();
	UAkAudioEvent* LoopEv = LoadCueEvent(ECupSledSoundCue::GrindLoop);
	if (IsValid(World) && !World->bIsTearingDown && IsValid(RootComp) && IsValid(LoopEv))
	{
		UAkComponent* AkComp = UAkGameplayStatics::SpawnAkComponentAtLocation(World, LoopEv, Cart->GetActorLocation(),
		                                                                      FRotator::ZeroRotator, false, false);
		if (IsValid(AkComp))
		{
			AkComp->AttachToComponent(RootComp, FAttachmentTransformRules::SnapToTargetNotIncludingScale);
			AkComp->SetOutputBusVolume(ClampedVol);
			const FOnAkPostEventCallback EmptyCb;
			if (AkComp->PostAssociatedAkEvent(0, EmptyCb) == AK_INVALID_PLAYING_ID)
			{
				AkComp->DestroyComponent();
			}
			else
			{
				ActiveGrindLoops.Add(Cart, AkComp);
			}
		}
	}
#endif
}

bool FCupSledAudioAdapter::HasActiveGrindLoop(const AFGWheeledVehicle* Cart) const
{
#if UE_SERVER
	(void)Cart;
	return false;
#else
	if (!IsValid(Cart))
	{
		return false;
	}
	if (const TWeakObjectPtr<UAkComponent>* Found = ActiveGrindLoops.Find(Cart))
	{
		return Found->IsValid();
	}
	return false;
#endif
}

void FCupSledAudioAdapter::StopGrindAudio(AFGWheeledVehicle* Cart, float Volume)
{
#if UE_SERVER
	(void)Cart;
	(void)Volume;
	return;
#else
	if (!IsValid(Cart))
	{
		PruneInvalidGrindLoops();
		return;
	}

	TWeakObjectPtr<UAkComponent> ExistingComp;
	if (ActiveGrindLoops.RemoveAndCopyValue(Cart, ExistingComp))
	{
		if (ExistingComp.IsValid())
		{
			UAkComponent* Comp = ExistingComp.Get();
			Comp->Stop();
			if (!GExitPurge && (!IsValid(Comp->GetWorld()) || !Comp->GetWorld()->bIsTearingDown))
			{
				Comp->DestroyComponent();
			}
		}
		if (!Cart->IsActorBeingDestroyed() && Volume > 0.001f)
		{
			PlayCueAtLocation(Cart->GetWorld(), ECupSledSoundCue::GrindDeactivate, Cart->GetActorLocation(), Volume);
		}
	}
#endif
}

void FCupSledAudioAdapter::StopGrindAudioExcept(const AFGWheeledVehicle* ActiveCart, float Volume)
{
#if UE_SERVER
	(void)ActiveCart;
	(void)Volume;
	return;
#else
	TArray<AFGWheeledVehicle*> StaleCarts;
	for (auto It = ActiveGrindLoops.CreateIterator(); It; ++It)
	{
		AFGWheeledVehicle* KeyCart = It.Key().Get();
		if (KeyCart == ActiveCart && IsValid(KeyCart) && !KeyCart->IsActorBeingDestroyed())
		{
			continue;
		}
		if (IsValid(KeyCart) && !KeyCart->IsActorBeingDestroyed())
		{
			StaleCarts.Add(KeyCart);
		}
		else
		{
			if (UAkComponent* AkComp = It.Value().Get(); IsValid(AkComp))
			{
				AkComp->Stop();
				if (!GExitPurge && (!IsValid(AkComp->GetWorld()) || !AkComp->GetWorld()->bIsTearingDown))
				{
					AkComp->DestroyComponent();
				}
			}
			It.RemoveCurrent();
		}
	}
	for (AFGWheeledVehicle* StaleCart : StaleCarts)
	{
		StopGrindAudio(StaleCart, Volume);
	}
#endif
}

void FCupSledAudioAdapter::UpdateActiveLoopVolumes(float Volume)
{
#if UE_SERVER
	(void)Volume;
	return;
#else
	const float ClampedVol = FMath::Clamp(Volume, 0.0f, 1.0f);
	for (auto It = ActiveGrindLoops.CreateIterator(); It; ++It)
	{
		UAkComponent* AkComp = It.Value().Get();
		if (!IsValid(AkComp) || !It.Key().IsValid() || It.Key()->IsActorBeingDestroyed() || ClampedVol <= 0.001f)
		{
			if (IsValid(AkComp))
			{
				AkComp->Stop();
				if (!GExitPurge && (!IsValid(AkComp->GetWorld()) || !AkComp->GetWorld()->bIsTearingDown))
				{
					AkComp->DestroyComponent();
				}
			}
			It.RemoveCurrent();
			continue;
		}
		AkComp->SetOutputBusVolume(ClampedVol);
	}
#endif
}

void FCupSledAudioAdapter::PruneInvalidGrindLoops()
{
#if !UE_SERVER
	for (auto It = ActiveGrindLoops.CreateIterator(); It; ++It)
	{
		const AFGWheeledVehicle* KeyCart = It.Key().Get();
		UAkComponent* AkComp = It.Value().Get();
		if (!IsValid(KeyCart) || KeyCart->IsActorBeingDestroyed() || !IsValid(AkComp))
		{
			if (IsValid(AkComp))
			{
				AkComp->Stop();
				if (!GExitPurge && (!IsValid(AkComp->GetWorld()) || !AkComp->GetWorld()->bIsTearingDown))
				{
					AkComp->DestroyComponent();
				}
			}
			It.RemoveCurrent();
		}
	}
#endif
}

void FCupSledAudioAdapter::ClearAll()
{
#if !UE_SERVER
	for (auto& Pair : ActiveGrindLoops)
	{
		if (UAkComponent* AkComp = Pair.Value.Get(); IsValid(AkComp))
		{
			AkComp->Stop();
			if (!GExitPurge && (!IsValid(AkComp->GetWorld()) || !AkComp->GetWorld()->bIsTearingDown))
			{
				AkComp->DestroyComponent();
			}
		}
	}
	ActiveGrindLoops.Empty();
	CachedEvents.Empty();
	WarnedMissing.Empty();
#endif
}
