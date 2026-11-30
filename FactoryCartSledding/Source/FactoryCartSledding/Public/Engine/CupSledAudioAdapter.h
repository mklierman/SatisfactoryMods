#pragma once

#include "CoreMinimal.h"

class AFGWheeledVehicle;
class UAkAudioEvent;
class UAkComponent;
class UWorld;

enum class ECupSledSoundCue : uint8
{
	LandSlide = 0,
	LandCartImpact,
	LandStar1,
	LandStar2,
	LandBonus,
	LandCashier,
	LandWhoosh,
	WipeoutFuseBlown,
	GrindActivate,
	GrindLoop,
	GrindDeactivate
};

/**
 * Client-only Wwise sound helper reusing verified vanilla Satisfactory audio cues
 * with per-component volume scaling, landing-only variety pool, grind loops, and fuse-blown wipeouts.
 */
class FCupSledAudioAdapter
{
  public:
	void PlayCueAtLocation(UWorld* World, ECupSledSoundCue Cue, const FVector& WorldLocation, float Volume = 1.0f);
	void PlayRandomLandingCue(UWorld* World, const FVector& WorldLocation, bool bHasTricksInCombo, float Volume = 1.0f);

	void StartGrindAudio(AFGWheeledVehicle* Cart, float Volume = 1.0f);
	void StopGrindAudio(AFGWheeledVehicle* Cart, float Volume = 1.0f);
	void StopGrindAudioExcept(const AFGWheeledVehicle* ActiveCart, float Volume = 1.0f);
	bool HasActiveGrindLoop(const AFGWheeledVehicle* Cart) const;
	void UpdateActiveLoopVolumes(float Volume);
	void PruneInvalidGrindLoops();

	void ClearAll();

  private:
	UAkAudioEvent* LoadCueEvent(ECupSledSoundCue Cue);

	TMap<ECupSledSoundCue, TWeakObjectPtr<UAkAudioEvent>> CachedEvents;
	TSet<ECupSledSoundCue> WarnedMissing;
	TMap<TWeakObjectPtr<AFGWheeledVehicle>, TWeakObjectPtr<UAkComponent>> ActiveGrindLoops;
	int32 LastTrickLandingIdx = -1;
	int32 LastSimpleLandingIdx = -1;
};
