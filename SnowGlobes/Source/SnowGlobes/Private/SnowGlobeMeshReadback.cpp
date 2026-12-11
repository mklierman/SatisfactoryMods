// Copy mesh geometry from the GPU

#include "SnowGlobeMeshReadback.h"

#include "RHIGPUReadback.h"
#include "RenderingThread.h"
#include "StaticMeshResources.h"

namespace
{
	template <typename T>
	T ReadMeshBuffer(const TArray<uint8>& bytes, uint32 index)
	{
		T value;
		FMemory::Memcpy(&value, bytes.GetData() + index * sizeof(T), sizeof(T));
		return value;
	}

	template <typename Packed>
	void ReadMeshTangents(const TArray<uint8>& bytes, uint32 index, FSnowGlobeClippingVertex& vertex)
	{
		const auto data = ReadMeshBuffer<TStaticMeshVertexTangentDatum<Packed>>(bytes, index);
		vertex.Tangent = FVector(data.GetTangentX());
		const FVector4f normal = data.GetTangentZ();
		vertex.Normal = FVector(normal.X, normal.Y, normal.Z);
		vertex.TangentSign = normal.W;
	}
}

FSnowGlobeMeshReadback::FSnowGlobeMeshReadback() : started(FPlatformTime::Seconds()) {}
FSnowGlobeMeshReadback::~FSnowGlobeMeshReadback() = default;

void FSnowGlobeMeshReadback::FBufferCopy::Begin(FRHICommandListImmediate& commands, FRHIBuffer& buffer, uint32 size)
{
	Size = size;
	Copy = MakeUnique<FRHIGPUBufferReadback>(TEXT("SnowGlobeBuilding"));
	Copy->EnqueueCopy(commands, &buffer, Size);
}

bool FSnowGlobeMeshReadback::FBufferCopy::IsReady() const
{
	return !Copy || Copy->IsReady();
}

bool FSnowGlobeMeshReadback::FBufferCopy::Finish()
{
	if (!Copy)
	{
		return true;
	}

	const void* source = Copy->Lock(Size);
	if (source)
	{
		Bytes.SetNumUninitialized(Size);
		FMemory::Memcpy(Bytes.GetData(), source, Size);
		Copy->Unlock();
	}

	Copy.Reset();
	return source != nullptr;
}

void FSnowGlobeMeshReadback::Request(const FStaticMeshRenderData* renderData, bool allowDetailedMesh)
{
	if (!renderData || !GDynamicRHI)
	{
		complete.Store(true);
		return;
	}

	ENQUEUE_RENDER_COMMAND(SnowGlobeRequestBuildingMesh)(
		[request = AsShared(), renderData, allowDetailedMesh](FRHICommandListImmediate& commands)
		{
			request->BeginOnRenderThread(commands, *renderData, allowDetailedMesh);
		});
}

void FSnowGlobeMeshReadback::BeginOnRenderThread(FRHICommandListImmediate& commands, const FStaticMeshRenderData& data,
	bool allowDetailedMesh)
{
	int32 maxTriangles = 24000;
	int32 maxVertices = 48000;

	if (allowDetailedMesh)
	{
		maxTriangles = 64000;
		maxVertices = 96000;
	}

	for (int32 index = data.CurrentFirstLODIdx; index < data.LODResources.Num(); ++index)
	{
		const FStaticMeshLODResources& lod = data.LODResources[index];
		const auto& vertexBuffers = lod.VertexBuffers;
		const auto& attributes = vertexBuffers.StaticMeshVertexBuffer;
		FRHIBuffer* positionBuffer = vertexBuffers.PositionVertexBuffer.VertexBufferRHI.GetReference();
		FRHIBuffer* indexBuffer = lod.IndexBuffer.IndexBufferRHI.GetReference();
		FRHIBuffer* tangentBuffer = attributes.TangentsVertexBuffer.VertexBufferRHI.GetReference();
		FRHIBuffer* uvBuffer = attributes.TexCoordVertexBuffer.VertexBufferRHI.GetReference();

		if (!positionBuffer || !indexBuffer || !tangentBuffer || !uvBuffer ||
			lod.GetNumTriangles() > maxTriangles || lod.GetNumVertices() > maxVertices)
		{
			continue;
		}

		const uint32 vertices = vertexBuffers.PositionVertexBuffer.GetNumVertices();
		const uint32 indexCount = lod.IndexBuffer.GetNumIndices();
		const uint32 positionBytes = vertices * sizeof(FVector3f);
		const bool uses32BitIndices = lod.IndexBuffer.Is32Bit();
		const bool usesFullPrecisionUVs = attributes.GetUseFullPrecisionUVs();
		const bool usesHighPrecisionTangents = attributes.GetUseHighPrecisionTangentBasis();

		uint32 indexStride = sizeof(uint16);
		if (uses32BitIndices)
		{
			indexStride = sizeof(uint32);
		}

		uint32 tangentStride = sizeof(TStaticMeshVertexTangentDatum<FPackedNormal>);
		if (usesHighPrecisionTangents)
		{
			tangentStride = sizeof(TStaticMeshVertexTangentDatum<FPackedRGBA16N>);
		}

		uint32 uvStride = sizeof(FVector2DHalf);
		if (usesFullPrecisionUVs)
		{
			uvStride = sizeof(FVector2f);
		}

		const uint32 indexBytes = indexCount * indexStride;
		const uint32 tangentBytes = vertices * tangentStride;
		const uint32 uvBytes = vertices * attributes.GetNumTexCoords() * uvStride;

		if (vertices == 0 || indexCount == 0 || uvBytes == 0 ||
			positionBytes > positionBuffer->GetSize() || indexBytes > indexBuffer->GetSize() ||
			tangentBytes > tangentBuffer->GetSize() || uvBytes > uvBuffer->GetSize() ||
			vertexBuffers.PositionVertexBuffer.GetStride() != sizeof(FVector3f))
		{
			continue;
		}

		VertexCount = vertices;
		IndexCount = indexCount;
		uvCount = attributes.GetNumTexCoords();
		longIndices = uses32BitIndices;
		fullPrecisionUVs = usesFullPrecisionUVs;
		highPrecisionTangents = usesHighPrecisionTangents;

		for (const FStaticMeshSection& section : lod.Sections)
		{
			Sections.Add({section.FirstIndex, section.NumTriangles, section.MaterialIndex});
		}

		positions.Begin(commands, *positionBuffer, positionBytes);
		indices.Begin(commands, *indexBuffer, indexBytes);
		tangents.Begin(commands, *tangentBuffer, tangentBytes);
		textureCoordinates.Begin(commands, *uvBuffer, uvBytes);

		FRHIBuffer* colorBuffer = vertexBuffers.ColorVertexBuffer.VertexBufferRHI.GetReference();
		const uint32 colorBytes = vertices * sizeof(FColor);
		if (colorBuffer && vertexBuffers.ColorVertexBuffer.GetNumVertices() == vertices && colorBuffer->GetSize() >= colorBytes)
		{
			colors.Begin(commands, *colorBuffer, colorBytes);
		}

		return;
	}

	complete.Store(true);
}

