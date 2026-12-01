#pragma once

#include "CoreMinimal.h"
#include "Core/SledTrickCatalog.h"
#include "Core/SledTypes.h"

class AFGCharacterPlayer;
class AFGWheeledVehicle;
class UAnimSequence;
class UPhysicalMaterial;
class UPostProcessComponent;
class UStaticMesh;
class UStaticMeshComponent;

/**
 * Configures Factory Cart hulls for sled physics, hides the wheeled mesh cleanly,
 * renders the folded Factory Cart static mesh + trick/wipeout/cart-flip offsets, and drives
 * third-person vanilla Pioneer grab/grind/flip poses cleanly on all clients.
 */
class FCupSledVisualAdapter
{
  public:
	static UPhysicalMaterial* CreateFrictionlessPhysMat(UObject* Outer);

	static void ConfigureCartPhysics(AFGWheeledVehicle* Cart, UPhysicalMaterial* FrictionlessPhysMat);

	static void SkipCartFoldAnimation(AFGWheeledVehicle* Cart);

	static bool IsVanillaVehicleSimDisabled(AFGWheeledVehicle* Cart);

	UStaticMeshComponent* AttachOrGetVisualSled(AFGWheeledVehicle* Cart);
	UStaticMeshComponent* FindVisualSledMesh(const AFGWheeledVehicle* Cart) const;

	void SyncCustomization(AFGWheeledVehicle* Cart);

	void UpdateTrickAndBankVisuals(AFGWheeledVehicle* Cart, const CupSled::Core::FSledTrickCatalog& TrickCatalog,
	                               uint8 ActiveTrickId, bool bIsGrab, bool bIsGrind, bool bIsWipedOut,
	                               uint8 ActiveCartFlipId, const FVector& CartFlipAnglesDeg,
	                               bool bCartFlipCatchPopActive, float TargetBankAngleDeg, float DeltaTime,
	                               float PoseBlendInSec = 0.24f);

	void UpdateCarriedSledVisuals(UWorld* World, bool bEnabled, UClass* RegCartDescClass, UClass* GoldCartDescClass,
	                              const TSet<const AFGCharacterPlayer*>& RemoteCarryingPlayers);

	void RestoreDriverPoseForCart(AFGWheeledVehicle* Cart);

	void RestoreCart(AFGWheeledVehicle* Cart, bool bWorldTearingDown);

	void PruneInvalidEntries(bool bWorldTearingDown = false);

	void ClearAll();

  private:
	struct FVisualEntry
	{
		TWeakObjectPtr<UStaticMeshComponent> SledMesh;
		TWeakObjectPtr<UPostProcessComponent> DisabledPostProcess;
		bool bSavedPostProcessEnabled = false;
		float SavedPostProcessBlend = 0.0f;

		float CurrentBankDeg = 0.0f;
		FVector CurrentSledOffset = FVector::ZeroVector;
		FQuat CurrentSledQuat = FQuat::Identity;
		uint16 LastTrickVisualKey = 0;
		float SnapBounceTimerSec = 0.0f;
		bool bLastCatchPop = false;
		float CatchPopTimerSec = 0.0f;
		bool bWasCartFlipSpinning = false;
		FQuat LastCartFlipSpinQuat = FQuat::Identity;

		TWeakObjectPtr<AFGCharacterPlayer> PoseDriver;
		bool bPoseOverridden = false;
		CupSled::Core::EPioneerPoseId AppliedPose = CupSled::Core::EPioneerPoseId::DefaultSit;
		FVector SavedMesh3PRelLoc = FVector::ZeroVector;
		FRotator SavedMesh3PRelRot = FRotator::ZeroRotator;
		FVector CurrentPioneerOffset = FVector::ZeroVector;
		FRotator CurrentPioneerRot = FRotator::ZeroRotator;
		float PoseBlendAlpha = 0.0f;
		bool bExitingPose = false;
		TWeakObjectPtr<AFGCharacterPlayer> StabilizedDriver;
	};

	struct FCarriedSledVisual
	{
		TWeakObjectPtr<UStaticMeshComponent> Mesh3PComp;
		TWeakObjectPtr<UStaticMeshComponent> Mesh1PComp;
	};

	UStaticMesh* EnsureFoldedMeshLoaded();
	UAnimSequence* LoadPoseAsset(CupSled::Core::EPioneerPoseId Pose);
	void RestoreDriverPose(FVisualEntry& Entry, bool bWorldTearingDown);
	void ClearDriverStabilization(FVisualEntry& Entry, AFGWheeledVehicle* Cart);

	TWeakObjectPtr<UStaticMesh> CachedFoldedMesh;
	TMap<CupSled::Core::EPioneerPoseId, TWeakObjectPtr<UAnimSequence>> CachedPoseAnims;
	TMap<TWeakObjectPtr<AFGWheeledVehicle>, FVisualEntry> VisualEntries;
	TMap<TWeakObjectPtr<AFGCharacterPlayer>, FCarriedSledVisual> CarriedSledMeshes;
};
