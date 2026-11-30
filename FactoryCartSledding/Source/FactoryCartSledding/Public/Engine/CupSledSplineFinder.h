#pragma once

#include "CoreMinimal.h"
#include "CollisionQueryParams.h"
#include "Core/SledTypes.h"

class AActor;
class AFGWheeledVehicle;
class USplineComponent;
class UWorld;

struct FCupSledActiveGrindTrack
{
	TWeakObjectPtr<USplineComponent> Spline;
	TWeakObjectPtr<AActor> OwnerActor;
	double LastDistanceCm = 0.0;
	double DirectionSign = 1.0;
	double RailLateralSign = 0.0;
	double RailEdgeHalfWidthCm = 0.0;
	double RailTopHeightCm = 0.0;
	CupSled::Core::EGrindSurfaceKind SurfaceKind = CupSled::Core::EGrindSurfaceKind::None;

	bool bIsBeamSegment = false;
	bool bPositionIsSurfaceTop = false;
	FVector BeamStart = FVector::ZeroVector;
	FVector BeamEnd = FVector::ZeroVector;
	FVector BeamUp = FVector::UpVector;
	double BeamLengthCm = 0.0;

	void Reset()
	{
		Spline.Reset();
		OwnerActor.Reset();
		LastDistanceCm = 0.0;
		DirectionSign = 1.0;
		RailLateralSign = 0.0;
		RailEdgeHalfWidthCm = 0.0;
		RailTopHeightCm = 0.0;
		SurfaceKind = CupSled::Core::EGrindSurfaceKind::None;
		bIsBeamSegment = false;
		bPositionIsSurfaceTop = false;
		BeamStart = FVector::ZeroVector;
		BeamEnd = FVector::ZeroVector;
		BeamUp = FVector::UpVector;
		BeamLengthCm = 0.0;
	}
};

struct FCupSledGrindTagResult
{
	bool bSuccess = false;
	bool bGrindEnabled = false;
	FString ToastMessage;
	FVector BoxCenter = FVector::ZeroVector;
	FVector BoxExtent = FVector::ZeroVector;
	FQuat BoxRot = FQuat::Identity;
};

struct FCupSledVertTagResult
{
	bool bSuccess = false;
	// 0 = Auto, 1 = ForceVert, 2 = BlockVert
	uint8 TagMode = 0;
	FString ToastMessage;
	FVector BoxCenter = FVector::ZeroVector;
	FVector BoxExtent = FVector::ZeroVector;
	FQuat BoxRot = FQuat::Identity;
};

/**
 * Finds and tracks spline buildables (railroad tracks, pipes, hypertubes, conveyors),
 * straight/tilted structural Beams or tagged Ledges (both lightweight instances and actors),
 * and QuarterPipe/homemade-curve vert buildable classification & color-safe tagging.
 */
class FCupSledSplineFinder
{
  public:
	static FCollisionResponseParams MakeSolidWorldResponseParams();

	static CupSled::Core::EVertSurfaceKind ClassifyVertSurfaceHit(const struct FHitResult& Hit);

	static CupSled::Core::FSledGrindSample SampleGrindSpline(UWorld* World, const AFGWheeledVehicle* Cart,
	                                                         const FVector& WorldPos, const FVector& WorldVel,
	                                                         const CupSled::Core::FSledSimState& CurrentSimState,
	                                                         const CupSled::Core::FSledTuningConfig& Config,
	                                                         FCupSledActiveGrindTrack& InOutTrack);

	static bool TryToggleGrindTagAlongRay(UWorld* World, const AActor* IgnoreActor, const FVector& TraceStart,
	                                      const FVector& TraceEnd, FCupSledGrindTagResult& OutResult);

	static bool TryInspectGrindTagAlongRay(UWorld* World, const AActor* IgnoreActor, const FVector& TraceStart,
	                                       const FVector& TraceEnd, FCupSledGrindTagResult& OutResult);

	static bool TryToggleVertTagAlongRay(UWorld* World, const AActor* IgnoreActor, const FVector& TraceStart,
	                                     const FVector& TraceEnd, FCupSledVertTagResult& OutResult);
};
