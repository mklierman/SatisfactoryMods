#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "WheeledVehicles/FGWheeledVehicle.h"
#include "CupSledPlayerBridgeActor.generated.h"

class ACupSledRespawnPointBuildable;
class ACupSledTricksitCamBuildable;
class AFGCharacterPlayer;

USTRUCT()
struct FCupSledRepTrickState
{
	GENERATED_BODY()

	UPROPERTY()
	TObjectPtr<AFGWheeledVehicle> Cart = nullptr;

	UPROPERTY()
	TObjectPtr<AFGCharacterPlayer> OnFootCharacter = nullptr;

	UPROPERTY()
	uint8 TrickId = 0;

	// Bit 0: Active Grab, Bit 1: Active Grind, Bit 2: WipedOut, Bit 3: CatchPop, Bit 4: OnFootHasOwnedSled
	UPROPERTY()
	uint8 Flags = 0;

	UPROPERTY()
	int8 QuantizedBankDeg = 0;

	UPROPERTY()
	uint8 CartFlipId = 0;

	UPROPERTY()
	int16 CartFlipPitchDeg = 0;

	UPROPERTY()
	int16 CartFlipYawDeg = 0;

	UPROPERTY()
	int16 CartFlipRollDeg = 0;

	bool operator==(const FCupSledRepTrickState& Other) const
	{
		return Cart == Other.Cart && OnFootCharacter == Other.OnFootCharacter && TrickId == Other.TrickId &&
		       Flags == Other.Flags && QuantizedBankDeg == Other.QuantizedBankDeg && CartFlipId == Other.CartFlipId &&
		       CartFlipPitchDeg == Other.CartFlipPitchDeg && CartFlipYawDeg == Other.CartFlipYawDeg &&
		       CartFlipRollDeg == Other.CartFlipRollDeg;
	}
};

/**
 * Per-player transient actor spawned on authority (owned by each PlayerController)
 * so remote clients see live Pioneer trick/flip states and can submit Tricksit Cam edits.
 */
UCLASS(NotPlaceable, Transient)
class FACTORYCARTSLEDDING_API ACupSledPlayerBridgeActor : public AActor
{
	GENERATED_BODY()

  public:
	ACupSledPlayerBridgeActor();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UFUNCTION(Server, Unreliable)
	void Server_UpdateTrickVisual(AFGWheeledVehicle* Cart, uint8 TrickId, uint8 Flags, int8 QuantizedBankDeg,
	                              uint8 CartFlipId, int16 CartFlipPitchDeg, int16 CartFlipYawDeg,
	                              int16 CartFlipRollDeg);

	UFUNCTION(Server, Reliable)
	void Server_UpdateTricksitCam(ACupSledTricksitCamBuildable* Target, const FString& Name, int32 BonusPoints,
	                              uint8 ConditionType, float RadiusCm, float CooldownSec, const FString& GapPairTag,
	                              uint8 GapRole, float VisibleDistanceCm, bool bHiddenUntilDiscovered);

	UFUNCTION(Server, Reliable)
	void Server_DismantleTricksitCam(ACupSledTricksitCamBuildable* Target);

	UFUNCTION(Server, Reliable)
	void Server_UpdateRespawnPoint(ACupSledRespawnPointBuildable* Target, const FString& PointName, int32 OrderIndex,
	                               bool bIsSummitStart, float VisibleDistanceCm);

	UFUNCTION(Server, Reliable)
	void Server_DismantleRespawnPoint(ACupSledRespawnPointBuildable* Target);

	UFUNCTION(Server, Reliable)
	void Server_QuickMountOrStowSled();

	UFUNCTION(Server, Reliable)
	void Server_RequestRespawn(bool bSummitStart);

	UFUNCTION(Client, Reliable)
	void Client_OnRespawned(AFGWheeledVehicle* RespawnedCart, float TargetYawDeg, const FString& PointLabel);

	UFUNCTION(Server, Reliable)
	void Server_TriggerWipeoutRagdoll(AFGWheeledVehicle* Cart, FVector LaunchVelocity, float DurationSec);

	UFUNCTION(Server, Reliable)
	void Server_CancelWipeout();

	UFUNCTION(Server, Reliable)
	void Server_ToggleGrindTag(FVector TraceStart, FVector TraceEnd);

	UFUNCTION(Client, Reliable)
	void Client_OnGrindTagToggled(const FString& ToastMessage, FVector BoxCenter, FVector BoxExtent, FQuat BoxRot,
	                              bool bGrindEnabled);

	UFUNCTION(Server, Reliable)
	void Server_ToggleVertTag(FVector TraceStart, FVector TraceEnd);

	UFUNCTION(Client, Reliable)
	void Client_OnVertTagToggled(const FString& ToastMessage, FVector BoxCenter, FVector BoxExtent, FQuat BoxRot,
	                             uint8 TagMode);

	UFUNCTION(Client, Reliable)
	void Client_ShowHudToast(const FString& ToastMessage);

	const FCupSledRepTrickState& GetRepTrickState() const
	{
		return RepTrickState;
	}

	void ApplyTrickStateOnAuthority(AFGWheeledVehicle* Cart, uint8 TrickId, uint8 Flags, int8 QuantizedBankDeg,
	                                uint8 CartFlipId, int16 CartFlipPitchDeg, int16 CartFlipYawDeg,
	                                int16 CartFlipRollDeg);

  private:
	UPROPERTY(Replicated)
	FCupSledRepTrickState RepTrickState;
};
