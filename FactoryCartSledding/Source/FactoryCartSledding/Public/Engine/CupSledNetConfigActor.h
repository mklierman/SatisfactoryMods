#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Core/SledTypes.h"
#include "CupSledNetConfigActor.generated.h"

/**
 * Transient, always-relevant actor that synchronizes host/server tuning presets
 * and Grind Testing Mode across all multiplayer clients without touching .sav files.
 */
UCLASS(NotPlaceable, Transient)
class FACTORYCARTSLEDDING_API ACupSledNetConfigActor : public AActor
{
	GENERATED_BODY()

  public:
	ACupSledNetConfigActor();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	void BroadcastConfig(const CupSled::Core::FSledTuningConfig& Config);

  protected:
	UFUNCTION()
	void OnRep_ConfigJson();

  private:
	UPROPERTY(ReplicatedUsing = OnRep_ConfigJson)
	FString ReplicatedConfigJson;

	UPROPERTY(Replicated)
	int32 ConfigRevision = 0;
};
