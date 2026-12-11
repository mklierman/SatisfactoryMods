#pragma once

#include "Buildables/FGBuildable.h"
#include "Hologram/FGBuildableHologram.h"
#include "SnowGlobeMarker.generated.h"

UCLASS(Blueprintable)
class ASnowGlobeMarker : public AFGBuildable
{
	GENERATED_BODY()

public:
	static ASnowGlobeMarker* FindExistingMarker(UWorld* world);
};

UCLASS()
class ASnowGlobeMarkerHologram : public AFGBuildableHologram
{
	GENERATED_BODY()

	ASnowGlobeMarkerHologram();

	virtual void CheckValidPlacement() override;
};