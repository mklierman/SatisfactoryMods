#pragma once

#include "CoreMinimal.h"
#include "Buildables/FGBuildable.h"
#include "FGRecipe.h"
#include "FGSchematic.h"
#include "Hologram/FGBuildableHologram.h"
#include "Resources/FGBuildingDescriptor.h"
#include "Unlocks/FGUnlockRecipe.h"
#include "CupSledRespawnPointBuildable.generated.h"

class UPrimitiveComponent;
class USceneComponent;
class USphereComponent;
class UStaticMeshComponent;

UCLASS()
class FACTORYCARTSLEDDING_API ACupSledRespawnPointHologram : public AFGBuildableHologram
{
	GENERATED_BODY()

  public:
	ACupSledRespawnPointHologram();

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
 * Directional course Respawn Point / Summit Start buildable.
 * Passing near it updates your active checkpoint; tap [E] while sledding to warp back here,
 * or hold [E] (0.55s) / use /top in chat to return to the Summit Start point.
 */
UCLASS()
class FACTORYCARTSLEDDING_API ACupSledRespawnPointBuildable : public AFGBuildable
{
	GENERATED_BODY()

  public:
	ACupSledRespawnPointBuildable(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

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
	void OnRep_PointConfig();

	void DismantleOnAuthority();

	void ApplyRespawnConfigOnAuthority(const FString& InPointName, int32 InOrderIndex, bool bInIsSummitStart,
	                                   float InVisibleDistanceCm);

	const FString& GetPointName() const
	{
		return PointName;
	}
	int32 GetOrderIndex() const
	{
		return OrderIndex;
	}
	bool GetIsSummitStart() const
	{
		return bIsSummitStart;
	}
	float GetVisibleDistanceCm() const
	{
		return VisibleDistanceCm;
	}
	bool GetIsLookedAtForUse() const
	{
		return bIsLookedAtForUse;
	}
	bool GetIsLookedAtForDismantle() const
	{
		return bIsLookedAtForDismantle;
	}
	FVector GetRespawnSpawnLocation() const;
	FRotator GetRespawnSpawnRotation() const;

  protected:
	UPROPERTY(VisibleAnywhere, Category = "RespawnPoint")
	TObjectPtr<USceneComponent> SceneRoot = nullptr;

	UPROPERTY(VisibleAnywhere, Category = "RespawnPoint")
	TObjectPtr<USphereComponent> InteractSphere = nullptr;

	UPROPERTY(VisibleAnywhere, Category = "RespawnPoint")
	TObjectPtr<UStaticMeshComponent> SilhouetteMesh = nullptr;

	UPROPERTY(VisibleAnywhere, Category = "RespawnPoint")
	TObjectPtr<UStaticMeshComponent> ArrowShaftMesh = nullptr;

	UPROPERTY(VisibleAnywhere, Category = "RespawnPoint")
	TObjectPtr<UStaticMeshComponent> ArrowHeadMesh = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<USceneComponent> RuntimeMarkerComponent = nullptr;

	UPROPERTY(SaveGame, ReplicatedUsing = OnRep_PointConfig)
	FString PointName = TEXT("Respawn Point");

	UPROPERTY(SaveGame, ReplicatedUsing = OnRep_PointConfig)
	int32 OrderIndex = 1;

	UPROPERTY(SaveGame, ReplicatedUsing = OnRep_PointConfig)
	bool bIsSummitStart = false;

	UPROPERTY(SaveGame, ReplicatedUsing = OnRep_PointConfig)
	float VisibleDistanceCm = 9000.0f;

  private:
	bool bIsLookedAtForUse = false;
	bool bIsLookedAtForDismantle = false;
};

UCLASS()
class FACTORYCARTSLEDDING_API UCupSledRespawnPointDescriptor : public UFGBuildingDescriptor
{
	GENERATED_BODY()

  public:
	UCupSledRespawnPointDescriptor();
	void ConfigureDefaults(UTexture2D* IconTex, TSubclassOf<class UFGCategory> Category,
	                       TSubclassOf<class UFGCategory> SubCategory);
};

UCLASS()
class FACTORYCARTSLEDDING_API UCupSledRespawnPointRecipe : public UFGRecipe
{
	GENERATED_BODY()

  public:
	UCupSledRespawnPointRecipe();
};

UCLASS()
class FACTORYCARTSLEDDING_API UCupSledRespawnPointUnlock : public UFGUnlockRecipe
{
	GENERATED_BODY()

  public:
	UCupSledRespawnPointUnlock();
};

UCLASS()
class FACTORYCARTSLEDDING_API UCupSledRespawnPointSchematic : public UFGSchematic
{
	GENERATED_BODY()

  public:
	UCupSledRespawnPointSchematic();
	void ConfigureCategoryAndIcon(TSubclassOf<class UFGSchematicCategory> Category, UTexture2D* IconTex);
};
