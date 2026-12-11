// Set the defaults for new globes.

#include "SnowGlobeSettings.h"

const float FSnowGlobeSettings::IsometricTilt = 35.0f;

FSnowGlobeSettings::FSnowGlobeSettings()
	: Heading(135.0f)
	, Tilt(IsometricTilt)
	, Width(64.0f)
	, AimHeight(12.0f)
	, SnowfallEnabled(true)
	, SnowCoverEnabled(true)
	, SnowFillHeight(-1.0f)
{}

bool FSnowGlobeSettings::operator==(const FSnowGlobeSettings& other) const = default;

