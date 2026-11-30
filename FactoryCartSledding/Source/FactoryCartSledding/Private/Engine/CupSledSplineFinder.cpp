#include "Engine/CupSledSplineFinder.h"

#include "AbstractInstanceManager.h"
#include "Buildables/FGBuildable.h"
#include "Buildables/FGBuildableConveyorBelt.h"
#include "Buildables/FGBuildablePipeHyper.h"
#include "Buildables/FGBuildablePipeline.h"
#include "Buildables/FGBuildableRailroadTrack.h"
#include "Components/SplineComponent.h"
#include "Core/SledPhysics.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "FGBuildableBeam.h"
#include "FGCharacterPlayer.h"
#include "FGColorInterface.h"
#include "FGConnectionComponent.h"
#include "FGFactoryColoringTypes.h"
#include "FGFactoryConnectionComponent.h"
#include "FGLightweightBuildableSubsystem.h"
#include "FGPipeConnectionComponent.h"
#include "FGRailroadTrackConnectionComponent.h"
#include "FGSplineBuildableInterface.h"
#include "InstanceData.h"
#include "WheeledVehicles/FGWheeledVehicle.h"

namespace
{
CupSled::Core::EGrindSurfaceKind ClassifySplineActor(const AActor* Actor)
{
	if (!IsValid(Actor))
	{
		return CupSled::Core::EGrindSurfaceKind::None;
	}
	if (Actor->IsA<AFGBuildableRailroadTrack>())
	{
		return CupSled::Core::EGrindSurfaceKind::RailroadTrack;
	}
	if (Actor->IsA<AFGBuildablePipeHyper>())
	{
		return CupSled::Core::EGrindSurfaceKind::Hypertube;
	}
	if (Actor->IsA<AFGBuildablePipeline>())
	{
		return CupSled::Core::EGrindSurfaceKind::Pipeline;
	}
	if (Actor->IsA<AFGBuildableConveyorBelt>() || Actor->IsA<AFGBuildableConveyorBase>())
	{
		return CupSled::Core::EGrindSurfaceKind::ConveyorBelt;
	}
	if (Actor->IsA<AFGBuildableBeam>())
	{
		return CupSled::Core::EGrindSurfaceKind::Beam;
	}
	return CupSled::Core::EGrindSurfaceKind::None;
}

CupSled::Core::DVec3 ToDVec3(const FVector& V)
{
	return {V.X, V.Y, V.Z};
}

bool HasNoGrindTag(const FFactoryCustomizationData* Data)
{
	return Data != nullptr && (Data->PatternRotation & CupSled::Core::kGrindTagNoGrindBit) != 0;
}

bool HasForceGrindTag(const FFactoryCustomizationData* Data)
{
	return Data != nullptr && (Data->PatternRotation & CupSled::Core::kGrindTagForceGrindBit) != 0;
}

bool HasNoVertTag(const FFactoryCustomizationData* Data)
{
	return Data != nullptr && (Data->PatternRotation & CupSled::Core::kVertTagNoVertBit) != 0;
}

bool HasForceVertTag(const FFactoryCustomizationData* Data)
{
	return Data != nullptr && (Data->PatternRotation & CupSled::Core::kVertTagForceVertBit) != 0;
}

bool IsQuarterPipeVertClass(const UClass* Cls)
{
	if (Cls == nullptr)
	{
		return false;
	}
	const FString Name = Cls->GetName();
	// Exclude inverted/overhang pieces (DownQuarterPipe, QuarterPipe_02), convex/inverted outer corners (Corner_02/03/04),
	// and tall vertical middle walls (QuarterPipeMiddle acts as BuildableSurface so climbs continue onto it without arming walls).
	return Name.Contains(TEXT("QuarterPipe"), ESearchCase::IgnoreCase) &&
	       !Name.Contains(TEXT("DownQuarterPipe"), ESearchCase::IgnoreCase) &&
	       !Name.Contains(TEXT("QuarterPipe_02"), ESearchCase::IgnoreCase) &&
	       !Name.Contains(TEXT("QuarterPipeMiddle"), ESearchCase::IgnoreCase) &&
	       !Name.Contains(TEXT("QuarterPipeCorner_02"), ESearchCase::IgnoreCase) &&
	       !Name.Contains(TEXT("QuarterPipeCorner_03"), ESearchCase::IgnoreCase) &&
	       !Name.Contains(TEXT("QuarterPipeCorner_04"), ESearchCase::IgnoreCase);
}

const FFactoryCustomizationData* GetActorCustomizationData(AActor* Actor)
{
	if (!IsValid(Actor))
	{
		return nullptr;
	}
	if (IFGColorInterface* ColorIface = Cast<IFGColorInterface>(Actor))
	{
		return &ColorIface->GetCustomizationData_Native();
	}
	return nullptr;
}

bool IsActorNoGrindTagged(AActor* Actor)
{
	return HasNoGrindTag(GetActorCustomizationData(Actor));
}

bool TryPickBestTopBoxEdge(const FTransform& WorldTransform, const FBox& LocalBox, const FVector& WorldPos,
                           const FVector& RefDir, FVector& OutStart, FVector& OutEnd, FVector& OutUp, double& OutLen)
{
	if (LocalBox.IsValid == 0 || LocalBox.GetSize().GetMax() < 60.0)
	{
		return false;
	}

	FVector Up = WorldTransform.TransformVectorNoScale(FVector::UpVector).GetSafeNormal();
	const double TopLocalZ = (Up.Z >= 0.0) ? LocalBox.Max.Z : LocalBox.Min.Z;
	if (Up.Z < 0.0)
	{
		Up = -Up;
	}
	if (Up.Z < 0.25)
	{
		return false;
	}

	const FVector Corners[4] = {WorldTransform.TransformPosition(FVector(LocalBox.Min.X, LocalBox.Min.Y, TopLocalZ)),
	                            WorldTransform.TransformPosition(FVector(LocalBox.Max.X, LocalBox.Min.Y, TopLocalZ)),
	                            WorldTransform.TransformPosition(FVector(LocalBox.Max.X, LocalBox.Max.Y, TopLocalZ)),
	                            WorldTransform.TransformPosition(FVector(LocalBox.Min.X, LocalBox.Max.Y, TopLocalZ))};

	double BestDistSq = TNumericLimits<double>::Max();
	bool bFound = false;
	for (int32 i = 0; i < 4; ++i)
	{
		const FVector A = Corners[i];
		const FVector B = Corners[(i + 1) & 3];
		const double EdgeLen = FVector::Dist(A, B);
		if (EdgeLen < 80.0)
		{
			continue;
		}
		const FVector EdgeDir = (B - A) / EdgeLen;
		const double Align = FMath::Abs(FVector::DotProduct(EdgeDir, RefDir));
		if (Align < 0.35)
		{
			continue;
		}
		const double TDist = FMath::Clamp(FVector::DotProduct(WorldPos - A, EdgeDir), 0.0, EdgeLen);
		const FVector Closest = A + EdgeDir * TDist;
		const double DistSq = FVector::DistSquared(Closest, WorldPos);
		if (DistSq < BestDistSq)
		{
			BestDistSq = DistSq;
			OutStart = A;
			OutEnd = B;
			OutUp = Up;
			OutLen = EdgeLen;
			bFound = true;
		}
	}
	return bFound;
}

void BuildBeamSegmentFromLocalBox(const FTransform& WorldTransform, const FBox& LocalBox, double FallbackLenCm,
                                  FVector& OutStart, FVector& OutEnd, FVector& OutUp)
{
	FVector MinPt(0.0, -50.0, -50.0);
	FVector MaxPt(FallbackLenCm, 50.0, 50.0);
	if (LocalBox.IsValid != 0 && LocalBox.GetSize().GetMax() > 25.0)
	{
		MinPt = LocalBox.Min;
		MaxPt = LocalBox.Max;
	}

	const FVector Size = MaxPt - MinPt;
	const FVector Center = 0.5 * (MinPt + MaxPt);

	int32 MajorAxis = 0;
	if (Size.Y > Size.X && Size.Y >= Size.Z)
	{
		MajorAxis = 1;
	}
	else if (Size.Z > Size.X && Size.Z >= Size.Y)
	{
		MajorAxis = 2;
	}

	FVector LocalAxis = FVector::ForwardVector;
	double HalfLen = 0.5 * Size.X;
	if (MajorAxis == 1)
	{
		LocalAxis = FVector::RightVector;
		HalfLen = 0.5 * Size.Y;
	}
	else if (MajorAxis == 2)
	{
		LocalAxis = FVector::UpVector;
		HalfLen = 0.5 * Size.Z;
	}

	const FVector WorldCenter = WorldTransform.TransformPosition(Center);
	const FVector WorldStart = WorldTransform.TransformPosition(Center - LocalAxis * HalfLen);
	const FVector WorldEnd = WorldTransform.TransformPosition(Center + LocalAxis * HalfLen);
	const FVector WorldTan = (WorldEnd - WorldStart).GetSafeNormal();

	// Find an Up normal perpendicular to WorldTan and raise the grind centerline to the top surface ridge.
	FVector Up = FVector::VectorPlaneProject(FVector::UpVector, WorldTan).GetSafeNormal();
	if (Up.IsNearlyZero())
	{
		Up = WorldTransform.TransformVectorNoScale(FVector::UpVector).GetSafeNormal();
	}
	const FVector LocalUpDir = WorldTransform.InverseTransformVectorNoScale(Up).GetSafeNormal();
	const FVector Ext = 0.5 * Size;
	const double HalfThickAlongUp = FMath::Clamp(FMath::Abs(LocalUpDir.X) * Ext.X + FMath::Abs(LocalUpDir.Y) * Ext.Y +
	                                                 FMath::Abs(LocalUpDir.Z) * Ext.Z,
	                                             12.0, 120.0);

	const FVector TopOffset = Up * HalfThickAlongUp;
	const FVector HalfSeg = (WorldEnd - WorldStart) * 0.5;
	OutStart = WorldCenter - HalfSeg + TopOffset;
	OutEnd = WorldCenter + HalfSeg + TopOffset;
	OutUp = Up.IsNearlyZero() ? FVector::UpVector : Up;
}

bool TryExtractBeamSegmentFromHit(const FHitResult& Hit, const FVector& WorldPos, const FVector& RefDir,
                                  FVector& OutStart, FVector& OutEnd, FVector& OutUp, double& OutLen,
                                  bool& bOutIsTaggedEdge)
{
	bOutIsTaggedEdge = false;
	AActor* HitActor = Hit.GetActor();
	if (AAbstractInstanceManager* AIM = Cast<AAbstractInstanceManager>(HitActor))
	{
		FInstanceHandle Handle;
		if (AIM->ResolveHit(Hit, Handle))
		{
			FLightweightBuildableInstanceRef LwRef;
			if (AFGLightweightBuildableSubsystem::ResolveLightweightInstance(Handle, LwRef))
			{
				TSubclassOf<AFGBuildable> LwClass = LwRef.GetBuildableClass();
				const FFactoryCustomizationData* Cust = LwRef.GetCustomizationData();
				if (HasNoGrindTag(Cust))
				{
					return false;
				}
				if (const FRuntimeBuildableInstanceData* Data = LwRef.ResolveBuildableInstanceData())
				{
					if (LwClass && LwClass->IsChildOf(AFGBuildableBeam::StaticClass()))
					{
						const AFGBuildableBeam* CDO = LwClass->GetDefaultObject<AFGBuildableBeam>();
						const double DefLen =
						    CDO ? FMath::Max(100.0, static_cast<double>(CDO->GetDefaultLength())) : 400.0;
						BuildBeamSegmentFromLocalBox(Data->Transform, Data->BoundingBox, DefLen, OutStart, OutEnd,
						                             OutUp);
						OutLen = FVector::Dist(OutStart, OutEnd);
						return OutLen >= 80.0;
					}
					if (HasForceGrindTag(Cust))
					{
						bOutIsTaggedEdge = true;
						return TryPickBestTopBoxEdge(Data->Transform, Data->BoundingBox, WorldPos, RefDir, OutStart,
						                             OutEnd, OutUp, OutLen);
					}
				}
				return false;
			}
			HitActor = AAbstractInstanceManager::GetOwnerByHandle(Handle);
		}
	}

	if (IsActorNoGrindTagged(HitActor))
	{
		return false;
	}

	if (const AFGBuildableBeam* Beam = Cast<AFGBuildableBeam>(HitActor))
	{
		const float BeamLen = FMath::Max(Beam->GetLength(), Beam->GetDefaultLength());
		TArray<FFGClearanceData> Clearances;
		Beam->GetBeamClearanceData(Clearances, BeamLen);
		FBox CombinedBox(ForceInit);
		for (const FFGClearanceData& C : Clearances)
		{
			if (C.IsValid())
			{
				CombinedBox += C.GetTransformedClearanceBox();
			}
		}
		BuildBeamSegmentFromLocalBox(Beam->GetActorTransform(), CombinedBox,
		                             FMath::Max(100.0, static_cast<double>(BeamLen)), OutStart, OutEnd, OutUp);
		OutLen = FVector::Dist(OutStart, OutEnd);
		return OutLen >= 80.0;
	}

	if (const AFGBuildable* Buildable = Cast<AFGBuildable>(HitActor))
	{
		if (ClassifySplineActor(Buildable) == CupSled::Core::EGrindSurfaceKind::None &&
		    HasForceGrindTag(GetActorCustomizationData(HitActor)))
		{
			bOutIsTaggedEdge = true;
			return TryPickBestTopBoxEdge(Buildable->GetActorTransform(), Buildable->GetCombinedClearanceBox(), WorldPos,
			                             RefDir, OutStart, OutEnd, OutUp, OutLen);
		}
	}

	return false;
}

CupSled::Core::FSledGrindSample BuildSampleFromBeam(const FVector& BeamStart, const FVector& BeamEnd,
                                                    const FVector& BeamUp, double BeamLen, double DirectionSign,
                                                    const FVector& WorldPos, bool bPositionIsSurfaceTop = false)
{
	CupSled::Core::FSledGrindSample Sample;
	const double SafeLen = FMath::Max(1.0, BeamLen);
	const FVector BaseDir = (BeamEnd - BeamStart) / SafeLen;
	const double RawDist = FVector::DotProduct(WorldPos - BeamStart, BaseDir);
	const double ClampedDist = FMath::Clamp(RawDist, 0.0, SafeLen);
	const FVector Pt = BeamStart + BaseDir * ClampedDist;
	const FVector Tan = (BaseDir * DirectionSign).GetSafeNormal();
	FVector Up = BeamUp.GetSafeNormal();
	if (Up.Z < 0.0)
	{
		Up = -Up;
	}
	if (Up.IsNearlyZero())
	{
		Up = FVector::UpVector;
	}

	Sample.bValid = true;
	Sample.bPositionIsSurfaceTop = bPositionIsSurfaceTop;
	Sample.bStillOnSpline = (DirectionSign > 0.0) ? (RawDist < (SafeLen - 12.0)) : (RawDist > 12.0);
	Sample.SurfaceKind = CupSled::Core::EGrindSurfaceKind::Beam;
	Sample.SplinePosition = {Pt.X, Pt.Y, Pt.Z};
	Sample.SplineTangent = {Tan.X, Tan.Y, Tan.Z};
	Sample.SplineUp = {Up.X, Up.Y, Up.Z};
	Sample.SplineDistanceCm = (DirectionSign > 0.0) ? ClampedDist : (SafeLen - ClampedDist);
	Sample.SplineLengthCm = SafeLen;
	Sample.DistanceToSplineCm = FVector::Dist(Pt, WorldPos);
	return Sample;
}

bool TryTransitionToNextBeam(UWorld* World, const AFGWheeledVehicle* Cart, const FVector& ProbePos,
                             const FVector& TravelDir, FCupSledActiveGrindTrack& InOutTrack)
{
	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(CupSledBeamChain), false);
	QueryParams.AddIgnoredActor(Cart);
	if (const AActor* Driver = Cast<AActor>(Cart->GetDriver()))
	{
		QueryParams.AddIgnoredActor(Driver);
	}
	FCollisionObjectQueryParams ObjParams;
	ObjParams.AddObjectTypesToQuery(ECC_WorldStatic);
	ObjParams.AddObjectTypesToQuery(ECC_WorldDynamic);

