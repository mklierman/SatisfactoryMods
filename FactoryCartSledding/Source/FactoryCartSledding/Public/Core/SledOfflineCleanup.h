// Contract:
// Owns: Pure ISO C++20 decision predicates for authority offline-player and abandoned-cart cleanup.
// Inputs: World readiness metrics and per-actor candidate state snapshots.
// Outputs: Boolean eligibility decisions preventing false positives on active/loading players.
// Invariants: Zero UE/Win headers; conservative defaults guard host and online players.
// Dependencies: <cstdint>.

#pragma once

#include <cstdint>

namespace CupSled::Core
{

struct FOfflineSweepReadinessInput
{
	bool bIsAuthority = false;
	bool bWorldTearingDown = false;
	bool bIsDedicatedServer = false;
	int32_t TotalPlayerControllers = 0;
	int32_t PossessedPlayerControllers = 0;
	double ReadyElapsedSec = 0.0;
	double MinDelayStandaloneSec = 3.0;
	double MinDelayDedicatedSec = 5.0;
};

inline bool ShouldRunRetroactiveOfflineSweep(const FOfflineSweepReadinessInput& In)
{
	if (!In.bIsAuthority || In.bWorldTearingDown || In.bIsDedicatedServer)
	{
		return false;
	}
	if (In.TotalPlayerControllers < 1 || In.PossessedPlayerControllers != In.TotalPlayerControllers)
	{
		return false;
	}
	return In.ReadyElapsedSec >= In.MinDelayStandaloneSec;
}

struct FOfflinePioneerCandidate
{
	bool bIsValid = false;
	bool bBeingDestroyed = false;
	bool bInActiveOnlineSet = false;
	bool bHasController = false;
	bool bIsPossessed = false;
	bool bIsLocallyControlled = false;
	bool bHasActivePlayerState = false;
	bool bInActiveRagdollWipeout = false;
	bool bDrivingActiveVehicle = false;
};

inline bool ShouldCleanupOfflinePioneer(const FOfflinePioneerCandidate& C)
{
	return C.bIsValid && !C.bBeingDestroyed && !C.bInActiveOnlineSet && !C.bHasController && !C.bIsPossessed &&
	       !C.bIsLocallyControlled && !C.bHasActivePlayerState && !C.bInActiveRagdollWipeout &&
	       !C.bDrivingActiveVehicle;
}

struct FPersonalSledOwnerState
{
	bool bOwnerValid = false;
	bool bOwnerBeingDestroyed = false;
	bool bOwnerInActiveOnlineSet = false;
	bool bOwnerHasController = false;
	bool bOwnerIsPossessed = false;
	bool bOwnerHasActivePlayerState = false;
	bool bOwnerDrivingThisSled = false;
	bool bSledHasAnyOnlineDriver = false;
	bool bSledInActiveRagdollWipeout = false;
};

inline bool ShouldDestroyPersonalSledForOfflineOwner(const FPersonalSledOwnerState& S)
{
	if (S.bSledHasAnyOnlineDriver || S.bSledInActiveRagdollWipeout)
	{
		return false;
	}
	if (!S.bOwnerValid || S.bOwnerBeingDestroyed)
	{
		return true;
	}
	const bool bOwnerOnline = S.bOwnerInActiveOnlineSet || S.bOwnerHasController || S.bOwnerIsPossessed ||
	                          S.bOwnerHasActivePlayerState || S.bOwnerDrivingThisSled;
	return !bOwnerOnline;
}

struct FAbandonedCartCandidate
{
	bool bIsValid = false;
	bool bBeingDestroyed = false;
	bool bIsFactoryCart = false;
	bool bHasOnlineDriver = false;
	bool bInActiveRagdollWipeout = false;
	double AgeSec = 0.0;
	double MinAgeSec = 3.0;
};

inline bool ShouldCleanupAbandonedCart(const FAbandonedCartCandidate& C)
{
	return C.bIsValid && !C.bBeingDestroyed && C.bIsFactoryCart && !C.bHasOnlineDriver && !C.bInActiveRagdollWipeout &&
	       C.AgeSec >= C.MinAgeSec;
}

} // namespace CupSled::Core
