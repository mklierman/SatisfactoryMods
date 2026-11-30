#include "Engine/CupSledTricksitIcon.h"

#if !UE_SERVER
#include "Engine/Texture2D.h"
#include "RenderUtils.h"
#include "TextureResource.h"

namespace
{
TWeakObjectPtr<UTexture2D> GCachedTricksitIcon;

void FillRectRGBA(TArray<uint8>& Pixels, int32 TexSize, int32 X0, int32 Y0, int32 X1, int32 Y1, const FColor& Col)
{
	const int32 MinX = FMath::Clamp(X0, 0, TexSize - 1);
	const int32 MaxX = FMath::Clamp(X1, 0, TexSize - 1);
	const int32 MinY = FMath::Clamp(Y0, 0, TexSize - 1);
	const int32 MaxY = FMath::Clamp(Y1, 0, TexSize - 1);
	for (int32 Y = MinY; Y <= MaxY; ++Y)
	{
		for (int32 X = MinX; X <= MaxX; ++X)
		{
			const int32 Idx = (Y * TexSize + X) * 4;
			Pixels[Idx + 0] = Col.B;
			Pixels[Idx + 1] = Col.G;
			Pixels[Idx + 2] = Col.R;
			Pixels[Idx + 3] = Col.A;
		}
	}
}

void FillCircleRGBA(TArray<uint8>& Pixels, int32 TexSize, float Cx, float Cy, float Radius, const FColor& Col)
{
	const float R2 = Radius * Radius;
	const int32 MinX = FMath::Clamp(FMath::FloorToInt(Cx - Radius), 0, TexSize - 1);
	const int32 MaxX = FMath::Clamp(FMath::CeilToInt(Cx + Radius), 0, TexSize - 1);
	const int32 MinY = FMath::Clamp(FMath::FloorToInt(Cy - Radius), 0, TexSize - 1);
	const int32 MaxY = FMath::Clamp(FMath::CeilToInt(Cy + Radius), 0, TexSize - 1);
	for (int32 Y = MinY; Y <= MaxY; ++Y)
	{
		for (int32 X = MinX; X <= MaxX; ++X)
		{
			const float Dx = static_cast<float>(X) - Cx;
			const float Dy = static_cast<float>(Y) - Cy;
			if ((Dx * Dx + Dy * Dy) <= R2)
			{
				const int32 Idx = (Y * TexSize + X) * 4;
				Pixels[Idx + 0] = Col.B;
				Pixels[Idx + 1] = Col.G;
				Pixels[Idx + 2] = Col.R;
				Pixels[Idx + 3] = Col.A;
			}
		}
	}
}
} // namespace

UTexture2D* CupSledTricksitIcon::GetOrCreateIconTexture()
{
	if (GCachedTricksitIcon.IsValid())
	{
		return GCachedTricksitIcon.Get();
	}

	constexpr int32 Size = 256;
	UTexture2D* Tex = UTexture2D::CreateTransient(Size, Size, PF_B8G8R8A8);
	if (!IsValid(Tex))
	{
		return nullptr;
	}

	Tex->AddToRoot();
	Tex->SRGB = true;
	Tex->Filter = TF_Bilinear;
	Tex->AddressX = TA_Clamp;
	Tex->AddressY = TA_Clamp;

	TArray<uint8> Pixels;
	Pixels.SetNumZeroed(Size * Size * 4);

	const FColor Black(16, 18, 22, 255);
	const FColor FicsitOrange(250, 149, 41, 255);
	const FColor CreamWhite(246, 248, 252, 255);
	const FColor DarkSlate(34, 40, 50, 238);
	const FColor CyanLens(72, 210, 255, 255);
	const FColor RecRed(235, 58, 52, 255);

	// Outer Ficsit-orange ring + dark rounded badge backing for high-visibility airborne silhouettes
	FillCircleRGBA(Pixels, Size, 128.0f, 128.0f, 122.0f, Black);
	FillCircleRGBA(Pixels, Size, 128.0f, 128.0f, 117.0f, FicsitOrange);
	FillCircleRGBA(Pixels, Size, 128.0f, 128.0f, 108.0f, DarkSlate);

	// Dual cinema film reels at top
	FillCircleRGBA(Pixels, Size, 80.0f, 76.0f, 36.0f, Black);
	FillCircleRGBA(Pixels, Size, 80.0f, 76.0f, 28.0f, CreamWhite);
	FillCircleRGBA(Pixels, Size, 80.0f, 76.0f, 10.0f, FicsitOrange);

	FillCircleRGBA(Pixels, Size, 152.0f, 76.0f, 36.0f, Black);
	FillCircleRGBA(Pixels, Size, 152.0f, 76.0f, 28.0f, CreamWhite);
	FillCircleRGBA(Pixels, Size, 152.0f, 76.0f, 10.0f, FicsitOrange);

	// Cinema camera body (orange housing with crisp black trim)
	FillRectRGBA(Pixels, Size, 44, 104, 184, 188, Black);
	FillRectRGBA(Pixels, Size, 50, 110, 178, 182, FicsitOrange);
	FillRectRGBA(Pixels, Size, 60, 124, 148, 168, CreamWhite);

	// Lens barrel flaring right
	FillRectRGBA(Pixels, Size, 176, 120, 216, 172, Black);
	FillRectRGBA(Pixels, Size, 182, 126, 210, 166, CreamWhite);
	for (int32 Y = 108; Y <= 184; ++Y)
	{
		const int32 Spread = FMath::Abs(Y - 146) / 3;
		const int32 XStart = 208;
		const int32 XEnd = 228 - Spread;
		if (XEnd >= XStart)
		{
			FillRectRGBA(Pixels, Size, XStart, Y, XEnd, Y, CyanLens);
		}
	}

	// Crisp red REC indicator light
	FillCircleRGBA(Pixels, Size, 68.0f, 136.0f, 8.0f, RecRed);

	FTexturePlatformData* PlatformData = Tex->GetPlatformData();
	if (PlatformData && PlatformData->Mips.Num() > 0)
	{
		void* MipData = PlatformData->Mips[0].BulkData.Lock(LOCK_READ_WRITE);
		if (MipData)
		{
			FMemory::Memcpy(MipData, Pixels.GetData(), Pixels.Num());
			PlatformData->Mips[0].BulkData.Unlock();
		}
		Tex->UpdateResource();
	}

	GCachedTricksitIcon = Tex;
	return Tex;
}
#endif
