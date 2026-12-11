#pragma once

#include "CoreMinimal.h"
#include "HAL/PlatformTime.h"

class FRHICommandListImmediate;
class FRHIBuffer;
class FRHIGPUBufferReadback;
class FStaticMeshRenderData;

struct FSnowGlobeClippingSection
{
	uint32 FirstIndex;
	uint32 TriangleCount;
	int32 MaterialIndex;
};

struct FSnowGlobeClippingVertex
{
	FVector Position;
	FVector Normal;
	FVector Tangent;
	FVector2D UVs[4];
	FLinearColor Color;
	float TangentSign;
};

class FSnowGlobeMeshReadback : public TSharedFromThis<FSnowGlobeMeshReadback, ESPMode::ThreadSafe>
{
public:
	FSnowGlobeMeshReadback();
	~FSnowGlobeMeshReadback();

	void Request(const FStaticMeshRenderData* renderData, bool allowDetailedMesh);
	bool IsReady();
	bool CanEvict() const;
	bool HasMesh() const;
	FVector GetPosition(uint32 index) const;
	FSnowGlobeClippingVertex GetVertex(uint32 index) const;
	uint32 GetIndex(uint32 index) const;

	TArray<FSnowGlobeClippingSection> Sections;
	uint32 VertexCount = 0;
	uint32 IndexCount = 0;

	struct FBufferCopy
	{
		TArray<uint8> Bytes;
		TUniquePtr<FRHIGPUBufferReadback> Copy;
		uint32 Size = 0;

		void Begin(FRHICommandListImmediate& commands, FRHIBuffer& buffer, uint32 size);
		bool IsReady() const;
		bool Finish();
	};

	void BeginOnRenderThread(FRHICommandListImmediate& commands, const FStaticMeshRenderData& data, bool allowDetailedMesh);
	void PollOnRenderThread();

	FBufferCopy positions;
	FBufferCopy indices;
	FBufferCopy tangents;
	FBufferCopy textureCoordinates;
	FBufferCopy colors;
	uint32 uvCount = 0;
	bool longIndices = false;
	bool fullPrecisionUVs = false;
	bool highPrecisionTangents = false;
	TAtomic<bool> complete{false};
	TAtomic<bool> pollQueued{false};
	bool checkedResult = false;
	double started;
};