	TArray<FHitResult> Hits;
	if (!World->SweepMultiByObjectType(Hits, ProbePos + FVector(0.0, 0.0, 35.0), ProbePos - FVector(0.0, 0.0, 45.0),
	                                   FQuat::Identity, ObjParams, FCollisionShape::MakeSphere(120.0f), QueryParams))
	{
		return false;
	}

	const FVector OldMid = 0.5 * (InOutTrack.BeamStart + InOutTrack.BeamEnd);
	for (const FHitResult& Hit : Hits)
	{
		FVector NextStart, NextEnd, NextUp;
		double NextLen = 0.0;
		bool bIsTaggedEdge = false;
		if (!TryExtractBeamSegmentFromHit(Hit, ProbePos, TravelDir, NextStart, NextEnd, NextUp, NextLen, bIsTaggedEdge))
		{
			continue;
		}
		const FVector NextMid = 0.5 * (NextStart + NextEnd);
		if (FVector::DistSquared(OldMid, NextMid) < 50.0 * 50.0)
		{
			continue;
		}
		const FVector NextBaseDir = (NextEnd - NextStart).GetSafeNormal();
		const double Align = FVector::DotProduct(NextBaseDir, TravelDir);
		if (FMath::Abs(Align) < 0.45)
		{
			continue;
		}
		const double NewDirSign = (Align >= 0.0) ? 1.0 : -1.0;
		const FVector EntryEnd = (NewDirSign > 0.0) ? NextStart : NextEnd;
		if (FVector::DistSquared(EntryEnd, ProbePos) > 220.0 * 220.0)
		{
			continue;
		}

		InOutTrack.Spline.Reset();
		InOutTrack.OwnerActor.Reset();
		InOutTrack.bIsBeamSegment = true;
		InOutTrack.bPositionIsSurfaceTop = bIsTaggedEdge;
		InOutTrack.BeamStart = NextStart;
		InOutTrack.BeamEnd = NextEnd;
		InOutTrack.BeamUp = NextUp;
		InOutTrack.BeamLengthCm = NextLen;
		InOutTrack.DirectionSign = NewDirSign;
		InOutTrack.SurfaceKind = CupSled::Core::EGrindSurfaceKind::Beam;
		return true;
	}
	return false;
}

