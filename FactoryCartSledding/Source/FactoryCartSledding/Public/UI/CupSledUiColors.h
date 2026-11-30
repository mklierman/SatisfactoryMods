#pragma once

#if !UE_SERVER
#include "CoreMinimal.h"
#include "Core/SledTypes.h"

namespace CupSled::UI
{
inline uint8 Srgb01ChannelToByte(double Channel01)
{
	const double Safe = FMath::IsFinite(Channel01) ? FMath::Clamp(Channel01, 0.0, 1.0) : 0.0;
	return static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(Safe * 255.0), 0, 255));
}

inline FLinearColor Srgb01ToLinear(double R, double G, double B, float Alpha = 1.0f)
{
	FLinearColor Out = FLinearColor::FromSRGBColor(
	    FColor(Srgb01ChannelToByte(R), Srgb01ChannelToByte(G), Srgb01ChannelToByte(B), 255));
	Out.A = FMath::IsFinite(Alpha) ? FMath::Clamp(Alpha, 0.0f, 1.0f) : 1.0f;
	return Out;
}

inline FLinearColor Srgb01ToLinear(const CupSled::Core::DVec3& Rgb, float Alpha = 1.0f)
{
	return Srgb01ToLinear(Rgb.X, Rgb.Y, Rgb.Z, Alpha);
}
} // namespace CupSled::UI
#endif
