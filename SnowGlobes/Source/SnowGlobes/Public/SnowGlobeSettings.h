#pragma once

#include "CoreMinimal.h"
#include "SnowGlobeSettings.generated.h"

UENUM(BlueprintType)
enum class ESnowGlobeCameraField : uint8
{
	Heading UMETA(DisplayName = "Rotation"),
	Tilt UMETA(DisplayName = "Tilt"),
	Width UMETA(DisplayName = "Frame Width"),
	AimHeight UMETA(DisplayName = "Aim Height"),
	SnowFillHeight UMETA(DisplayName = "Snow Fill Height")
};

UENUM(BlueprintType)
enum class ESnowGlobeEffect : uint8
{
	Snowfall,
	SnowCover
};

USTRUCT(BlueprintType)
struct FSnowGlobeSettings
{
	GENERATED_BODY()

	static const float IsometricTilt;

	FSnowGlobeSettings();

	bool operator==(const FSnowGlobeSettings& Other) const;

	UPROPERTY(SaveGame, BlueprintReadWrite)
	float Heading;

	UPROPERTY(SaveGame, BlueprintReadWrite)
	float Tilt;

	UPROPERTY(SaveGame, BlueprintReadWrite)
	float Width;

	UPROPERTY(SaveGame, BlueprintReadWrite)
	float AimHeight;

	UPROPERTY(SaveGame, BlueprintReadWrite)
	bool SnowfallEnabled;

	UPROPERTY(SaveGame, BlueprintReadWrite)
	bool SnowCoverEnabled;

	UPROPERTY(SaveGame, BlueprintReadWrite)
	float SnowFillHeight;
};

