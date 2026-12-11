// Build the miniature landscape from streamed terrain heights and color it by ground type

#include "SnowGlobeMiniatureComponent.h"

#include "Engine/World.h"
#include "EngineUtils.h"
#include "LandscapeHeightfieldCollisionComponent.h"
#include "LandscapeProxy.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "ProceduralMeshComponent.h"

namespace
{
	struct FSnowGlobeGroundVertex
	{
		FVector Position = FVector::ZeroVector;
		FVector Normal = FVector::UpVector;
		FLinearColor Color = FLinearColor::White;
		bool Valid = false;
	};

	struct FSnowGlobeGroundMesh
	{
		TArray<FVector> Vertices;
		TArray<FVector> Normals;
		TArray<FLinearColor> Colors;
		TArray<int32> Triangles;
	};

	FLinearColor GroundColor(const UPhysicalMaterial* material)
	{
		if (material)
		{
			// Hope these colors look ok
			const FString name = material->GetName();
			if (name.Contains(TEXT("Sand_Cracked")))
			{
				return FLinearColor(FColor(166, 123, 79));
			}
			if (name.Contains(TEXT("Sand")))
			{
				return FLinearColor(FColor(190, 153, 105));
			}
			if (name.Contains(TEXT("Gravel")))
			{
				return FLinearColor(FColor(137, 124, 105));
			}
			if (name.Contains(TEXT("Rock")))
			{
				return FLinearColor(FColor(110, 104, 95));
			}
			if (name.Contains(TEXT("Moist")))
			{
				return FLinearColor(FColor(114, 91, 61));
			}
			if (name.Contains(TEXT("Soil")))
			{
				return FLinearColor(FColor(143, 113, 73));
			}
			if (name.Contains(TEXT("Grass_High")))
			{
				return FLinearColor(FColor(101, 131, 62));
			}
		}
		return FLinearColor(FColor(123, 145, 76));
	}

	void SampleGround(FSnowGlobeGroundVertex& sample, const FVector& position, const FTransform& worldToGlobe, TConstArrayView<ULandscapeHeightfieldCollisionComponent*> tiles)
	{
		for (ULandscapeHeightfieldCollisionComponent* tile : tiles)
		{
			if (!tile->Bounds.GetBox().IsInsideOrOnXY(position) || tile->CollisionScale <= 0.0f)
			{
				continue;
			}

			const FTransform& transform = tile->GetComponentTransform();
			const FVector point = transform.InverseTransformPosition(position);
			const double x = point.X / tile->CollisionScale;
			const double y = point.Y / tile->CollisionScale;
			constexpr double edgeTolerance = 0.0001;
			const double maxCoordinate = tile->CollisionSizeQuads;

			if (maxCoordinate <= 0.0 || x < -edgeTolerance || y < -edgeTolerance ||	x > maxCoordinate + edgeTolerance || y > maxCoordinate + edgeTolerance)
			{
				continue;
			}

			const float sampleX = FMath::Clamp(x, 0.0, maxCoordinate - edgeTolerance);
			const float sampleY = FMath::Clamp(y, 0.0, maxCoordinate - edgeTolerance);
			const TOptional<float> height = tile->GetHeight(sampleX, sampleY, EHeightfieldSource::Complex);
			if (!height.IsSet())
			{
				continue;
			}

			const FVector surface(position.X, position.Y, transform.TransformPositionNoScale(FVector(0, 0, height.GetValue())).Z);
			sample.Position = worldToGlobe.TransformPosition(surface);
			sample.Color = GroundColor(tile->GetPhysicalMaterial(sampleX, sampleY, EHeightfieldSource::Complex));
			sample.Valid = true;

			return;
		}
	}

	int32 AddGroundVertex(FSnowGlobeGroundMesh& mesh, const FSnowGlobeGroundVertex& vertex)
	{
		mesh.Normals.Add(vertex.Normal);
		mesh.Colors.Add(vertex.Color);

		return mesh.Vertices.Add(vertex.Position);
	}

