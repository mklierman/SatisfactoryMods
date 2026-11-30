#pragma once

#include "CoreMinimal.h"

class UTexture2D;

/**
 * Generates and caches a crisp 256x256 FicsIt-Cam cinema camera icon texture
 * used by the floating Tricksit Cam world marker and build menu descriptor.
 */
namespace CupSledTricksitIcon
{
#if !UE_SERVER
UTexture2D* GetOrCreateIconTexture();
#else
inline UTexture2D* GetOrCreateIconTexture()
{
	return nullptr;
}
#endif
} // namespace CupSledTricksitIcon
