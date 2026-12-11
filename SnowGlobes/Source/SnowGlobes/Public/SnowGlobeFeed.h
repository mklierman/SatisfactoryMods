#pragma once

#include "CoreMinimal.h"
#include "SnowGlobeFeed.generated.h"

UENUM(BlueprintType)
enum class ESnowGlobeFeed : uint8
{
	Hub UMETA(DisplayName = "HUB"),
	SpaceElevator UMETA(DisplayName = "Space Elevator"),
	FicsmasTree UMETA(DisplayName = "Ficsmas Tree"),
	Custom UMETA(DisplayName = "Custom"),
	Count UMETA(Hidden)
};

enum : int32
{
	SnowGlobeFeedCount = static_cast<int32>(ESnowGlobeFeed::Count)
};