#include "Engine/CupSledPlayerBridgeActor.h"

#include "CupSledSubsystem.h"
#include "Engine/CupSledRespawnPointBuildable.h"
#include "Engine/CupSledTricksitCamBuildable.h"
#include "Engine/World.h"
#include "FGCharacterPlayer.h"
#include "FGDriveablePawn.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "Net/UnrealNetwork.h"

namespace
{
AFGCharacterPlayer* ResolveBridgeOwnerPlayer(const ACupSledPlayerBridgeActor* Bridge)
{
	const AController* OwnerCtrl = IsValid(Bridge) ? Cast<AController>(Bridge->GetOwner()) : nullptr;
	APawn* Pawn = IsValid(OwnerCtrl) ? OwnerCtrl->GetPawn() : nullptr;
	if (AFGCharacterPlayer* Direct = Cast<AFGCharacterPlayer>(Pawn))
	{
		return Direct;
	}
	if (AFGDriveablePawn* Driveable = Cast<AFGDriveablePawn>(Pawn))
	{
		return Driveable->GetDriver();
	}
	return nullptr;
}
} // namespace

ACupSledPlayerBridgeActor::ACupSledPlayerBridgeActor()
{
	bReplicates = true;
	bAlwaysRelevant = true;
	bOnlyRelevantToOwner = false;
	SetReplicatingMovement(false);
	SetNetUpdateFrequency(15.0f);
	SetCanBeDamaged(false);
	PrimaryActorTick.bCanEverTick = false;
}

void ACupSledPlayerBridgeActor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ACupSledPlayerBridgeActor, RepTrickState);
}

void ACupSledPlayerBridgeActor::ApplyTrickStateOnAuthority(AFGWheeledVehicle* Cart, uint8 TrickId, uint8 Flags,
                                                           int8 QuantizedBankDeg, uint8 CartFlipId,
                                                           int16 CartFlipPitchDeg, int16 CartFlipYawDeg,
                                                           int16 CartFlipRollDeg)
{
	if (!HasAuthority())
	{
		return;
	}

	FCupSledRepTrickState Next;
	Next.Cart = Cart;
	Next.OnFootCharacter = (!IsValid(Cart) && (Flags & 16) != 0) ? ResolveBridgeOwnerPlayer(this) : nullptr;
	Next.TrickId = TrickId;
	Next.Flags = Flags;
	Next.QuantizedBankDeg = QuantizedBankDeg;
	Next.CartFlipId = CartFlipId;
	Next.CartFlipPitchDeg = CartFlipPitchDeg;
	Next.CartFlipYawDeg = CartFlipYawDeg;
	Next.CartFlipRollDeg = CartFlipRollDeg;

	if (!(RepTrickState == Next))
	{
		RepTrickState = Next;
		ForceNetUpdate();
	}
}

void ACupSledPlayerBridgeActor::Server_UpdateTrickVisual_Implementation(AFGWheeledVehicle* Cart, uint8 TrickId,
                                                                        uint8 Flags, int8 QuantizedBankDeg,
                                                                        uint8 CartFlipId, int16 CartFlipPitchDeg,
                                                                        int16 CartFlipYawDeg, int16 CartFlipRollDeg)
{
	if (Cart != nullptr && (!IsValid(Cart) || Cart->GetController() != GetOwner()))
	{
		return;
	}

	ApplyTrickStateOnAuthority(Cart, TrickId, Flags, QuantizedBankDeg, CartFlipId, CartFlipPitchDeg, CartFlipYawDeg,
	                           CartFlipRollDeg);
}

void ACupSledPlayerBridgeActor::Server_UpdateTricksitCam_Implementation(
    ACupSledTricksitCamBuildable* Target, const FString& Name, int32 BonusPoints, uint8 ConditionType, float RadiusCm,
    float CooldownSec, const FString& GapPairTag, uint8 GapRole, float VisibleDistanceCm, bool bHiddenUntilDiscovered)
{
	if (!HasAuthority() || !IsValid(Target))
	{
		return;
	}

	Target->ApplyLandmarkConfigOnAuthority(Name, BonusPoints, ConditionType, RadiusCm, CooldownSec, GapPairTag, GapRole,
	                                       VisibleDistanceCm, bHiddenUntilDiscovered);
}

void ACupSledPlayerBridgeActor::Server_DismantleTricksitCam_Implementation(ACupSledTricksitCamBuildable* Target)
{
	if (!HasAuthority() || !IsValid(Target))
	{
		return;
	}

	Target->DismantleOnAuthority();
}

void ACupSledPlayerBridgeActor::Server_UpdateRespawnPoint_Implementation(ACupSledRespawnPointBuildable* Target,
                                                                         const FString& PointName, int32 OrderIndex,
                                                                         bool bIsSummitStart, float VisibleDistanceCm)
{
	if (!HasAuthority() || !IsValid(Target))
	{
		return;
	}

	Target->ApplyRespawnConfigOnAuthority(PointName, OrderIndex, bIsSummitStart, VisibleDistanceCm);
}

void ACupSledPlayerBridgeActor::Server_DismantleRespawnPoint_Implementation(ACupSledRespawnPointBuildable* Target)
{
	if (!HasAuthority() || !IsValid(Target))
	{
		return;
	}

	Target->DismantleOnAuthority();
}

void ACupSledPlayerBridgeActor::Server_QuickMountOrStowSled_Implementation()
{
	if (!HasAuthority())
	{
		return;
	}
	AFGCharacterPlayer* Player = ResolveBridgeOwnerPlayer(this);
	if (UWorld* World = GetWorld(); IsValid(World) && IsValid(Player))
	{
		if (UCupSledSubsystem* Sub = World->GetSubsystem<UCupSledSubsystem>(); IsValid(Sub))
		{
			Sub->QuickMountOrStowSledOnAuthority(Player);
		}
	}
}