void ComputeRailroadTrackMetrics(const AActor* Owner, double& OutTopZ, double& OutEdgeHalfWidth)
{
	OutTopZ = 66.0;
	// Standard gauge steel rail heads on SM_TrainTrack_02 sit at ~100-110 cm half-width (ballast mesh extends ~295 cm).
	OutEdgeHalfWidth = 105.0;
	const AFGBuildableRailroadTrack* Track = Cast<AFGBuildableRailroadTrack>(Owner);
	if (!IsValid(Track))
	{
		return;
	}
	if (const UStaticMesh* Mesh = Track->GetSplineMesh(); IsValid(Mesh))
	{
		const FBox Box = Mesh->GetBoundingBox();
		if (Box.IsValid != 0)
		{
			OutTopZ = FMath::Clamp(static_cast<double>(Box.Max.Z), 45.0, 95.0);
			const double MaxHalfY =
			    FMath::Max(FMath::Abs(static_cast<double>(Box.Min.Y)), FMath::Abs(static_cast<double>(Box.Max.Y)));
			if (MaxHalfY > 100.0)
			{
				OutEdgeHalfWidth = FMath::Clamp(MaxHalfY * 0.35, 95.0, 118.0);
			}
		}
	}
}

FVector ComputeSplineUp(const USplineComponent* Spline, float Dist)
{
	FVector Up = Spline->GetUpVectorAtDistanceAlongSpline(Dist, ESplineCoordinateSpace::World).GetSafeNormal();
	if (Up.Z < 0.0f)
	{
		Up = -Up;
	}
	return Up.IsNearlyZero() ? FVector::UpVector : Up;
}

FVector ComputeSplineRight(const USplineComponent* Spline, float Dist, const FVector& Up)
{
	const FVector RawDir =
	    Spline->GetDirectionAtDistanceAlongSpline(Dist, ESplineCoordinateSpace::World).GetSafeNormal();
	FVector Right = FVector::CrossProduct(Up, RawDir).GetSafeNormal();
	if (Right.IsNearlyZero())
	{
		Right = Spline->GetRightVectorAtDistanceAlongSpline(Dist, ESplineCoordinateSpace::World).GetSafeNormal();
	}
	return Right;
}

double ComputeDistanceToCandidateTrack(AActor* NextOwner, const USplineComponent* NextSpline, float Dist,
                                       const FVector& WorldPos, const FVector& PrevEdgeWorldDir, double& OutEdgeLatSign,
                                       double& OutTopZ, double& OutEdgeHalfW)
{
	OutEdgeLatSign = 0.0;
	OutTopZ = 0.0;
	OutEdgeHalfW = 0.0;
	const FVector CenterPt = NextSpline->GetLocationAtDistanceAlongSpline(Dist, ESplineCoordinateSpace::World);
	if (NextOwner && NextOwner->IsA<AFGBuildableRailroadTrack>())
	{
		ComputeRailroadTrackMetrics(NextOwner, OutTopZ, OutEdgeHalfW);
		const FVector Up = ComputeSplineUp(NextSpline, Dist);
		const FVector Right = ComputeSplineRight(NextSpline, Dist, Up);
		if (!PrevEdgeWorldDir.IsNearlyZero())
		{
			OutEdgeLatSign = (FVector::DotProduct(PrevEdgeWorldDir, Right) >= 0.0) ? 1.0 : -1.0;
			const FVector EdgePt = CenterPt + Right * (OutEdgeLatSign * OutEdgeHalfW) + Up * OutTopZ;
			return FVector::Dist(EdgePt, WorldPos);
		}
		const FVector LeftPt = CenterPt - Right * OutEdgeHalfW + Up * OutTopZ;
		const FVector RightPt = CenterPt + Right * OutEdgeHalfW + Up * OutTopZ;
		const double LeftDist = FVector::Dist(LeftPt, WorldPos);
		const double RightDist = FVector::Dist(RightPt, WorldPos);
		if (LeftDist <= RightDist)
		{
			OutEdgeLatSign = -1.0;
			return LeftDist;
		}
		OutEdgeLatSign = 1.0;
		return RightDist;
	}
	return FVector::Dist(CenterPt, WorldPos);
}

void CollectConnectedSplineOwners(const UFGConnectionComponent* Conn, TArray<AActor*>& OutOwners)
{
	if (!IsValid(Conn))
	{
		return;
	}
	auto AddUniqueOwner = [&OutOwners](const UFGConnectionComponent* Other)
	{
		if (IsValid(Other))
		{
			AActor* Owner = Other->GetOwner();
			if (IsValid(Owner))
			{
				OutOwners.AddUnique(Owner);
			}
		}
	};
	if (const UFGFactoryConnectionComponent* FConn = Cast<UFGFactoryConnectionComponent>(Conn))
	{
		AddUniqueOwner(FConn->GetConnection());
		return;
	}
	if (const UFGPipeConnectionComponentBase* PConn = Cast<UFGPipeConnectionComponentBase>(Conn))
	{
		AddUniqueOwner(PConn->GetConnection());
		return;
	}
	if (const UFGRailroadTrackConnectionComponent* RConn = Cast<UFGRailroadTrackConnectionComponent>(Conn))
	{
		AddUniqueOwner(RConn->GetConnectionAtSwitchPosition());
		AddUniqueOwner(RConn->GetConnection());
		for (UFGRailroadTrackConnectionComponent* Other : RConn->GetConnections())
		{
			AddUniqueOwner(Other);
		}
	}
}

