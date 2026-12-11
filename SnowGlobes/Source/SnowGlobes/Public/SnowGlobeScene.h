#pragma once

#include "CoreMinimal.h"

class UStaticMeshComponent;
class UStaticMesh;

namespace SnowGlobeScene
{
	extern const FName NoSnowCoverTag;
	extern const FName MiniatureRendererTag;

	double GetSourceRadius(double sceneWidth);
	FTransform TransformMesh(const FTransform& mesh, const FTransform& worldToGlobe);
	bool IsSceneryMesh(const UStaticMeshComponent& component);
	bool IsRockMesh(const UStaticMesh& mesh);
	bool IsSmelterOrFoundryBody(const UStaticMesh& mesh);
	bool UseDetailedFactoryMesh(const UStaticMesh& mesh);
	bool IsWaterSurface(const UStaticMesh& mesh);
	bool IsSpaceElevatorTowerMesh(const UStaticMesh& mesh);
	bool IsSpaceElevatorTetherMesh(const UStaticMesh& mesh);
	bool FitSpaceElevatorTowerMesh(const FBox& bounds, double radius, FTransform& transform);
}
