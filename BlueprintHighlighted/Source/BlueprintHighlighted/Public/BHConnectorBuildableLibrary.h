#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Buildables/FGBuildableFactory.h"
#include "Equipment/FGBuildGunDismantle.h"
#include "FGFactoryBlueprintTypes.h"
#include "BHConnectorBuildableLibrary.generated.h"

class AFGBuildable;
class AFGBuildableWire;
class AFGBlueprintSubsystem;
class UFGCircuitConnectionComponent;

/** Copies buildable state and connections for the Quick Blueprint capture graph. */
UCLASS()
class BLUEPRINTHIGHLIGHTED_API UBHConnectorBuildableLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * Duplicates BuildableToCopy at Transform, correctly carrying over spline/connection data for
	 * spline buildables (belt, pipe, hypertube, rail) and using the native duplicate path for lifts.
	 * Returns nullptr on failure - caller should treat that the same as a SpawnBuildableFromClass failure.
	 */
	UFUNCTION(BlueprintCallable, Category = "BlueprintHighlighted", meta = (WorldContext = "WorldContextObject"))
	static AFGBuildable* SpawnConnectorBuildableCopy(
		UObject* WorldContextObject,
		AFGBuildable* BuildableToCopy,
		TSubclassOf<AFGBuildable> BuildableClass,
		const FTransform& Transform);

	/** Copies selected personnel elevator shafts with all their floor stops before the ordinary spawn pass. */
	UFUNCTION(BlueprintCallable, Category = "BlueprintHighlighted", meta = (WorldContext = "WorldContextObject"))
	static void CopySelectedElevators(
		UObject* WorldContextObject,
		const TArray<AFGBuildable*>& SelectedBuildables,
		UPARAM(ref) TArray<AFGBuildable*>& NewBuildables,
		UPARAM(ref) TMap<AFGBuildable*, AFGBuildable*>& OldToNewBuildables,
		UPARAM(ref) int32& NumIgnored);

	/**
	 * Second-pass helper for wires: wires aren't spline buildables, they're just a connection between
	 * two other buildables' connectors, so they can only be reconstructed AFTER both endpoint buildables
	 * have already been duplicated. Call this once per original wire, passing the NEW copies of the wire's
	 * two endpoint buildables (in the same order the wire's own connectors were on the originals).
	 * Returns nullptr on failure (e.g. if the matching connector couldn't be found on the new buildable).
	 */
	UFUNCTION(BlueprintCallable, Category = "BlueprintHighlighted", meta = (WorldContext = "WorldContextObject"))
	static AFGBuildableWire* DuplicateWireBetweenNewBuildables(
		UObject* WorldContextObject,
		AFGBuildableWire* WireToCopy,
		AFGBuildable* NewFirstBuildable,
		AFGBuildable* NewSecondBuildable);

	/**
	 * Call once per item right after SpawnConnectorBuildableCopy, inside the same loop that duplicates
	 * the whole selection. Records OriginalBuildable -> NewBuildable in OldToNewBuildables, then looks
	 * at every belt/pipe/rail connector on OriginalBuildable: if the neighbor it was connected to has
	 * ALREADY been duplicated (i.e. is already a key in the map), links the matching new connectors
	 * together. Because it checks every connection (not just "forward" ones), it doesn't matter which
	 * order the selection is processed in - each real connection gets created exactly once, whichever
	 * of its two buildables is processed second.
	 *
	 * This exists because AFGBuildableConveyorBelt/PipeBase::SetupConnections() is a no-op stub in this
	 * SDK build (empty body, does not search by proximity or anything else) - it cannot be used to wire
	 * up a spawned copy, so connections have to be reconstructed explicitly from the original topology,
	 * the same way DuplicateWireBetweenNewBuildables already does for wires.
	 */
	UFUNCTION(BlueprintCallable, Category = "BlueprintHighlighted")
	static void ReconnectSpawnedBuildable(
		AFGBuildable* OriginalBuildable,
		AFGBuildable* NewBuildable,
		UPARAM(ref) TMap<AFGBuildable*, AFGBuildable*>& OldToNewBuildables);

	UFUNCTION(BlueprintCallable, Category = "BlueprintHighlighted")
	static void CopyBuildableSettings(AFGBuildable* OriginalBuildable, AFGBuildable* NewBuildable);

	UFUNCTION(BlueprintCallable, Category = "BlueprintHighlighted")
	static void SetPotential(AFGBuildableFactory* building, float newPotential);

	UFUNCTION(BlueprintCallable, Category = "BlueprintHighlighted", meta = (WorldContext = "WorldContextObject"))
	static void AllowLiftAttachmentsInBlueprints(UObject* WorldContextObject);

	UFUNCTION(BlueprintCallable, Category = "BlueprintHighlighted")
	static bool TryWriteBlueprint(AFGBlueprintSubsystem* BlueprintSubsystem, const FBlueprintRecord& Record,
		const FTransform& BlueprintOrigin, const TArray<AFGBuildable*>& Buildables, FIntVector Dimensions, bool bOverwriteConfirmed);

	UFUNCTION(BlueprintCallable, Category = "BlueprintHighlighted")
	static AActor* GetFirstHighlightedDismantleActor(UFGBuildGunStateDismantle* DismantleState);

	static void InstallDismantleHighlightTracking();

	static void RefreshBuildableInstances(AFGBuildable* Buildable);
};
