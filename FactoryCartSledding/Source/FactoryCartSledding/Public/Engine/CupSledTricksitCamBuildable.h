#pragma once

#include "CoreMinimal.h"
#include "Buildables/FGBuildable.h"
#include "FGRecipe.h"
#include "FGSchematic.h"
#include "Hologram/FGBuildableHologram.h"
#include "Module/GameWorldModule.h"
#include "Resources/FGBuildingDescriptor.h"
#include "Unlocks/FGUnlockRecipe.h"
#include "CupSledTricksitCamBuildable.generated.h"

class UPrimitiveComponent;
class USceneComponent;
class USphereComponent;
class UStaticMeshComponent;

UCLASS()
class FACTORYCARTSLEDDING_API ACupSledTricksitCamHologram : public AFGBuildableHologram
{
	GENERATED_BODY()

  public:
	ACupSledTricksitCamHologram();

	virtual bool IsValidHitResult(const FHitResult& hitResult) const override
	{
		return true;
	}
	virtual void SetHologramLocationAndRotation(const FHitResult& hitResult) override;
	virtual void CheckValidFloor() override
	{
	}
	virtual void CheckValidPlacement() override
	{
	}
	virtual bool CanNudgeHologram() const override
	{
		return true;
	}
};

/**
 * Floating FicsIt-Cam landmark marker buildable that awards combo bonuses when players hit
 * configured obstacle conditions (grinds, pipes, beams, jump gaps, or air tricks).
 */
UCLASS()
class FACTORYCARTSLEDDING_API ACupSledTricksitCamBuildable : public AFGBuildable
{
	GENERATED_BODY()