void FSnowGlobeMeshReadback::PollOnRenderThread()
{
	if (positions.IsReady() && indices.IsReady() && tangents.IsReady() && textureCoordinates.IsReady() && colors.IsReady())
	{
		const bool positionsReady = positions.Finish();
		const bool indicesReady = indices.Finish();
		const bool tangentsReady = tangents.Finish();
		const bool uvReady = textureCoordinates.Finish();
		colors.Finish();

		if (!positionsReady || !indicesReady || !tangentsReady || !uvReady)
		{
			Sections.Reset();
		}

		complete.Store(true);
	}

	pollQueued.Store(false);
}

bool FSnowGlobeMeshReadback::IsReady()
{
	if (complete.Load() || FPlatformTime::Seconds() - started > 2.0)
	{
		checkedResult = true;
		return true;
	}

	if (!pollQueued.Exchange(true))
	{
		ENQUEUE_RENDER_COMMAND(SnowGlobePollBuildingMesh)(
			[request = AsShared()](FRHICommandListImmediate&)
			{
				if (!request->complete.Load())
				{
					request->PollOnRenderThread();
				}
			});
	}

	return false;
}

bool FSnowGlobeMeshReadback::CanEvict() const
{
	return checkedResult;
}

bool FSnowGlobeMeshReadback::HasMesh() const
{
	return complete.Load() && !Sections.IsEmpty();
}

FVector FSnowGlobeMeshReadback::GetPosition(uint32 index) const
{
	return FVector(ReadMeshBuffer<FVector3f>(positions.Bytes, index));
}

FSnowGlobeClippingVertex FSnowGlobeMeshReadback::GetVertex(uint32 index) const
{
	FSnowGlobeClippingVertex vertex;
	vertex.Position = GetPosition(index);
	if (highPrecisionTangents)
	{
		ReadMeshTangents<FPackedRGBA16N>(tangents.Bytes, index, vertex);
	}
	else
	{
		ReadMeshTangents<FPackedNormal>(tangents.Bytes, index, vertex);
	}

	for (uint32 channel = 0; channel < 4; ++channel)
	{
		vertex.UVs[channel] = FVector2D::ZeroVector;
		if (channel < uvCount)
		{
			const uint32 uvIndex = index * uvCount + channel;
			if (fullPrecisionUVs)
			{
				vertex.UVs[channel] = FVector2D(ReadMeshBuffer<FVector2f>(textureCoordinates.Bytes, uvIndex));
			}
			else
			{
				const FVector2DHalf half = ReadMeshBuffer<FVector2DHalf>(textureCoordinates.Bytes, uvIndex);
				vertex.UVs[channel] = FVector2D(half.X.GetFloat(), half.Y.GetFloat());
			}
		}
	}

	vertex.Color = FLinearColor::White;
	if (!colors.Bytes.IsEmpty())
	{
		vertex.Color = FLinearColor::FromSRGBColor(ReadMeshBuffer<FColor>(colors.Bytes, index));
	}

	return vertex;
}

uint32 FSnowGlobeMeshReadback::GetIndex(uint32 index) const
{
	if (longIndices)
	{
		return ReadMeshBuffer<uint32>(indices.Bytes, index);
	}

	return ReadMeshBuffer<uint16>(indices.Bytes, index);
}
