// Share the math for scaling and clipping miniature meshes along with checks for special-case assets

#include "SnowGlobeScene.h"
#include "SnowGlobeClipping.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "FGFoliageResourceUserData.h"
#include "FoliageInstancedStaticMeshComponent.h"
#include "InstancedFoliageActor.h"
#include "LandscapeProxy.h"

namespace SnowGlobeScene
{
	const FName NoSnowCoverTag(TEXT("SnowGlobeNoSnowCover"));
	const FName MiniatureRendererTag(TEXT("SnowGlobeMiniatureRenderer"));

	double GetSourceRadius(double sceneWidth)
	{
		return sceneWidth * 35.0 / 67.0;
	}

	FTransform TransformMesh(const FTransform& mesh, const FTransform& worldToGlobe)
	{
		return FTransform(worldToGlobe.TransformRotation(mesh.GetRotation()), worldToGlobe.TransformPosition(mesh.GetLocation()), mesh.GetScale3D() * worldToGlobe.GetScale3D());
	}

	FTriangleWeights ClipTriangleToSphere(const FVector (&points)[3], const FVector& normal, double radius,	int32 sides, bool alignWithFirstEdge)
	{
		const FVector& a = points[0];
		const FVector& b = points[1];
		const FVector& c = points[2];
		const double radiusSquared = FMath::Square(radius);

		if (normal.IsNearlyZero())
		{
			return {};
		}

		FTriangleWeights polygon{FVector::ForwardVector, FVector::RightVector, FVector::UpVector};
		if (FMath::Max3(a.SizeSquared(), b.SizeSquared(), c.SizeSquared()) <= radiusSquared)
		{
			return polygon;
		}

		if (FMath::ClosestPointOnTriangleToPoint(FVector::ZeroVector, a, b, c).SizeSquared() >= radiusSquared)
		{
			return {};
		}

		const double height = FVector::DotProduct(a, normal);
		const double cutDistance = FMath::Sqrt(FMath::Max(0.0, radiusSquared - height * height)) * FMath::Cos(UE_DOUBLE_PI / sides);
		FVector horizontal;
		FVector vertical;
		if (alignWithFirstEdge)
		{
			horizontal = (b - a).GetSafeNormal();
			vertical = FVector::CrossProduct(normal, horizontal);
		}
		else
		{
			normal.FindBestAxisVectors(horizontal, vertical);
		}

		for (int32 side = 0; side < sides && polygon.Num() >= 3; ++side)
		{
			const double angle = side * UE_DOUBLE_TWO_PI / sides;
			const FVector axis = horizontal * FMath::Cos(angle) + vertical * FMath::Sin(angle);
			const FVector distances(FVector::DotProduct(a, axis) - cutDistance,
				FVector::DotProduct(b, axis) - cutDistance, FVector::DotProduct(c, axis) - cutDistance);

			FTriangleWeights inside;
			FVector previous = polygon.Last();
			double previousDistance = FVector::DotProduct(previous, distances);

			for (const FVector& point : polygon)
			{
				const double distance = FVector::DotProduct(point, distances);
				if ((previousDistance > 0.0) != (distance > 0.0))
				{
					inside.Add(FMath::Lerp(previous, point, previousDistance / (previousDistance - distance)));
				}

				if (distance <= 0.0)
				{
					inside.Add(point);
				}

				previous = point;
				previousDistance = distance;
			}
			polygon = MoveTemp(inside);
		}

		return polygon;
	}

	bool IsSmelterOrFoundryBody(const UStaticMesh& mesh)
	{
		static const FName smelterPackage(TEXT("/Game/FactoryGame/Buildable/Factory/SmelterMk1/Mesh/SmelterMk1_static"));
		static const FName foundryPackage(TEXT("/Game/FactoryGame/Buildable/Factory/FoundryMk1/Mesh/FoundryMk1_static"));
		const FName package = mesh.GetOutermost()->GetFName();

		return package == smelterPackage || package == foundryPackage;
	}

	bool UseDetailedFactoryMesh(const UStaticMesh& mesh)
	{
		static const FName sinkPackage(TEXT("/Game/FactoryGame/Buildable/Factory/ResourceSink/Mesh/SM_ResourceSink"));

		return mesh.GetOutermost()->GetFName() == sinkPackage || IsSmelterOrFoundryBody(mesh);
	}

	bool IsRockMesh(const UStaticMesh& mesh)
	{
		const FString path = mesh.GetPathName();

		return path.StartsWith(TEXT("/Game/FactoryGame/World/Environment/Rock/")) || (path.StartsWith(TEXT("/Game/FactoryGame/World/Environment/Caves/")) && path.Contains(TEXT("/SM_CaveRock")));
	}

	bool IsWaterSurface(const UStaticMesh& mesh)
	{
		const FString path = mesh.GetPathName();

		return path.StartsWith(TEXT("/Game/FactoryGame/GeneratedWaterPlanes/")) || path.StartsWith(TEXT("/Game/FactoryGame/World/Environment/Water/Mesh/WaterPlane."));
	}