void ACupSledPlayerBridgeActor::Server_RequestRespawn_Implementation(bool bSummitStart)
{
	if (!HasAuthority())
	{
		return;
	}
	AFGCharacterPlayer* Player = ResolveBridgeOwnerPlayer(this);
	if (UWorld* World = GetWorld(); IsValid(World) && IsValid(Player))
	{
		if (UCupSledSubsystem* Sub = World->GetSubsystem<UCupSledSubsystem>(); IsValid(Sub))
		{
			FString IgnoredMsg;
			Sub->RespawnPlayerToPointOnAuthority(Player, bSummitStart, IgnoredMsg);
		}
	}
}

void ACupSledPlayerBridgeActor::Client_OnRespawned_Implementation(AFGWheeledVehicle* RespawnedCart, float TargetYawDeg,
                                                                  const FString& PointLabel)
{
	if (UWorld* World = GetWorld(); IsValid(World))
	{
		if (UCupSledSubsystem* Sub = World->GetSubsystem<UCupSledSubsystem>(); IsValid(Sub))
		{
			Sub->OnClientRespawned(RespawnedCart, TargetYawDeg, PointLabel);
		}
	}
}

void ACupSledPlayerBridgeActor::Server_TriggerWipeoutRagdoll_Implementation(AFGWheeledVehicle* Cart,
                                                                            FVector LaunchVelocity, float DurationSec)
{
	if (!HasAuthority() || !IsValid(Cart) || LaunchVelocity.ContainsNaN() || !FMath::IsFinite(DurationSec))
	{
		return;
	}

	const AController* OwnerCtrl = Cast<AController>(GetOwner());
	if (!IsValid(OwnerCtrl) || Cart->GetController() != OwnerCtrl)
	{
		return;
	}

	if (UWorld* World = GetWorld(); IsValid(World))
	{
		if (UCupSledSubsystem* Sub = World->GetSubsystem<UCupSledSubsystem>(); IsValid(Sub))
		{
			Sub->TriggerRagdollWipeoutOnAuthority(Cart, LaunchVelocity, DurationSec);
		}
	}
}

void ACupSledPlayerBridgeActor::Server_CancelWipeout_Implementation()
{
	if (!HasAuthority())
	{
		return;
	}
	AFGCharacterPlayer* Player = ResolveBridgeOwnerPlayer(this);
	if (UWorld* World = GetWorld(); IsValid(World) && IsValid(Player))
	{
		if (UCupSledSubsystem* Sub = World->GetSubsystem<UCupSledSubsystem>(); IsValid(Sub))
		{
			Sub->CancelWipeoutAndRemountOnAuthority(Player);
		}
	}
}

void ACupSledPlayerBridgeActor::Server_ToggleGrindTag_Implementation(FVector TraceStart, FVector TraceEnd)
{
	if (!HasAuthority() || TraceStart.ContainsNaN() || TraceEnd.ContainsNaN())
	{
		return;
	}
	AFGCharacterPlayer* Player = ResolveBridgeOwnerPlayer(this);
	if (UWorld* World = GetWorld(); IsValid(World) && IsValid(Player))
	{
		if (UCupSledSubsystem* Sub = World->GetSubsystem<UCupSledSubsystem>(); IsValid(Sub))
		{
			Sub->ToggleGrindTagOnAuthority(Player, TraceStart, TraceEnd);
		}
	}
}

void ACupSledPlayerBridgeActor::Client_OnGrindTagToggled_Implementation(const FString& ToastMessage, FVector BoxCenter,
                                                                        FVector BoxExtent, FQuat BoxRot,
                                                                        bool bGrindEnabled)
{
	if (UWorld* World = GetWorld(); IsValid(World))
	{
		if (UCupSledSubsystem* Sub = World->GetSubsystem<UCupSledSubsystem>(); IsValid(Sub))
		{
			Sub->OnClientGrindTagToggled(ToastMessage, BoxCenter, BoxExtent, BoxRot, bGrindEnabled);
		}
	}
}

void ACupSledPlayerBridgeActor::Server_ToggleVertTag_Implementation(FVector TraceStart, FVector TraceEnd)
{
	if (!HasAuthority() || TraceStart.ContainsNaN() || TraceEnd.ContainsNaN())
	{
		return;
	}
	AFGCharacterPlayer* Player = ResolveBridgeOwnerPlayer(this);
	if (UWorld* World = GetWorld(); IsValid(World) && IsValid(Player))
	{
		if (UCupSledSubsystem* Sub = World->GetSubsystem<UCupSledSubsystem>(); IsValid(Sub))
		{
			Sub->ToggleVertTagOnAuthority(Player, TraceStart, TraceEnd);
		}
	}
}

void ACupSledPlayerBridgeActor::Client_OnVertTagToggled_Implementation(const FString& ToastMessage, FVector BoxCenter,
                                                                       FVector BoxExtent, FQuat BoxRot, uint8 TagMode)
{
	if (UWorld* World = GetWorld(); IsValid(World))
	{
		if (UCupSledSubsystem* Sub = World->GetSubsystem<UCupSledSubsystem>(); IsValid(Sub))
		{
			Sub->OnClientVertTagToggled(ToastMessage, BoxCenter, BoxExtent, BoxRot, TagMode);
		}
	}
}

void ACupSledPlayerBridgeActor::Client_ShowHudToast_Implementation(const FString& ToastMessage)
{
	if (UWorld* World = GetWorld(); IsValid(World))
	{
		if (UCupSledSubsystem* Sub = World->GetSubsystem<UCupSledSubsystem>(); IsValid(Sub))
		{
			Sub->OnClientHudToast(ToastMessage);
		}
	}
}