bool AssignTrackIfValidSpline(AActor* NextOwner, const FVector& WorldPos, const FVector& TravelDir,
                              const FVector& PrevEdgeWorldDir, double MaxDistCm, double MinAlign,
                              bool bRequireRemainingLength, FCupSledActiveGrindTrack& InOutTrack)
{
	if (IsActorNoGrindTagged(NextOwner))
	{
		return false;
	}
	IFGSplineBuildableInterface* NextIface = Cast<IFGSplineBuildableInterface>(NextOwner);
	if (!NextIface)
	{
		return false;
	}
	USplineComponent* NextSpline = NextIface->GetSplineComponent();
	if (!IsValid(NextSpline))
	{
		return false;
	}
	const float Len = NextSpline->GetSplineLength();
	if (Len < 12.0f)
	{
		return false;
	}

	const float Key = NextSpline->FindInputKeyClosestToWorldLocation(WorldPos);
	const float Dist = FMath::Clamp(NextSpline->GetDistanceAlongSplineAtSplineInputKey(Key), 0.0f, Len);
	double EdgeLatSign = 0.0;
	double TopZ = 0.0;
	double EdgeHalfW = 0.0;
	const double CandidateDist = ComputeDistanceToCandidateTrack(NextOwner, NextSpline, Dist, WorldPos,
	                                                             PrevEdgeWorldDir, EdgeLatSign, TopZ, EdgeHalfW);
	if (CandidateDist > MaxDistCm)
	{
		return false;
	}

	const FVector Tan =
	    NextSpline->GetDirectionAtDistanceAlongSpline(Dist, ESplineCoordinateSpace::World).GetSafeNormal();
	const float Align = FVector::DotProduct(Tan, TravelDir);
	if (FMath::Abs(Align) < MinAlign)
	{
		return false;
	}

	const double NextDirSign = (Align >= 0.0f) ? 1.0 : -1.0;
	if (bRequireRemainingLength)
	{
		const float RemainingCm = (NextDirSign > 0.0) ? (Len - Dist) : Dist;
		if (RemainingCm < 35.0f)
		{
			return false;
		}
	}

	InOutTrack.Spline = NextSpline;
	InOutTrack.OwnerActor = NextOwner;
	InOutTrack.LastDistanceCm = Dist;
	InOutTrack.DirectionSign = NextDirSign;
	const auto NextKind = ClassifySplineActor(NextOwner);
	if (NextKind != CupSled::Core::EGrindSurfaceKind::None)
	{
		InOutTrack.SurfaceKind = NextKind;
	}
	if (InOutTrack.SurfaceKind == CupSled::Core::EGrindSurfaceKind::RailroadTrack)
	{
		InOutTrack.RailLateralSign = EdgeLatSign;
		InOutTrack.RailTopHeightCm = TopZ;
		InOutTrack.RailEdgeHalfWidthCm = EdgeHalfW;
	}
	else
	{
		InOutTrack.RailLateralSign = 0.0;
		InOutTrack.RailTopHeightCm = 0.0;
		InOutTrack.RailEdgeHalfWidthCm = 0.0;
	}
	return true;
}

bool TryTransitionToConnectedSpline(AActor* CurActor, const FVector& WorldPos, const FVector& TravelDir,
                                    const FVector& PrevEdgeWorldDir, FCupSledActiveGrindTrack& InOutTrack)
{
	IFGSplineBuildableInterface* CurIface = Cast<IFGSplineBuildableInterface>(CurActor);
	if (!CurIface)
	{
		return false;
	}

	TArray<const UFGConnectionComponent*, TInlineAllocator<4>> Conns;
	const bool bPreferSecondEnd = (InOutTrack.DirectionSign >= 0.0);
	if (const AFGBuildableRailroadTrack* Track = Cast<AFGBuildableRailroadTrack>(CurActor))
	{
		Conns.Add(Track->GetConnection(bPreferSecondEnd ? 1 : 0));
	}
	Conns.AddUnique(bPreferSecondEnd ? CurIface->GetSplineConnection1() : CurIface->GetSplineConnection0());

	TArray<AActor*> Candidates;
	for (const UFGConnectionComponent* Conn : Conns)
	{
		CollectConnectedSplineOwners(Conn, Candidates);
	}
	if (Candidates.IsEmpty())
	{
		if (const AFGBuildableRailroadTrack* Track = Cast<AFGBuildableRailroadTrack>(CurActor))
		{
			Conns.AddUnique(Track->GetConnection(bPreferSecondEnd ? 0 : 1));
		}
		Conns.AddUnique(bPreferSecondEnd ? CurIface->GetSplineConnection0() : CurIface->GetSplineConnection1());
		for (const UFGConnectionComponent* Conn : Conns)
		{
			CollectConnectedSplineOwners(Conn, Candidates);
		}
	}

	AActor* BestOwner = nullptr;
	float BestScore = -FLT_MAX;
	for (AActor* NextOwner : Candidates)
	{
		if (!IsValid(NextOwner) || NextOwner == CurActor || IsActorNoGrindTagged(NextOwner))
		{
			continue;
		}
		IFGSplineBuildableInterface* NextIface = Cast<IFGSplineBuildableInterface>(NextOwner);
		USplineComponent* NextSpline = NextIface ? NextIface->GetSplineComponent() : nullptr;
		if (!IsValid(NextSpline) || NextSpline->GetSplineLength() < 12.0f)
		{
			continue;
		}
		const float Len = NextSpline->GetSplineLength();
		const float Key = NextSpline->FindInputKeyClosestToWorldLocation(WorldPos);
		const float Dist = FMath::Clamp(NextSpline->GetDistanceAlongSplineAtSplineInputKey(Key), 0.0f, Len);
		double DummyLat = 0.0, DummyTopZ = 0.0, DummyHalfW = 0.0;
		const double CandDist = ComputeDistanceToCandidateTrack(NextOwner, NextSpline, Dist, WorldPos, PrevEdgeWorldDir,
		                                                        DummyLat, DummyTopZ, DummyHalfW);
		if (CandDist > 320.0)
		{
			continue;
		}
		const FVector Tan =
		    NextSpline->GetDirectionAtDistanceAlongSpline(Dist, ESplineCoordinateSpace::World).GetSafeNormal();
		const float Dot = FVector::DotProduct(Tan, TravelDir);
		const float AbsAlign = FMath::Abs(Dot);
		if (AbsAlign < 0.35f)
		{
			continue;
		}
		const double NextDirSign = (Dot >= 0.0f) ? 1.0 : -1.0;
		const float NextRemainingCm = (NextDirSign > 0.0) ? (Len - Dist) : Dist;
		if (NextRemainingCm < 25.0f)
		{
			continue;
		}
		const float Score = AbsAlign * 400.0f - static_cast<float>(CandDist);
		if (Score > BestScore)
		{
			BestScore = Score;
			BestOwner = NextOwner;
		}
	}

	if (IsValid(BestOwner))
	{
		return AssignTrackIfValidSpline(BestOwner, WorldPos, TravelDir, PrevEdgeWorldDir, 320.0, 0.35, false,
		                                InOutTrack);
	}

	return false;
}

bool TryTransitionToNearbySpline(UWorld* World, const AActor* Cart, const FVector& WorldPos, const FVector& TravelDir,
                                 const FVector& ExitPt, const FVector& PrevEdgeWorldDir,
                                 FCupSledActiveGrindTrack& InOutTrack)
{
	if (!IsValid(World) || !IsValid(Cart))
	{
		return false;
	}
	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(CupSledSplineTransitionSweep), false);
	QueryParams.AddIgnoredActor(Cart);
	if (AActor* CurOwner = InOutTrack.OwnerActor.Get())
	{
		QueryParams.AddIgnoredActor(CurOwner);
	}
	if (const AFGWheeledVehicle* Veh = Cast<AFGWheeledVehicle>(Cart))
	{
		if (const AActor* Driver = Cast<AActor>(Veh->GetDriver()))
		{
			QueryParams.AddIgnoredActor(Driver);
		}
	}

	FCollisionObjectQueryParams ObjParams;
	ObjParams.AddObjectTypesToQuery(ECC_WorldStatic);
	ObjParams.AddObjectTypesToQuery(ECC_WorldDynamic);

	const FVector SweepCenter = ExitPt + TravelDir * 45.0;
	TArray<FHitResult> Hits;
	if (!World->SweepMultiByObjectType(Hits, SweepCenter + FVector(0.0, 0.0, 35.0),
	                                   SweepCenter - FVector(0.0, 0.0, 35.0), FQuat::Identity, ObjParams,
	                                   FCollisionShape::MakeSphere(260.0f), QueryParams))
	{
		return false;
	}

	TSet<AActor*> Checked;
	for (const FHitResult& Hit : Hits)
	{
		AActor* HitActor = Hit.GetActor();
		if (!IsValid(HitActor) || Checked.Contains(HitActor))
		{
			continue;
		}
		Checked.Add(HitActor);
		if (AssignTrackIfValidSpline(HitActor, WorldPos, TravelDir, PrevEdgeWorldDir, 240.0, 0.45, true, InOutTrack))
		{
			return true;
		}
	}
	return false;
}

