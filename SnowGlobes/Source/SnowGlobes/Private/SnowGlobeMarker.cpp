// Find the Custom globe's marker and enforce the one-marker placement limit

#include "SnowGlobeMarker.h"

#include "EngineUtils.h"
#include "FGConstructDisqualifier.h"

ASnowGlobeMarker* ASnowGlobeMarker::FindExistingMarker(UWorld* world)
{
	for (TActorIterator<ASnowGlobeMarker> candidate(world); candidate; ++candidate)
	{
		ASnowGlobeMarker* marker = *candidate;
		if (marker->GetIsDismantled() || marker->IsActorBeingDestroyed())
		{
			continue;
		}

		return marker;
	}

	return nullptr;
}

ASnowGlobeMarkerHologram::ASnowGlobeMarkerHologram()
{
	mCanBePlacedInBlueprintDesigner = false;
}

void ASnowGlobeMarkerHologram::CheckValidPlacement()
{
	Super::CheckValidPlacement();
	if (ASnowGlobeMarker::FindExistingMarker(GetWorld()))
	{
		AddConstructDisqualifier(UFGCDUniqueBuilding::StaticClass());
	}
}