  public:
	ACupSledTricksitCamBuildable(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	virtual bool ShouldSave_Implementation() const override
	{
		return true;
	}
	virtual bool IsUseable_Implementation() const override
	{
		return !GetIsDismantled();
	}
	virtual void UpdateUseState_Implementation(class AFGCharacterPlayer* byCharacter, const FVector& atLocation,
	                                           UPrimitiveComponent* componentHit, FUseState& out_useState) override;
	virtual void OnUse_Implementation(class AFGCharacterPlayer* byCharacter, const FUseState& state) override;
	virtual void StartIsLookedAt_Implementation(class AFGCharacterPlayer* byCharacter, const FUseState& state) override;
	virtual void StopIsLookedAt_Implementation(class AFGCharacterPlayer* byCharacter, const FUseState& state) override;
	virtual FText GetLookAtDecription_Implementation(class AFGCharacterPlayer* byCharacter,
	                                                 const FUseState& state) const override;

	virtual bool CanDismantle_Implementation() const override
	{
		return !GetIsDismantled();
	}
	virtual void Dismantle_Implementation() override;
	virtual void StartIsLookedAtForDismantle_Implementation(class AFGCharacterPlayer* byCharacter) override;
	virtual void StopIsLookedAtForDismantle_Implementation(class AFGCharacterPlayer* byCharacter) override;
	virtual FText GetDismantleDisplayName_Implementation(class AFGCharacterPlayer* byCharacter) const override;

	UFUNCTION()
	void OnRep_LandmarkConfig();

	void DismantleOnAuthority();

	void ApplyLandmarkConfigOnAuthority(const FString& InName, int32 InBonusPoints, uint8 InConditionType,
	                                    float InRadiusCm, float InCooldownSec, const FString& InGapPairTag,
	                                    uint8 InGapRole, float InVisibleDistanceCm = 6500.0f,
	                                    bool bInHiddenUntilDiscovered = false);

	const FString& GetLandmarkName() const
	{
		return LandmarkName;
	}
	int32 GetBonusPoints() const
	{
		return BonusPoints;
	}
	uint8 GetConditionType() const
	{
		return ConditionType;
	}
	float GetTriggerRadiusCm() const
	{
		return TriggerRadiusCm;
	}
	float GetCooldownSec() const
	{
		return CooldownSec;
	}
	const FString& GetGapPairTag() const
	{
		return GapPairTag;
	}
	uint8 GetGapRole() const
	{
		return GapRole;
	}
	float GetVisibleDistanceCm() const
	{
		return VisibleDistanceCm;
	}
	bool GetHiddenUntilDiscovered() const
	{
		return bHiddenUntilDiscovered;
	}
	bool IsDiscoveredLocally() const
	{
		return bDiscoveredLocally;
	}
	void MarkDiscoveredLocally()
	{
		bDiscoveredLocally = true;
	}
	bool GetIsLookedAtForUse() const
	{
		return bIsLookedAtForUse;
	}
	bool GetIsLookedAtForDismantle() const
	{
		return bIsLookedAtForDismantle;
	}

  protected:
	UPROPERTY(VisibleAnywhere, Category = "TricksitCam")
	TObjectPtr<USceneComponent> SceneRoot = nullptr;

	UPROPERTY(VisibleAnywhere, Category = "TricksitCam")
	TObjectPtr<USphereComponent> InteractSphere = nullptr;

	UPROPERTY(VisibleAnywhere, Category = "TricksitCam")
	TObjectPtr<UStaticMeshComponent> SilhouetteMesh = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<USceneComponent> RuntimeMarkerComponent = nullptr;

	UPROPERTY(SaveGame, ReplicatedUsing = OnRep_LandmarkConfig)
	FString LandmarkName = TEXT("Tricksit Spot");

	UPROPERTY(SaveGame, ReplicatedUsing = OnRep_LandmarkConfig)
	int32 BonusPoints = 1000;

	UPROPERTY(SaveGame, ReplicatedUsing = OnRep_LandmarkConfig)
	uint8 ConditionType = 0;

	UPROPERTY(SaveGame, ReplicatedUsing = OnRep_LandmarkConfig)
	float TriggerRadiusCm = 800.0f;

	UPROPERTY(SaveGame, ReplicatedUsing = OnRep_LandmarkConfig)
	float CooldownSec = 6.0f;

	UPROPERTY(SaveGame, ReplicatedUsing = OnRep_LandmarkConfig)
	FString GapPairTag;

	UPROPERTY(SaveGame, ReplicatedUsing = OnRep_LandmarkConfig)
	uint8 GapRole = 0;

	UPROPERTY(SaveGame, ReplicatedUsing = OnRep_LandmarkConfig)
	float VisibleDistanceCm = 6500.0f;

	UPROPERTY(SaveGame, ReplicatedUsing = OnRep_LandmarkConfig)
	bool bHiddenUntilDiscovered = false;

  private:
	float HoverBaseZ = 0.0f;
	bool bIsLookedAtForUse = false;
	bool bIsLookedAtForDismantle = false;
	bool bDiscoveredLocally = false;
};

UCLASS()
class FACTORYCARTSLEDDING_API UCupSledTricksitCamDescriptor : public UFGBuildingDescriptor
{
	GENERATED_BODY()

  public:
	UCupSledTricksitCamDescriptor();
	void ConfigureDefaults(UTexture2D* IconTex, TSubclassOf<class UFGCategory> Category,
	                       TSubclassOf<class UFGCategory> SubCategory);
};

UCLASS()
class FACTORYCARTSLEDDING_API UCupSledTricksitCamRecipe : public UFGRecipe
{
	GENERATED_BODY()

  public:
	UCupSledTricksitCamRecipe();
};

UCLASS()
class FACTORYCARTSLEDDING_API UCupSledTricksitCamUnlock : public UFGUnlockRecipe
{
	GENERATED_BODY()

  public:
	UCupSledTricksitCamUnlock();
};

UCLASS()
class FACTORYCARTSLEDDING_API UCupSledTricksitCamSchematic : public UFGSchematic
{
	GENERATED_BODY()

  public:
	UCupSledTricksitCamSchematic();
	void ConfigureCategoryAndIcon(TSubclassOf<class UFGSchematicCategory> Category, UTexture2D* IconTex);
};

UCLASS()
class FACTORYCARTSLEDDING_API UCupSledGameWorldModule : public UGameWorldModule
{
	GENERATED_BODY()

  public:
	UCupSledGameWorldModule();
	virtual void DispatchLifecycleEvent(ELifecyclePhase Phase) override;
};