CupSled::Core::FSledGrindSample BuildSampleFromSpline(const USplineComponent* Spline, float Dist, double DirectionSign,
                                                      CupSled::Core::EGrindSurfaceKind Kind, const FVector& WorldPos,
                                                      double LateralOffsetCm = 0.0, double TopHeightOffsetCm = 0.0,
                                                      bool bPositionIsSurfaceTop = false)
{
	CupSled::Core::FSledGrindSample Sample;
	const float Len = Spline->GetSplineLength();
	const float ClampedDist = FMath::Clamp(Dist, 0.0f, Len);
	const FVector RawPt = Spline->GetLocationAtDistanceAlongSpline(ClampedDist, ESplineCoordinateSpace::World);
	const FVector Tan =
	    Spline->GetDirectionAtDistanceAlongSpline(ClampedDist, ESplineCoordinateSpace::World).GetSafeNormal() *
	    DirectionSign;
	const FVector Up = ComputeSplineUp(Spline, ClampedDist);
	const FVector Right = ComputeSplineRight(Spline, ClampedDist, Up);
	const FVector Pt = RawPt + Right * LateralOffsetCm + Up * TopHeightOffsetCm;

	const bool bPastExit = (DirectionSign >= 0.0) ? (ClampedDist >= (Len - 12.0f)) : (ClampedDist <= 12.0f);
	Sample.bValid = true;
	Sample.bStillOnSpline = !bPastExit && (Len > 12.0f);
	Sample.bPositionIsSurfaceTop = bPositionIsSurfaceTop;
	Sample.SurfaceKind = Kind;
	Sample.SplinePosition = {Pt.X, Pt.Y, Pt.Z};
	Sample.SplineTangent = {Tan.X, Tan.Y, Tan.Z};
	Sample.SplineUp = {Up.X, Up.Y, Up.Z};
	Sample.SplineDistanceCm = ClampedDist;
	Sample.SplineLengthCm = Len;
	Sample.DistanceToSplineCm = FVector::Dist(Pt, WorldPos);
	return Sample;
}
} // namespace