	bool IsSpaceElevatorTetherMesh(const UStaticMesh& mesh)
	{
		return mesh.GetOutermost()->GetFName() == FName(TEXT("/Game/FactoryGame/Buildable/Factory/SpaceElevator/Mesh/SpaceElevator_UpperLine_LOD0_static"));
	}

	bool IsSpaceElevatorTowerMesh(const UStaticMesh& mesh)
	{
		const FName package = mesh.GetOutermost()->GetFName();

		return IsSpaceElevatorTetherMesh(mesh) ||
			package == FName(TEXT("/Game/FactoryGame/Buildable/Factory/SpaceElevator/Mesh/SM_SpaceElevator_MidPart_01")) ||
			package == FName(TEXT("/Game/FactoryGame/Buildable/Factory/SpaceElevator/Mesh/SM_SpaceElevator_MidPart_02")) ||
			package == FName(TEXT("/Game/FactoryGame/Buildable/Factory/SpaceElevator/Mesh/SpaceElevator_Midpart_LOD0_static"));
	}

	bool FitSpaceElevatorTowerMesh(const FBox& bounds, double radius, FTransform& transform)
	{
		const FVector axes[] = {FVector::ForwardVector, FVector::RightVector, FVector::UpVector};
		int32 heightAxis = 0;
		double bestAlignment = 0.0;

		for (int32 axis = 0; axis < 3; ++axis)
		{
			const double alignment = FMath::Abs(transform.TransformVectorNoScale(axes[axis]).Z);
			if (alignment > bestAlignment)
			{
				bestAlignment = alignment;
				heightAxis = axis;
			}
		}

		const double oldLength = bounds.Max[heightAxis] - bounds.Min[heightAxis];
		const FVector scaledAxis = transform.TransformVector(axes[heightAxis]);
		const double axisScale = scaledAxis.Size();

		if (oldLength <= UE_KINDA_SMALL_NUMBER || axisScale <= UE_SMALL_NUMBER)
		{
			return false;
		}

		const FVector direction = scaledAxis / axisScale;
		const int32 firstSide = (heightAxis + 1) % 3;
		const int32 secondSide = (heightAxis + 2) % 3;
		double first = bounds.Min[heightAxis];
		double last = bounds.Max[heightAxis];

		for (int32 corner = 0; corner < 4; ++corner)
		{
			FVector point = bounds.Min;
			point[heightAxis] = 0.0;

			if (corner & 1)
			{
				point[firstSide] = bounds.Max[firstSide];
			}

			if (corner & 2)
			{
				point[secondSide] = bounds.Max[secondSide];
			}

			const FVector origin = transform.TransformPosition(point);
			const double along = FVector::DotProduct(origin, direction);
			const double reachSquared = FMath::Square(radius) - (origin - direction * along).SizeSquared();
			if (reachSquared <= 0.0)
			{
				return false;
			}

			const double reach = FMath::Sqrt(reachSquared);
			first = FMath::Max(first, (-along - reach) / axisScale);
			last = FMath::Min(last, (-along + reach) / axisScale);
		}

		if (last <= first)
		{
			return false;
		}

		const FVector oldCenter = axes[heightAxis] * ((bounds.Min[heightAxis] + bounds.Max[heightAxis]) * 0.5);
		const FVector newCenter = transform.TransformPosition(axes[heightAxis] * ((first + last) * 0.5));
		FVector scale = transform.GetScale3D();
		scale[heightAxis] *= (last - first) / oldLength;
		transform.SetScale3D(scale);
		transform.SetLocation(newCenter - transform.TransformVector(oldCenter));

		return true;
	}

	bool IsSceneryMesh(const UStaticMeshComponent& component)
	{
		const AActor* owner = component.GetOwner();
		UStaticMesh* mesh = component.GetStaticMesh();
		if (!owner || !mesh)
		{
			return false;
		}

		if (component.IsA<UFoliageInstancedStaticMeshComponent>() || owner->IsA<AInstancedFoliageActor>() || (owner->IsA<ALandscapeProxy>() && component.IsA<UInstancedStaticMeshComponent>()))
		{
			return true;
		}

		static const FName foliageTag(TEXT("Foliage"));
		const FString path = mesh->GetPathName();
		return owner->ActorHasTag(foliageTag) || component.ComponentHasTag(foliageTag) ||
			mesh->GetAssetUserDataOfClass(UFGFoliageResourceUserData::StaticClass()) != nullptr ||
			IsRockMesh(*mesh) ||
			IsWaterSurface(*mesh) ||
			(component.GetMobility() == EComponentMobility::Static && path.StartsWith(TEXT("/Game/FactoryGame/World/Environment/"))) ||
			path.StartsWith(TEXT("/Game/FactoryGame/World/Environment/DeadVegetation/")) ||
			path.StartsWith(TEXT("/Game/FactoryGame/World/Environment/Bush/")) ||
			path.StartsWith(TEXT("/Game/FactoryGame/World/Environment/Grass/")) ||
			path.StartsWith(TEXT("/Game/FactoryGame/World/Environment/Tropical_Forest/trees/")) ||
			path.StartsWith(TEXT("/Game/FactoryGame/World/Benefit/BerryBush/"));
	}
}