	void AddGroundTriangle(FSnowGlobeGroundMesh& mesh, TConstArrayView<FSnowGlobeGroundVertex> samples,	int32 a, int32 b, int32 c, double radius)
	{
		const int32 corners[] = {a, b, c};
		const double radiusSquared = FMath::Square(radius);
		int32 insideCount = 0;

		for (int32 index : corners)
		{
			if (!samples[index].Valid)
			{
				return;
			}
			if (samples[index].Position.SizeSquared() <= radiusSquared)
			{
				++insideCount;
			}
		}

		if (insideCount == 3)
		{
			mesh.Triangles.Append(corners, 3);
			return;
		}

		if (insideCount == 0)
		{
			return;
		}

		TArray<int32, TInlineAllocator<4>> clipped;

		for (int32 edge = 0; edge < 3; ++edge)
		{
			const int32 start = corners[edge];
			const int32 end = corners[(edge + 1) % 3];
			const FSnowGlobeGroundVertex& first = samples[start];
			const FSnowGlobeGroundVertex& second = samples[end];
			const bool startInside = first.Position.SizeSquared() <= radiusSquared;
			const bool endInside = second.Position.SizeSquared() <= radiusSquared;

			if (startInside)
			{
				clipped.Add(start);
			}

			if (startInside == endInside)
			{
				continue;
			}

			const FVector delta = second.Position - first.Position;
			const double lengthSquared = delta.SizeSquared();
			const double along = FVector::DotProduct(first.Position, delta);
			const double cutoff = FMath::Sqrt(FMath::Max(0.0, FMath::Square(along) - lengthSquared * (first.Position.SizeSquared() - radiusSquared)));
			double root = -along - cutoff;

			if (startInside)
			{
				root = -along + cutoff;
			}

			const double fraction = FMath::Clamp(root / lengthSquared, 0.0, 1.0);
			FSnowGlobeGroundVertex intersection;
			intersection.Position = FMath::Lerp(first.Position, second.Position, fraction);
			intersection.Normal = FMath::Lerp(first.Normal, second.Normal, fraction).GetSafeNormal();
			intersection.Color = FMath::Lerp(first.Color, second.Color, fraction);
			clipped.Add(AddGroundVertex(mesh, intersection));
		}

		for (int32 index = 1; index + 1 < clipped.Num(); ++index)
		{
			mesh.Triangles.Append({clipped[0], clipped[index], clipped[index + 1]});
		}
	}
}

void USnowGlobeMiniatureComponent::UpdateTerrain()
{
	const double now = GetWorld()->GetTimeSeconds();
	if (!terrainNeedsUpdate && (terrain || now < nextTerrainRetry))
	{
		return;
	}

	terrainNeedsUpdate = false;
	nextTerrainRetry = now + 2.0;

	const float radius = GetMiniatureRadius();
	const FTransform globeToWorld = worldToGlobe.Inverse();

	TArray<ULandscapeHeightfieldCollisionComponent*> tiles;
	const FBox area(feedAim - FVector(sourceRadius), feedAim + FVector(sourceRadius));

	for (TActorIterator<ALandscapeProxy> proxy(GetWorld()); proxy; ++proxy)
	{
		for (ULandscapeHeightfieldCollisionComponent* tile : proxy->CollisionComponents)
		{
			if (tile && tile->IsRegistered() && tile->Bounds.GetBox().IntersectXY(area))
			{
				tiles.Add(tile);
			}
		}
	}

	constexpr int32 cells = 32;
	const int32 stride = cells + 1;
	const double step = 2.0 * radius / cells;
	TArray<FSnowGlobeGroundVertex> samples;
	samples.SetNum(stride * stride);

	for (int32 y = 0; y < stride; ++y)
	{
		for (int32 x = 0; x < stride; ++x)
		{
			const FVector point(x * step - radius, y * step - radius, 0.0);
			if (point.SizeSquared2D() <= FMath::Square(radius + step))
			{
				SampleGround(samples[y * stride + x], globeToWorld.TransformPosition(point), worldToGlobe, tiles);
			}
		}
	}

	FSnowGlobeGroundMesh mesh;

	for (int32 y = 0; y < stride; ++y)
	{
		for (int32 x = 0; x < stride; ++x)
		{
			FSnowGlobeGroundVertex& point = samples[y * stride + x];
			const FSnowGlobeGroundVertex& right = samples[y * stride + FMath::Min(x + 1, cells)];
			const FSnowGlobeGroundVertex& up = samples[FMath::Min(y + 1, cells) * stride + x];
			if (point.Valid && right.Valid && up.Valid && x < cells && y < cells)
			{
				point.Normal = FVector::CrossProduct(right.Position - point.Position, up.Position - point.Position).GetSafeNormal();
			}
			AddGroundVertex(mesh, point);
		}
	}

	for (int32 y = 0; y < cells; ++y)
	{
		for (int32 x = 0; x < cells; ++x)
		{
			const int32 bottom = y * stride + x;
			const int32 top = bottom + stride;
			AddGroundTriangle(mesh, samples, bottom, top, bottom + 1, radius);
			AddGroundTriangle(mesh, samples, bottom + 1, top, top + 1, radius);
		}
	}

	if (mesh.Triangles.IsEmpty())
	{
		if (terrain)
		{
			terrain->DestroyComponent();
			terrain = nullptr;
		}

		return;
	}

	if (!terrain)
	{
		terrain = NewObject<UProceduralMeshComponent>(renderActor, NAME_None, RF_Transient);
		terrain->SetupAttachment(miniatureMeshRoot);
		terrain->SetMobility(EComponentMobility::Movable);
		terrain->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		terrain->SetCanEverAffectNavigation(false);
		terrain->SetCastShadow(false);
		UpdateMeshSnowCover(*terrain);
		terrain->RegisterComponent();
	}

	terrain->CreateMeshSection_LinearColor(0, mesh.Vertices, mesh.Triangles, mesh.Normals, {}, mesh.Colors, {}, false, false);
}