CupSled::Core::FSledGrindSample FCupSledSplineFinder::SampleGrindSpline(
    UWorld* World, const AFGWheeledVehicle* Cart, const FVector& WorldPos, const FVector& WorldVel,
    const CupSled::Core::FSledSimState& CurrentSimState, const CupSled::Core::FSledTuningConfig& Config,
    FCupSledActiveGrindTrack& InOutTrack)
{
	CupSled::Core::FSledGrindSample Sample;
	if (!Config.bEnableGrindTestMode || !IsValid(World) || !IsValid(Cart))
	{
		InOutTrack.Reset();
		return Sample;
	}

	// Continue tracking currently locked beam segment
	if (CurrentSimState.bIsGrinding && InOutTrack.bIsBeamSegment)
	{
		const FVector BaseDir = (InOutTrack.BeamEnd - InOutTrack.BeamStart).GetSafeNormal();
		const double RawDist = FVector::DotProduct(WorldPos - InOutTrack.BeamStart, BaseDir);
		const bool bNearEnd =
		    (InOutTrack.DirectionSign > 0.0) ? (RawDist >= InOutTrack.BeamLengthCm - 35.0) : (RawDist <= 35.0);
		if (bNearEnd)
		{
			const FVector TravelDir = BaseDir * InOutTrack.DirectionSign;
			const FVector ExitPt = (InOutTrack.DirectionSign > 0.0) ? InOutTrack.BeamEnd : InOutTrack.BeamStart;
			TryTransitionToNextBeam(World, Cart, ExitPt, TravelDir, InOutTrack);
		}

		Sample =
		    BuildSampleFromBeam(InOutTrack.BeamStart, InOutTrack.BeamEnd, InOutTrack.BeamUp, InOutTrack.BeamLengthCm,
		                        InOutTrack.DirectionSign, WorldPos, InOutTrack.bPositionIsSurfaceTop);
		if (!Sample.bStillOnSpline)
		{
			InOutTrack.Reset();
		}
		return Sample;
	}

	// Continue tracking currently locked spline
	if (CurrentSimState.bIsGrinding && InOutTrack.Spline.IsValid() && InOutTrack.OwnerActor.IsValid())
	{
		USplineComponent* Spline = InOutTrack.Spline.Get();
		const float Len = Spline->GetSplineLength();
		const float Key = Spline->FindInputKeyClosestToWorldLocation(WorldPos);
		const float Dist = FMath::Clamp(Spline->GetDistanceAlongSplineAtSplineInputKey(Key), 0.0f, Len);
		InOutTrack.LastDistanceCm = Dist;

		const float SpeedCmPerSec = static_cast<float>(WorldVel.Size());
		const float LookaheadCm = FMath::Clamp(SpeedCmPerSec * 0.10f, 65.0f, 260.0f);
		const float TransitionTriggerCm = FMath::Clamp(SpeedCmPerSec * 0.035f, 35.0f, 140.0f);
		const float RemainingCm = (InOutTrack.DirectionSign > 0.0) ? (Len - Dist) : Dist;
		const bool bNearStart = (Dist <= LookaheadCm && InOutTrack.DirectionSign < 0.0);
		const bool bNearEnd = (Dist >= (Len - LookaheadCm) && InOutTrack.DirectionSign > 0.0);
		if ((bNearStart || bNearEnd) && RemainingCm <= TransitionTriggerCm)
		{
			const FVector TravelDir =
			    Spline->GetDirectionAtDistanceAlongSpline(Dist, ESplineCoordinateSpace::World).GetSafeNormal() *
			    InOutTrack.DirectionSign;
			const FVector ExitPt = Spline->GetLocationAtDistanceAlongSpline(InOutTrack.DirectionSign > 0.0 ? Len : 0.0f,
			                                                                ESplineCoordinateSpace::World);
			FVector PrevEdgeWorldDir = FVector::ZeroVector;
			if (InOutTrack.SurfaceKind == CupSled::Core::EGrindSurfaceKind::RailroadTrack &&
			    FMath::Abs(InOutTrack.RailLateralSign) > 0.5)
			{
				const FVector OldUp = ComputeSplineUp(Spline, Dist);
				const FVector OldRight = ComputeSplineRight(Spline, Dist, OldUp);
				PrevEdgeWorldDir = OldRight * InOutTrack.RailLateralSign;
			}
			const bool bTransitioned =
			    TryTransitionToConnectedSpline(InOutTrack.OwnerActor.Get(), WorldPos, TravelDir, PrevEdgeWorldDir,
			                                   InOutTrack) ||
			    TryTransitionToNearbySpline(World, Cart, WorldPos, TravelDir, ExitPt, PrevEdgeWorldDir, InOutTrack);
			if (bTransitioned)
			{
				Spline = InOutTrack.Spline.Get();
				const float NewKey = Spline->FindInputKeyClosestToWorldLocation(WorldPos);
				const float NewDist = FMath::Clamp(Spline->GetDistanceAlongSplineAtSplineInputKey(NewKey), 0.0f,
				                                   Spline->GetSplineLength());
				InOutTrack.LastDistanceCm = NewDist;
				const bool bRail = (InOutTrack.SurfaceKind == CupSled::Core::EGrindSurfaceKind::RailroadTrack);
				Sample =
				    BuildSampleFromSpline(Spline, NewDist, InOutTrack.DirectionSign, InOutTrack.SurfaceKind, WorldPos,
				                          bRail ? (InOutTrack.RailLateralSign * InOutTrack.RailEdgeHalfWidthCm) : 0.0,
				                          bRail ? InOutTrack.RailTopHeightCm : 0.0, bRail);
				const float NewRemaining =
				    (InOutTrack.DirectionSign > 0.0) ? (Spline->GetSplineLength() - NewDist) : NewDist;
				if (NewRemaining >= 20.0f)
				{
					Sample.bStillOnSpline = true;
				}
				return Sample;
			}
		}

		const bool bRail = (InOutTrack.SurfaceKind == CupSled::Core::EGrindSurfaceKind::RailroadTrack);
		Sample = BuildSampleFromSpline(Spline, Dist, InOutTrack.DirectionSign, InOutTrack.SurfaceKind, WorldPos,
		                               bRail ? (InOutTrack.RailLateralSign * InOutTrack.RailEdgeHalfWidthCm) : 0.0,
		                               bRail ? InOutTrack.RailTopHeightCm : 0.0, bRail);
		if (!Sample.bStillOnSpline)
		{
			InOutTrack.Reset();
		}
		return Sample;
	}

	InOutTrack.Reset();

	if (CurrentSimState.GrindCooldownSec > 0.0)
	{
		return Sample;
	}

	const float SearchRadius = static_cast<float>(Config.GrindCaptureRadiusCm + 95.0);
	const FVector SweepStart = WorldPos + FVector(0.0, 0.0, 50.0);
	const FVector SweepEnd = WorldPos - FVector(0.0, 0.0, 135.0);

	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(CupSledGrindSweep), false);
	QueryParams.AddIgnoredActor(Cart);
	if (const AActor* Driver = Cast<AActor>(Cart->GetDriver()))
	{
		QueryParams.AddIgnoredActor(Driver);
	}

	FCollisionObjectQueryParams ObjParams;
	ObjParams.AddObjectTypesToQuery(ECC_WorldStatic);
	ObjParams.AddObjectTypesToQuery(ECC_WorldDynamic);

	TArray<FHitResult> Hits;
	if (!World->SweepMultiByObjectType(Hits, SweepStart, SweepEnd, FQuat::Identity, ObjParams,
	                                   FCollisionShape::MakeSphere(SearchRadius), QueryParams))
	{
		return Sample;
	}

	const FVector VelDir = WorldVel.GetSafeNormal();
	const FVector CartFwd = Cart->GetActorForwardVector().GetSafeNormal();
	const FVector RefDir = VelDir.IsNearlyZero() ? CartFwd : VelDir;
	double BestDist = Config.GrindCaptureRadiusCm;
	TSet<AActor*> CheckedActors;

	for (const FHitResult& Hit : Hits)
	{
		// Check Beam or Tagged Ledge (lightweight instance or actor) first
		FVector BeamStart, BeamEnd, BeamUp;
		double BeamLen = 0.0;
		bool bIsTaggedEdge = false;
		if (TryExtractBeamSegmentFromHit(Hit, WorldPos, RefDir, BeamStart, BeamEnd, BeamUp, BeamLen, bIsTaggedEdge))
		{
			const FVector BaseDir = (BeamEnd - BeamStart) / FMath::Max(1.0, BeamLen);
			const double RawDist = FVector::DotProduct(WorldPos - BeamStart, BaseDir);
			const double ClampedDist = FMath::Clamp(RawDist, 0.0, BeamLen);
			const FVector Pt = BeamStart + BaseDir * ClampedDist;
			const double RadialDist = FVector::Dist(Pt, WorldPos);
			if (RadialDist <= BestDist)
			{
				double DotVel = FVector::DotProduct(BaseDir, RefDir);
				if (FMath::Abs(DotVel) < 0.22)
				{
					DotVel = FVector::DotProduct(BaseDir, CartFwd);
				}
				if (FMath::Abs(DotVel) >= 0.22 || (RadialDist <= (BestDist * 0.65) && FMath::Abs(DotVel) >= 0.15))
				{
					const double DirSign = (DotVel >= 0.0) ? 1.0 : -1.0;
					const FVector RailTan = (BaseDir * DirSign).GetSafeNormal();
					FVector Up = BeamUp.GetSafeNormal();
					if (Up.Z < 0.0)
					{
						Up = -Up;
					}
					if (Up.IsNearlyZero())
					{
						Up = FVector::UpVector;
					}
					const double AlongDist = (DirSign > 0.0) ? ClampedDist : (BeamLen - ClampedDist);
					if (CupSled::Core::IsValidTopGrindApproach(ToDVec3(WorldPos), ToDVec3(WorldVel), ToDVec3(Pt),
					                                           ToDVec3(RailTan), ToDVec3(Up), AlongDist, BeamLen,
					                                           Config.GrindCaptureRadiusCm) &&
					    (BeamLen - AlongDist) >= 40.0)
					{
						BestDist = RadialDist;

						InOutTrack.Reset();
						InOutTrack.bIsBeamSegment = true;
						InOutTrack.bPositionIsSurfaceTop = bIsTaggedEdge;
						InOutTrack.BeamStart = BeamStart;
						InOutTrack.BeamEnd = BeamEnd;
						InOutTrack.BeamUp = Up;
						InOutTrack.BeamLengthCm = BeamLen;
						InOutTrack.DirectionSign = DirSign;
						InOutTrack.SurfaceKind = CupSled::Core::EGrindSurfaceKind::Beam;

						Sample = BuildSampleFromBeam(BeamStart, BeamEnd, Up, BeamLen, DirSign, WorldPos, bIsTaggedEdge);
					}
				}
			}
			continue;
		}

		AActor* CandidateActor = Hit.GetActor();
		if (AAbstractInstanceManager* AIM = Cast<AAbstractInstanceManager>(CandidateActor))
		{
			CandidateActor = nullptr;
			FInstanceHandle Handle;
			if (AIM->ResolveHit(Hit, Handle))
			{
				CandidateActor = AAbstractInstanceManager::GetOwnerByHandle(Handle);
			}
		}

		if (!IsValid(CandidateActor) || CheckedActors.Contains(CandidateActor))
		{
			continue;
		}
		CheckedActors.Add(CandidateActor);

		if (IsActorNoGrindTagged(CandidateActor))
		{
			continue;
		}

		const auto Kind = ClassifySplineActor(CandidateActor);
		if (Kind == CupSled::Core::EGrindSurfaceKind::None || Kind == CupSled::Core::EGrindSurfaceKind::Beam)
		{
			continue;
		}

		IFGSplineBuildableInterface* SplineIface = Cast<IFGSplineBuildableInterface>(CandidateActor);
		if (!SplineIface)
		{
			continue;
		}

		USplineComponent* Spline = SplineIface->GetSplineComponent();
		const float Len = IsValid(Spline) ? Spline->GetSplineLength() : 0.0f;
		if (!IsValid(Spline) || Len < 100.0f)
		{
			continue;
		}

		const float Key = Spline->FindInputKeyClosestToWorldLocation(WorldPos);
		const float DistAlong = FMath::Clamp(Spline->GetDistanceAlongSplineAtSplineInputKey(Key), 0.0f, Len);
		double LatSign = 0.0;
		double TopZ = 0.0;
		double EdgeHalfW = 0.0;
		const double RadialDist = ComputeDistanceToCandidateTrack(CandidateActor, Spline, DistAlong, WorldPos,
		                                                          FVector::ZeroVector, LatSign, TopZ, EdgeHalfW);
		if (RadialDist > BestDist)
		{
			continue;
		}

		const FVector RawTan =
		    Spline->GetDirectionAtDistanceAlongSpline(DistAlong, ESplineCoordinateSpace::World).GetSafeNormal();
		double DotVel = FVector::DotProduct(RawTan, RefDir);
		if (FMath::Abs(DotVel) < 0.22)
		{
			DotVel = FVector::DotProduct(RawTan, CartFwd);
		}
		if (FMath::Abs(DotVel) < 0.15 || (FMath::Abs(DotVel) < 0.22 && RadialDist > (BestDist * 0.65)))
		{
			continue;
		}

		const double DirSign = (DotVel >= 0.0) ? 1.0 : -1.0;
		const bool bRail = (Kind == CupSled::Core::EGrindSurfaceKind::RailroadTrack);
		const FVector CenterPt = Spline->GetLocationAtDistanceAlongSpline(DistAlong, ESplineCoordinateSpace::World);
		const FVector SplineUp = ComputeSplineUp(Spline, DistAlong);
		const FVector SplineRight = ComputeSplineRight(Spline, DistAlong, SplineUp);
		const FVector SurfaceTopPt =
		    bRail ? (CenterPt + SplineRight * (LatSign * EdgeHalfW) + SplineUp * TopZ) : (CenterPt + SplineUp * 20.0);
		const FVector TravelTan = RawTan * DirSign;
		const double TravelAlongDist =
		    (DirSign > 0.0) ? static_cast<double>(DistAlong) : static_cast<double>(Len - DistAlong);
		if (!CupSled::Core::IsValidTopGrindApproach(ToDVec3(WorldPos), ToDVec3(WorldVel), ToDVec3(SurfaceTopPt),
		                                            ToDVec3(TravelTan), ToDVec3(SplineUp), TravelAlongDist,
		                                            static_cast<double>(Len), Config.GrindCaptureRadiusCm) ||
		    (static_cast<double>(Len) - TravelAlongDist) < 40.0)
		{
			continue;
		}

		BestDist = RadialDist;

		InOutTrack.Reset();
		InOutTrack.Spline = Spline;
		InOutTrack.OwnerActor = CandidateActor;
		InOutTrack.LastDistanceCm = DistAlong;
		InOutTrack.DirectionSign = DirSign;
		InOutTrack.SurfaceKind = Kind;
		if (bRail)
		{
			InOutTrack.RailLateralSign = LatSign;
			InOutTrack.RailTopHeightCm = TopZ;
			InOutTrack.RailEdgeHalfWidthCm = EdgeHalfW;
		}

		Sample = BuildSampleFromSpline(Spline, DistAlong, DirSign, Kind, WorldPos, bRail ? (LatSign * EdgeHalfW) : 0.0,
		                               bRail ? TopZ : 0.0, bRail);
	}

	return Sample;
}

