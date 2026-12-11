#pragma once

#include "CoreMinimal.h"

namespace SnowGlobeScene
{
	using FTriangleWeights = TArray<FVector, TInlineAllocator<36>>;
	
	FTriangleWeights ClipTriangleToSphere(const FVector (&points)[3], const FVector& normal, double radius,	int32 sides, bool alignWithFirstEdge = false);
}