namespace
{
void ComputeWorldOBBFromLocalBox(const FTransform& Tx, const FBox& LocalBox, FVector& OutCenter, FVector& OutExtent,
                                 FQuat& OutRot)
{
	if (LocalBox.IsValid != 0 && LocalBox.GetSize().GetMax() > 5.0)
	{
		const FVector LocalCenter = 0.5 * (LocalBox.Min + LocalBox.Max);
		const FVector Scale = Tx.GetScale3D().GetAbs();
		OutCenter = Tx.TransformPosition(LocalCenter);
		OutExtent = 0.5 * (LocalBox.Max - LocalBox.Min) * Scale + FVector(3.0);
		OutRot = Tx.GetRotation();
	}
	else
	{
		OutCenter = Tx.GetLocation();
		OutExtent = FVector(100.0);
		OutRot = Tx.GetRotation();
	}
}

struct FTagTraceTarget
{
	bool bIsLightweight = false;
	FLightweightBuildableInstanceRef LwRef{};
	TSubclassOf<AFGBuildable> LwClass;
	const FRuntimeBuildableInstanceData* LwData = nullptr;
	const FFactoryCustomizationData* LwCust = nullptr;
	AFGBuildable* Buildable = nullptr;
	IFGColorInterface* ColorIface = nullptr;
};

bool ResolveTagTargetFromRay(UWorld* World, const AActor* IgnoreActor, const FVector& TraceStart,
                             const FVector& TraceEnd, FTagTraceTarget& OutTarget)
{
	OutTarget = FTagTraceTarget{};
	if (!IsValid(World))
	{
		return false;
	}

	FCollisionQueryParams Params(SCENE_QUERY_STAT(CupSledTagTrace), false);
	if (IsValid(IgnoreActor))
	{
		Params.AddIgnoredActor(IgnoreActor);
	}
	FHitResult Hit;
	if (!World->LineTraceSingleByChannel(Hit, TraceStart, TraceEnd, ECC_Vehicle, Params,
	                                     FCupSledSplineFinder::MakeSolidWorldResponseParams()))
	{
		return false;
	}

	AActor* HitActor = Hit.GetActor();
	if (AAbstractInstanceManager* AIM = Cast<AAbstractInstanceManager>(HitActor))
	{
		FInstanceHandle Handle;
		if (AIM->ResolveHit(Hit, Handle))
		{
			if (AFGLightweightBuildableSubsystem::ResolveLightweightInstance(Handle, OutTarget.LwRef))
			{
				OutTarget.LwClass = OutTarget.LwRef.GetBuildableClass();
				OutTarget.LwData = OutTarget.LwRef.ResolveBuildableInstanceData();
				OutTarget.LwCust = OutTarget.LwRef.GetCustomizationData();
				if (!OutTarget.LwClass || OutTarget.LwData == nullptr || OutTarget.LwCust == nullptr)
				{
					return false;
				}
				OutTarget.bIsLightweight = true;
				return true;
			}
			HitActor = AAbstractInstanceManager::GetOwnerByHandle(Handle);
		}
	}

	OutTarget.Buildable = Cast<AFGBuildable>(HitActor);
	OutTarget.ColorIface = Cast<IFGColorInterface>(OutTarget.Buildable);
	return IsValid(OutTarget.Buildable) && OutTarget.ColorIface != nullptr;
}

template <typename TMutateFn>
bool ModifyTagTargetCustomization(UWorld* World, const AActor* IgnoreActor, const FVector& TraceStart,
                                  const FVector& TraceEnd, bool bApplyChange, TMutateFn&& MutateFn,
                                  FVector& OutBoxCenter, FVector& OutBoxExtent, FQuat& OutBoxRot)
{
	FTagTraceTarget Target;
	if (!ResolveTagTargetFromRay(World, IgnoreActor, TraceStart, TraceEnd, Target))
	{
		return false;
	}

	if (Target.bIsLightweight)
	{
		FFactoryCustomizationData NewData = *Target.LwCust;
		MutateFn(Target.LwClass.Get(), nullptr, NewData);
		if (bApplyChange)
		{
			Target.LwRef.SetCustomizationData(NewData);
		}
		ComputeWorldOBBFromLocalBox(Target.LwData->Transform, Target.LwData->BoundingBox, OutBoxCenter, OutBoxExtent,
		                            OutBoxRot);
		return true;
	}

	FFactoryCustomizationData NewData = Target.ColorIface->GetCustomizationData_Native();
	MutateFn(Target.Buildable->GetClass(), Target.Buildable, NewData);
	if (bApplyChange)
	{
		Target.ColorIface->SetCustomizationData_Native(NewData, true);
	}
	ComputeWorldOBBFromLocalBox(Target.Buildable->GetActorTransform(), Target.Buildable->GetCombinedClearanceBox(),
	                            OutBoxCenter, OutBoxExtent, OutBoxRot);
	return true;
}

bool ProcessGrindTagAlongRay(UWorld* World, const AActor* IgnoreActor, const FVector& TraceStart,
                             const FVector& TraceEnd, bool bToggle, FCupSledGrindTagResult& OutResult)
{
	OutResult = FCupSledGrindTagResult{};
	auto Mutator = [&](const UClass* TargetCls, AFGBuildable* Buildable, FFactoryCustomizationData& NewData)
	{
		const bool bIsBeam = TargetCls != nullptr && TargetCls->IsChildOf(AFGBuildableBeam::StaticClass());
		const bool bNaturallyGrindable =
		    bIsBeam ||
		    (Buildable != nullptr && ClassifySplineActor(Buildable) != CupSled::Core::EGrindSurfaceKind::None);
		if (bToggle)
		{
			NewData.PatternRotation ^=
			    bNaturallyGrindable ? CupSled::Core::kGrindTagNoGrindBit : CupSled::Core::kGrindTagForceGrindBit;
		}
		OutResult.bGrindEnabled = bNaturallyGrindable ? !HasNoGrindTag(&NewData) : HasForceGrindTag(&NewData);
		if (Buildable != nullptr)
		{
			if (const IFGSplineBuildableInterface* SpIf = Cast<IFGSplineBuildableInterface>(Buildable))
			{
				if (const USplineComponent* Spl = SpIf->GetSplineComponent(); IsValid(Spl))
				{
					const float MidDist = Spl->GetSplineLength() * 0.5f;
					OutResult.BoxCenter = Spl->GetLocationAtDistanceAlongSpline(MidDist, ESplineCoordinateSpace::World);
					OutResult.BoxExtent = FVector(FMath::Min(150.0f, Spl->GetSplineLength() * 0.5f), 45.0f, 45.0f);
					OutResult.BoxRot =
					    Spl->GetRotationAtDistanceAlongSpline(MidDist, ESplineCoordinateSpace::World).Quaternion();
				}
			}
		}
		const FString KindLabel =
		    bNaturallyGrindable ? (bIsBeam ? TEXT("Beam") : TEXT("Rail/Spline")) : TEXT("Surface Edge");
		OutResult.ToastMessage = FString::Printf(TEXT("%s: %s"), *KindLabel,
		                                         OutResult.bGrindEnabled ? TEXT("GRINDABLE ON") : TEXT("GRINDING OFF"));
	};

	FVector BoxCenter, BoxExtent;
	FQuat BoxRot;
	if (!ModifyTagTargetCustomization(World, IgnoreActor, TraceStart, TraceEnd, bToggle, Mutator, BoxCenter, BoxExtent,
	                                  BoxRot))
	{
		return false;
	}
	if (OutResult.BoxExtent.IsNearlyZero())
	{
		OutResult.BoxCenter = BoxCenter;
		OutResult.BoxExtent = BoxExtent;
		OutResult.BoxRot = BoxRot;
	}
	OutResult.bSuccess = true;
	return true;
}
} // namespace

FCollisionResponseParams FCupSledSplineFinder::MakeSolidWorldResponseParams()
{
	FCollisionResponseContainer Resp(ECR_Ignore);
	Resp.SetResponse(ECC_WorldStatic, ECR_Block);
	Resp.SetResponse(ECC_WorldDynamic, ECR_Block);
	return FCollisionResponseParams(Resp);
}

bool FCupSledSplineFinder::TryToggleGrindTagAlongRay(UWorld* World, const AActor* IgnoreActor,
                                                     const FVector& TraceStart, const FVector& TraceEnd,
                                                     FCupSledGrindTagResult& OutResult)
{
	return ProcessGrindTagAlongRay(World, IgnoreActor, TraceStart, TraceEnd, true, OutResult);
}

bool FCupSledSplineFinder::TryInspectGrindTagAlongRay(UWorld* World, const AActor* IgnoreActor,
                                                      const FVector& TraceStart, const FVector& TraceEnd,
                                                      FCupSledGrindTagResult& OutResult)
{
	return ProcessGrindTagAlongRay(World, IgnoreActor, TraceStart, TraceEnd, false, OutResult);
}

CupSled::Core::EVertSurfaceKind FCupSledSplineFinder::ClassifyVertSurfaceHit(const FHitResult& Hit)
{
	if (!Hit.bBlockingHit)
	{
		return CupSled::Core::EVertSurfaceKind::None;
	}

	AActor* HitActor = Hit.GetActor();
	if (AAbstractInstanceManager* AIM = Cast<AAbstractInstanceManager>(HitActor))
	{
		FInstanceHandle Handle;
		if (AIM->ResolveHit(Hit, Handle))
		{
			FLightweightBuildableInstanceRef LwRef;
			if (AFGLightweightBuildableSubsystem::ResolveLightweightInstance(Handle, LwRef))
			{
				const FFactoryCustomizationData* Cust = LwRef.GetCustomizationData();
				if (HasNoVertTag(Cust))
				{
					return CupSled::Core::EVertSurfaceKind::BlockedVert;
				}
				if (HasForceVertTag(Cust))
				{
					return CupSled::Core::EVertSurfaceKind::QuarterPipe;
				}
				const TSubclassOf<AFGBuildable> LwClass = LwRef.GetBuildableClass();
				return (LwClass != nullptr && IsQuarterPipeVertClass(LwClass.Get()))
				           ? CupSled::Core::EVertSurfaceKind::QuarterPipe
				           : CupSled::Core::EVertSurfaceKind::BuildableSurface;
			}
			HitActor = AAbstractInstanceManager::GetOwnerByHandle(Handle);
		}
	}

	if (!IsValid(HitActor) || !HitActor->IsA<AFGBuildable>())
	{
		return CupSled::Core::EVertSurfaceKind::None;
	}
	const FFactoryCustomizationData* Cust = GetActorCustomizationData(HitActor);
	if (HasNoVertTag(Cust))
	{
		return CupSled::Core::EVertSurfaceKind::BlockedVert;
	}
	if (HasForceVertTag(Cust) || IsQuarterPipeVertClass(HitActor->GetClass()))
	{
		return CupSled::Core::EVertSurfaceKind::QuarterPipe;
	}
	return CupSled::Core::EVertSurfaceKind::BuildableSurface;
}

bool FCupSledSplineFinder::TryToggleVertTagAlongRay(UWorld* World, const AActor* IgnoreActor, const FVector& TraceStart,
                                                    const FVector& TraceEnd, FCupSledVertTagResult& OutResult)
{
	OutResult = FCupSledVertTagResult{};
	auto Mutator = [&](const UClass* TargetCls, AFGBuildable*, FFactoryCustomizationData& NewData)
	{
		const bool bNaturalQP = IsQuarterPipeVertClass(TargetCls);
		const uint8 Preserved = static_cast<uint8>(
		    NewData.PatternRotation & ~(CupSled::Core::kVertTagNoVertBit | CupSled::Core::kVertTagForceVertBit));
		const bool bNo = (NewData.PatternRotation & CupSled::Core::kVertTagNoVertBit) != 0;
		const bool bForce = (NewData.PatternRotation & CupSled::Core::kVertTagForceVertBit) != 0;
		if (bNaturalQP)
		{
			NewData.PatternRotation =
			    bNo ? Preserved : static_cast<uint8>(Preserved | CupSled::Core::kVertTagNoVertBit);
			OutResult.TagMode = bNo ? 0 : 2;
		}
		else if (!bForce && !bNo)
		{
			NewData.PatternRotation = static_cast<uint8>(Preserved | CupSled::Core::kVertTagForceVertBit);
			OutResult.TagMode = 1;
		}
		else if (bForce)
		{
			NewData.PatternRotation = static_cast<uint8>(Preserved | CupSled::Core::kVertTagNoVertBit);
			OutResult.TagMode = 2;
		}
		else
		{
			NewData.PatternRotation = Preserved;
			OutResult.TagMode = 0;
		}

		if (OutResult.TagMode == 1)
		{
			OutResult.ToastMessage = TEXT("Surface: VERT FORCE ON (Colors Preserved)");
		}
		else if (OutResult.TagMode == 2)
		{
			OutResult.ToastMessage = bNaturalQP ? TEXT("QuarterPipe: VERT BLOCKED (Colors Preserved)")
			                                    : TEXT("Surface: VERT BLOCKED (Colors Preserved)");
		}
		else
		{
			OutResult.ToastMessage = bNaturalQP ? TEXT("QuarterPipe: VERT AUTO") : TEXT("Surface: VERT AUTO");
		}
	};

	if (!ModifyTagTargetCustomization(World, IgnoreActor, TraceStart, TraceEnd, true, Mutator, OutResult.BoxCenter,
	                                  OutResult.BoxExtent, OutResult.BoxRot))
	{
		return false;
	}
	OutResult.bSuccess = true;
	return true;
}
