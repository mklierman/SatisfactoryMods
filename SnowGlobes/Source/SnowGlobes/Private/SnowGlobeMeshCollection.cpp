// Find buildings, splines, and scenery around the landmark, then work out what fits

#include "SnowGlobeMiniatureComponent.h"

#include "AbstractInstanceManager.h"
#include "Buildables/FGBuildableSpaceElevator.h"
#include "Buildables/FGBuildableTradingPost.h"
#include "Buildables/FGBuildableWire.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SplineMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "FGBuildableSubsystem.h"
#include "FGColoredInstanceMeshProxy.h"
#include "FGSchematicManager.h"
#include "FGSplineBuildableInterface.h"
#include "FGVertexAnimatedMeshComponent.h"
#include "FGLightweightBuildableSubsystem.h"
#include "Materials/MaterialInterface.h"
#include "Misc/PackageName.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "SnowGlobeDisplay.h"
#include "SnowGlobeMarker.h"
#include "SnowGlobeScene.h"
#include "UObject/UObjectIterator.h"

namespace
{
	// Some fixes for specific buildings
	constexpr double WireRadius = 0.06;
	const FName ElevatorArmMesh(TEXT("/Game/FactoryGame/Buildable/Factory/SpaceElevator/Mesh/SK_SpaceElevatorArm_01"));
	const FName HubShuttleMesh(TEXT("/Game/FactoryGame/Buildable/Factory/TradingPost/Mesh/SK_Tradingpost"));
	const FName QuantumEncoderMesh(TEXT("/Game/FactoryGame/Buildable/Factory/QuantumEncoder/Mesh/SK_QuantumEncoder_01"));
	const FName ResourceSinkDetailMesh(TEXT("/Game/FactoryGame/Buildable/Factory/ResourceSink/Mesh/SK_ResourceSink"));

	bool FitsInGlobe(const FBox& bounds, const FTransform& transform, double radius)
	{
		FVector corners[8];
		bounds.GetVertices(corners);
		for (const FVector& point : corners)
		{
			if (transform.TransformPosition(point).SizeSquared() > FMath::Square(radius))
			{
				return false;
			}
		}

		return true;
	}

	bool FitSkeletalMeshAroundItsPivot(const FBox& bounds, double radius, FTransform& transform)
	{
		if (FitsInGlobe(bounds, transform, radius))
		{
			return true;
		}

		const FVector pivot = transform.GetLocation();
		const double room = FMath::Square(radius) - pivot.SizeSquared();
		if (room <= 0.0)
		{
			return false;
		}

		double fraction = 1.0;
		FVector corners[8];
		bounds.GetVertices(corners);
		for (const FVector& point : corners)
		{
			const FVector ray = transform.TransformVector(point);
			const double lengthSquared = ray.SizeSquared();
			if (lengthSquared > UE_SMALL_NUMBER)
			{
				const double along = FVector::DotProduct(pivot, ray);
				const double limit = (FMath::Sqrt(FMath::Square(along) + lengthSquared * room) - along) / lengthSquared;
				fraction = FMath::Min(fraction, limit);
			}
		}

		transform.SetScale3D(transform.GetScale3D() * fraction);
		return fraction > UE_KINDA_SMALL_NUMBER;
	}

	void ReadMeshSettings(const UMeshComponent& mesh, FSnowGlobeMeshStyle& style)
	{
		style.PrimitiveData = mesh.GetCustomPrimitiveData().Data;
		const int32 materialCount = mesh.GetNumMaterials();
		style.Materials.Reserve(materialCount);

		for (int32 slot = 0; slot < materialCount; ++slot)
		{
			style.Materials.Add(mesh.GetMaterial(slot));
		}
	}

	TArray<float> ReadFactoryInstanceData(const UFGColoredInstanceMeshProxy& proxy)
	{
		TArray<float> data = proxy.mInstanceHandle.GetCustomData();
		if (data.IsEmpty())
		{
			if (const AFGBuildable* buildable = Cast<AFGBuildable>(proxy.GetOwner()))
			{
				data = buildable->GetCustomizationData_Native().Data;
			}
		}

		return data;
	}

	TConstArrayView<float> GetMiniatureInstanceData(const UInstancedStaticMeshComponent& mesh, int32 index)
	{
		const int32 count = mesh.NumCustomDataFloats;
		const int64 offset = int64(index) * count;
		if (index >= 0 && count > 0 && offset + count <= mesh.PerInstanceSMCustomData.Num())
		{
			return MakeArrayView(mesh.PerInstanceSMCustomData).Slice(int32(offset), count);
		}

		return {};
	}

	bool IsMiniatureSourceVisible(const UStaticMeshComponent& mesh)
	{
		return mesh.GetStaticMesh() && mesh.IsRegistered() && mesh.ShouldRender() && !mesh.bHiddenInGame && !mesh.IsEditorOnly() && mesh.bRenderInMainPass && !mesh.bOnlyOwnerSee;
	}

	bool IsAuthoredFactoryProxy(const UFGColoredInstanceMeshProxy& proxy)
	{
		if (!proxy.GetStaticMesh() || !proxy.IsRegistered() || proxy.IsEditorOnly() || proxy.bOnlyOwnerSee ||
			(proxy.mBlockInstancing && !proxy.mInstanceHandle.IsInstanced()) ||
			proxy.IsA<UFGVertexAnimatedMeshComponent>() || !Cast<AFGBuildable>(proxy.GetOwner()))
		{
			return false;
		}

		const UStaticMeshComponent* authored = Cast<UStaticMeshComponent>(proxy.GetArchetype());
		return authored && authored->GetStaticMesh() == proxy.GetStaticMesh() && authored->GetVisibleFlag() && !authored->bHiddenInGame && authored->bRenderInMainPass && !authored->bOnlyOwnerSee;
	}

	struct FSnowGlobeFactoryBody
	{
		UStaticMesh* Mesh = nullptr;
		const UMeshComponent* Source = nullptr;
		const UMeshComponent* Animation = nullptr;
	};

	const UStreamableRenderAsset* GetAnimationAsset(const UMeshComponent& animation)
	{
		if (const UFGVertexAnimatedMeshComponent* vertexMesh = Cast<UFGVertexAnimatedMeshComponent>(&animation))
		{
			return vertexMesh->GetStaticMesh();
		}

		if (const USkeletalMeshComponent* skeletalMesh = Cast<USkeletalMeshComponent>(&animation))
		{
			return skeletalMesh->GetSkeletalMeshAsset();
		}

		return nullptr;
	}

	const TCHAR* GetFurnaceTopMaterialPath(const UStaticMesh& mesh)
	{
		struct FIdleMaterial
		{
			FName MeshPackage;
			const TCHAR* Material;
		};

		static const FIdleMaterial idleMaterials[] = {
			{FName(TEXT("/Game/FactoryGame/Buildable/Factory/SmelterMk1/Mesh/SM_VAT_Smelter_01")),
				TEXT("/Game/FactoryGame/Buildable/Factory/SmelterMk1/Material/MI_VAT_Smelter_Idle.MI_VAT_Smelter_Idle")},
			{FName(TEXT("/Game/FactoryGame/Buildable/Factory/FoundryMk1/Mesh/SM_VAT_Foundry")),
				TEXT("/Game/FactoryGame/Buildable/Factory/FoundryMk1/Material/MI_VAT_Foundry_Idle.MI_VAT_Foundry_Idle")},
		};

		const FName package = mesh.GetOutermost()->GetFName();
		for (const FIdleMaterial& entry : idleMaterials)
		{
			if (package == entry.MeshPackage)
			{
				return entry.Material;
			}
		}
		return nullptr;
	}

	// Static replacements for animated factory meshes
	const TCHAR* GetStaticBodyPath(const UStreamableRenderAsset& animation)
	{
		struct FBodyReplacement
		{
			const TCHAR* Animation;
			const TCHAR* StaticBody;
		};

		static constexpr FBodyReplacement replacements[] = {
			{TEXT("/Game/FactoryGame/Buildable/Factory/GeneratorCoal/Mesh/SM_VAT_GeneratorCoal.SM_VAT_GeneratorCoal"),
				TEXT("/Game/FactoryGame/Buildable/Factory/GeneratorCoal/Mesh/GeneratorCoal_static.GeneratorCoal_static")},
			{TEXT("/Game/FactoryGame/Buildable/Factory/WaterPump/Mesh/SM_VA_WaterPump.SM_VA_WaterPump"),
				TEXT("/Game/FactoryGame/Buildable/Factory/WaterPump/Mesh/SM_WaterPump_01.SM_WaterPump_01")},
			{TEXT("/Game/FactoryGame/Buildable/Factory/Packager/Mesh/SK_Packager_01.SK_Packager_01"),
				TEXT("/Game/FactoryGame/Buildable/Factory/Packager/Mesh/SM_Packager_01.SM_Packager_01")},
			{TEXT("/Game/FactoryGame/Buildable/Factory/SmelterMk1/Mesh/SM_VAT_Smelter_01.SM_VAT_Smelter_01"),
				TEXT("/Game/FactoryGame/Buildable/Factory/SmelterMk1/Mesh/SmelterMk1_static.SmelterMk1_static")},
			{TEXT("/Game/FactoryGame/Buildable/Factory/SmelterMk1/Mesh/SK_SmelterMk1.SK_SmelterMk1"),
				TEXT("/Game/FactoryGame/Buildable/Factory/SmelterMk1/Mesh/SmelterMk1_static.SmelterMk1_static")},
			{TEXT("/Game/FactoryGame/Buildable/Factory/FoundryMk1/Mesh/SM_VAT_Foundry.SM_VAT_Foundry"),
				TEXT("/Game/FactoryGame/Buildable/Factory/FoundryMk1/Mesh/FoundryMk1_static.FoundryMk1_static")},
			{TEXT("/Game/FactoryGame/Buildable/Factory/ResourceSink/Mesh/SK_ResourceSink.SK_ResourceSink"),
				TEXT("/Game/FactoryGame/Buildable/Factory/ResourceSink/Mesh/SM_ResourceSink.SM_ResourceSink")},
		};

		const FString path = animation.GetPathName();
		for (const FBodyReplacement& entry : replacements)
		{
			if (path == entry.Animation)
			{
				return entry.StaticBody;
			}
		}

		return nullptr;
	}

	FSnowGlobeFactoryBody FindStaticFactoryBody(TConstArrayView<UMeshComponent*> meshes, TConstArrayView<UStaticMeshComponent*> staticMeshes)
	{
		FSnowGlobeFactoryBody fallback;
		bool multipleBodies = false;

		for (const UMeshComponent* mesh : meshes)
		{
			const UStreamableRenderAsset* animation = GetAnimationAsset(*mesh);
			if (!animation)
			{
				continue;
			}
			if (animation->GetOutermost()->GetFName() == QuantumEncoderMesh)
			{
				continue;
			}

			const TCHAR* bodyPath = GetStaticBodyPath(*animation);
			const FString directory = FPackageName::GetLongPackagePath(animation->GetOutermost()->GetName());

			for (UStaticMeshComponent* body : staticMeshes)
			{
				UStaticMesh* asset = body->GetStaticMesh();
				if (!asset || body->IsEditorOnly() || body->bOnlyOwnerSee)
				{
					continue;
				}
				if (bodyPath && asset->GetPathName() == bodyPath)
				{
					return {asset, body, mesh};
				}

				if (!bodyPath && directory.StartsWith(TEXT("/Game/FactoryGame/Buildable/Factory/")) &&
					body->IsA<UFGColoredInstanceMeshProxy>() && !body->IsA<UFGVertexAnimatedMeshComponent>() &&
					FPackageName::GetLongPackagePath(asset->GetOutermost()->GetName()) == directory)
				{
					if (fallback.Source && fallback.Source != body)
					{
						multipleBodies = true;
					}
					fallback = {asset, body, mesh};
				}
			}

			if (bodyPath)
			{
				if (UStaticMesh* asset = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(bodyPath)).LoadSynchronous())
				{
					return {asset, mesh, mesh};
				}
			}
		}

		if (multipleBodies)
		{
			return {};
		}

		return fallback;
	}

	struct FSnowGlobeMeshCollector
	{
		const FVector& Aim;
		const FTransform& WorldToGlobe;
		const double SourceRadius;
		const double Radius;
		TArray<FSnowGlobeMeshPiece>& Pieces;

		FVector ToGlobe(const FVector& position) const;
		FTransform ToGlobe(const FTransform& transform) const;
		bool BoundsFit(const FBoxSphereBounds& bounds) const;
		void AddBuildable(AFGBuildable& buildable) const;
		UStaticMesh* AddBuildableSpline(AFGBuildable& buildable) const;
		void AddSplineSegment(const USplineComponent& spline, const FSnowGlobeMeshStyle& style,	const FTransform& transform, float start, float end) const;
		void AddLightweightBuildable(const FRuntimeBuildableInstanceData& data, double radiusSquared) const;
		void AddMesh(const UStaticMeshComponent& mesh, const FTransform& worldTransform, TConstArrayView<float> instanceData = {}, bool fromBuildableInstance = false, UMaterialInterface* materialOverride = nullptr) const;
		bool AddFurnaceTop(UStaticMeshComponent& mesh) const;
		void AddComponent(UStaticMeshComponent& mesh) const;
		void AddSkeletalParts(const AActor& buildable, TConstArrayView<UMeshComponent*> meshes) const;
		bool AddStaticFactoryBody(const FSnowGlobeFactoryBody& body) const;
		void AddHandle(const FInstanceHandle& handle, const FSnowGlobeFactoryBody* copiedBody = nullptr) const;
		void AddHandles(TConstArrayView<FInstanceHandlePtr> handles, const FSnowGlobeFactoryBody* copiedBody, const UStaticMesh* splineMesh) const;
		void AddWire(const AFGBuildableWire& wire, UStaticMesh& cylinder) const;
		void AddWireSegment(const FVector& first, const FVector& second, UStaticMesh& cylinder) const;
	};

	FVector FSnowGlobeMeshCollector::ToGlobe(const FVector& position) const
	{
		return WorldToGlobe.TransformPosition(position);
	}

	FTransform FSnowGlobeMeshCollector::ToGlobe(const FTransform& transform) const
	{
		return SnowGlobeScene::TransformMesh(transform, WorldToGlobe);
	}

	bool FSnowGlobeMeshCollector::BoundsFit(const FBoxSphereBounds& bounds) const
	{
		return FitsInGlobe(bounds.GetBox(), WorldToGlobe, Radius);
	}

	void FSnowGlobeMeshCollector::AddMesh(const UStaticMeshComponent& mesh, const FTransform& worldTransform, TConstArrayView<float> instanceData, bool fromBuildableInstance, UMaterialInterface* materialOverride) const
	{
		UStaticMesh* staticMesh = mesh.GetStaticMesh();
		if (!staticMesh || worldTransform.GetScale3D().IsNearlyZero())
		{
			return;
		}

		FTransform localTransform = ToGlobe(worldTransform);
		const USplineMeshComponent* spline = Cast<USplineMeshComponent>(&mesh);
		ESnowGlobeMeshClip clip = ESnowGlobeMeshClip::None;
		if (spline)
		{
			if (!BoundsFit(spline->Bounds))
			{
				return;
			}
		}
		else if (!FitsInGlobe(staticMesh->GetBoundingBox(), localTransform, Radius))
		{
			const FBox meshBounds = staticMesh->GetBoundingBox();
			if (SnowGlobeScene::IsSpaceElevatorTowerMesh(*staticMesh))
			{
				if (!SnowGlobeScene::FitSpaceElevatorTowerMesh(meshBounds, Radius, localTransform))
				{
					return;
				}
			}
			else
			{
				if (meshBounds.TransformBy(localTransform).ComputeSquaredDistanceToPoint(FVector::ZeroVector) >= FMath::Square(Radius))
				{
					return;
				}

				if (fromBuildableInstance || Cast<AFGBuildable>(mesh.GetOwner()))
				{
					clip = ESnowGlobeMeshClip::Building;
				}
				else if (SnowGlobeScene::IsRockMesh(*staticMesh) || SnowGlobeScene::IsWaterSurface(*staticMesh))
				{
					clip = ESnowGlobeMeshClip::Scenery;
				}
				else
				{
					return;
				}
			}
		}

		FSnowGlobeMeshPiece& piece = Pieces.AddDefaulted_GetRef();
		piece.Transform = localTransform;
		piece.Clip = clip;
		piece.Style.Mesh = staticMesh;
		ReadMeshSettings(mesh, piece.Style);

		if (materialOverride && !piece.Style.Materials.IsEmpty())
		{
			piece.Style.Materials[0] = materialOverride;
		}

		piece.Style.InstanceDataCount = instanceData.Num();
		piece.InstanceData.Append(instanceData.GetData(), instanceData.Num());

		if (spline)
		{
			piece.Spline = spline;
			const uint32 curve = HashCombine(GetTypeHash(spline->GetStartPosition()), GetTypeHash(spline->GetEndPosition()));
			piece.SplineShape = HashCombine(curve, HashCombine(GetTypeHash(spline->GetStartTangent()), GetTypeHash(spline->GetEndTangent())));
		}
	}

	bool FSnowGlobeMeshCollector::AddFurnaceTop(UStaticMeshComponent& mesh) const
	{
		const UFGVertexAnimatedMeshComponent* animated = Cast<UFGVertexAnimatedMeshComponent>(&mesh);
		UStaticMesh* asset = mesh.GetStaticMesh();
		if (!animated || !asset)
		{
			return false;
		}

		const TCHAR* idleMaterialPath = GetFurnaceTopMaterialPath(*asset);
		if (!idleMaterialPath)
		{
			return false;
		}

		if (!mesh.IsRegistered() || mesh.IsEditorOnly() || mesh.bOnlyOwnerSee)
		{
			return true;
		}

		const TArray<float> data = ReadFactoryInstanceData(*animated);
		UMaterialInterface* idle = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(idleMaterialPath)).LoadSynchronous();
		AddMesh(mesh, mesh.GetComponentTransform(), data, false, idle);
		return true;
	}

	void FSnowGlobeMeshCollector::AddComponent(UStaticMeshComponent& mesh) const
	{
		UStaticMesh* asset = mesh.GetStaticMesh();
		if (asset && mesh.IsRegistered() && !mesh.IsEditorOnly() && mesh.GetOwner() &&
			mesh.GetOwner()->IsA<AFGBuildableSpaceElevator>() && SnowGlobeScene::IsSpaceElevatorTowerMesh(*asset))
		{
			if (IsMiniatureSourceVisible(mesh) || SnowGlobeScene::IsSpaceElevatorTetherMesh(*asset))
			{
				AddMesh(mesh, mesh.GetComponentTransform());
			}
			return;
		}

		if (const UFGColoredInstanceMeshProxy* proxy = Cast<UFGColoredInstanceMeshProxy>(&mesh))
		{
			const bool instanced = proxy->mInstanceHandle.IsInstanced();
			const bool canInstance = !proxy->mBlockInstancing && !proxy->IsA<UFGVertexAnimatedMeshComponent>();
			if (IsAuthoredFactoryProxy(*proxy) || (IsMiniatureSourceVisible(mesh) && (instanced || canInstance || mesh.IsRenderStateCreated())))
			{
				const TArray<float> data = ReadFactoryInstanceData(*proxy);
				AddMesh(mesh, mesh.GetComponentTransform(), data);
			}
			return;
		}

		if (!IsMiniatureSourceVisible(mesh) || mesh.Bounds.GetBox().ComputeSquaredDistanceToPoint(Aim) > FMath::Square(SourceRadius))
		{
			return;
		}

		const UInstancedStaticMeshComponent* instances = Cast<UInstancedStaticMeshComponent>(&mesh);
		if (!instances)
		{
			if (mesh.IsRenderStateCreated())
			{
				AddMesh(mesh, mesh.GetComponentTransform());
			}
			return;
		}

		for (int32 index : instances->GetInstancesOverlappingSphere(Aim, SourceRadius))
		{
			FTransform transform;
			if (!instances->GetInstanceTransform(index, transform, true))
			{
				continue;
			}
			AddMesh(mesh, transform, GetMiniatureInstanceData(*instances, index));
		}
	}

	void FSnowGlobeMeshCollector::AddSkeletalParts(const AActor& buildable, TConstArrayView<UMeshComponent*> meshes) const
	{
		for (const UMeshComponent* mesh : meshes)
		{
			const USkeletalMeshComponent* component = Cast<USkeletalMeshComponent>(mesh);
			if (!component)
			{
				continue;
			}

			USkeletalMesh* asset = component->GetSkeletalMeshAsset();
			if (!asset || !component->IsRegistered() || component->IsEditorOnly() || component->bOnlyOwnerSee)
			{
				continue;
			}

			const FName package = asset->GetOutermost()->GetFName();
			const bool elevatorArm = package == ElevatorArmMesh && buildable.IsA<AFGBuildableSpaceElevator>();
			const bool hubShuttle = package == HubShuttleMesh && buildable.IsA<AFGBuildableTradingPost>();
			if (!elevatorArm && !hubShuttle && package != QuantumEncoderMesh && package != ResourceSinkDetailMesh)
			{
				continue;
			}

			if (hubShuttle)
			{
				AFGSchematicManager* schematics = AFGSchematicManager::Get(buildable.GetWorld());
				if (!component->GetVisibleFlag() || component->bHiddenInGame ||
					(schematics && schematics->GetTimeUntilShipReturn() > 0.0f))
				{
					continue;
				}
			}

			FTransform transform = ToGlobe(component->GetComponentTransform());
			if (!FitSkeletalMeshAroundItsPivot(asset->GetImportedBounds().GetBox(), Radius, transform))
			{
				continue;
			}

			FSnowGlobeMeshPiece& piece = Pieces.AddDefaulted_GetRef();
			piece.SkeletalMesh = asset;
			piece.UseSafeSkeletalMaterials = elevatorArm;
			piece.SkipSkeletalSnowCover = package == ResourceSinkDetailMesh;
			piece.Transform = transform;
			ReadMeshSettings(*component, piece.Style);
		}
	}

	bool FSnowGlobeMeshCollector::AddStaticFactoryBody(const FSnowGlobeFactoryBody& body) const
	{
		if (!body.Mesh)
		{
			return false;
		}

		const FTransform transform = ToGlobe(body.Source->GetComponentTransform());
		const FBox localBounds = body.Mesh->GetBoundingBox();

		if (localBounds.TransformBy(transform).ComputeSquaredDistanceToPoint(FVector::ZeroVector) >= FMath::Square(Radius))
		{
			return false;
		}

		FSnowGlobeMeshPiece& piece = Pieces.AddDefaulted_GetRef();
		piece.Transform = transform;
		piece.Style.Mesh = body.Mesh;

		if (!FitsInGlobe(localBounds, transform, Radius))
		{
			piece.Clip = ESnowGlobeMeshClip::Building;
		}

		const UStaticMeshComponent* sourceMesh = Cast<UStaticMeshComponent>(body.Source);
		if (sourceMesh && sourceMesh->GetStaticMesh() == body.Mesh)
		{
			ReadMeshSettings(*sourceMesh, piece.Style);
			if (const UFGColoredInstanceMeshProxy* proxy = Cast<UFGColoredInstanceMeshProxy>(sourceMesh))
			{
				piece.InstanceData = proxy->mInstanceHandle.GetCustomData();
			}
		}
		else
		{
			piece.Style.PrimitiveData = body.Source->GetCustomPrimitiveData().Data;
			for (const FStaticMaterial& material : body.Mesh->GetStaticMaterials())
			{
				piece.Style.Materials.Add(material.MaterialInterface);
			}
		}

		if (piece.InstanceData.IsEmpty() && SnowGlobeScene::IsSmelterOrFoundryBody(*body.Mesh))
		{
			if (const AFGBuildable* factory = Cast<AFGBuildable>(body.Source->GetOwner()))
			{
				piece.InstanceData = factory->GetCustomizationData_Native().Data;
			}
		}
		else if (piece.InstanceData.IsEmpty())
		{
			if (const UFGColoredInstanceMeshProxy* animatedProxy = Cast<UFGColoredInstanceMeshProxy>(body.Animation))
			{
				piece.InstanceData = animatedProxy->mInstanceHandle.GetCustomData();
			}
		}

		piece.Style.InstanceDataCount = piece.InstanceData.Num();

		return true;
	}

	void FSnowGlobeMeshCollector::AddSplineSegment(const USplineComponent& spline, const FSnowGlobeMeshStyle& style, const FTransform& transform, float start, float end) const
	{
		const float length = end - start;
		if (length <= UE_KINDA_SMALL_NUMBER)
		{
			return;
		}

		FSnowGlobeSplineSegment segment;
		segment.StartPosition = spline.GetLocationAtDistanceAlongSpline(start, ESplineCoordinateSpace::Local);
		segment.EndPosition = spline.GetLocationAtDistanceAlongSpline(end, ESplineCoordinateSpace::Local);
		segment.StartTangent = spline.GetDirectionAtDistanceAlongSpline(start, ESplineCoordinateSpace::Local) * length;
		segment.EndTangent = spline.GetDirectionAtDistanceAlongSpline(end, ESplineCoordinateSpace::Local) * length;

		FSnowGlobeMeshPiece& piece = Pieces.AddDefaulted_GetRef();
		piece.Style = style;
		piece.Transform = transform;
		piece.SplineSegment = segment;
	}

	UStaticMesh* FSnowGlobeMeshCollector::AddBuildableSpline(AFGBuildable& buildable) const
	{
		const IFGSplineBuildableInterface* source = Cast<IFGSplineBuildableInterface>(&buildable);
		if (!source)
		{
			return nullptr;
		}

		const USplineComponent* spline = source->GetSplineComponent();
		UStaticMesh* mesh = source->GetSplineMesh();
		const float meshLength = source->GetMeshLength();

		if (!spline || !mesh || meshLength <= UE_KINDA_SMALL_NUMBER || spline->GetSplineLength() <= UE_KINDA_SMALL_NUMBER)
		{
			return nullptr;
		}

		FSnowGlobeMeshStyle style;
		style.Mesh = mesh;
		style.PrimitiveData = buildable.GetCustomizationData_Native().Data;

		for (const FStaticMaterial& material : mesh->GetStaticMaterials())
		{
			style.Materials.Add(material.MaterialInterface);
		}

		const FTransform transform = ToGlobe(spline->GetComponentTransform());
		const FBox bounds = mesh->GetBoundingBox();
		const double halfWidth = FMath::Max(FMath::Abs(bounds.Min.Y), FMath::Abs(bounds.Max.Y));
		const double halfHeight = FMath::Max(FMath::Abs(bounds.Min.Z), FMath::Abs(bounds.Max.Z));
		const double edgeInset = FVector2D(halfWidth, halfHeight).Size() * transform.GetScale3D().GetAbsMax();
		const double visibleRadius = Radius - edgeInset;
		if (visibleRadius <= 0.0)
		{
			return mesh;
		}

		const double radiusSquared = FMath::Square(visibleRadius);
		const auto isInside = [spline, &transform, radiusSquared](float distance)
		{
			const FVector position = spline->GetLocationAtDistanceAlongSpline(distance, ESplineCoordinateSpace::Local);
			return transform.TransformPosition(position).SizeSquared() <= radiusSquared;
		};

		const float fullLength = spline->GetSplineLength();
		const int32 segmentCount = FMath::Max(1, FMath::RoundToInt(fullLength / meshLength));
		const float segmentLength = fullLength / segmentCount;
		constexpr int32 samplesPerSegment = 8;
		bool wasInside = isInside(0.0f);

		for (int32 index = 0; index < segmentCount; ++index)
		{
			const float start = index * segmentLength;
			const float end = FMath::Min((index + 1) * segmentLength, fullLength);
			float visibleStart = start;
			float previousDistance = start;
			for (int32 sample = 1; sample <= samplesPerSegment; ++sample)
			{
				const float distance = FMath::Lerp(start, end, float(sample) / samplesPerSegment);
				const bool inside = isInside(distance);
				if (inside != wasInside)
				{
					float low = previousDistance;
					float high = distance;
					for (int32 step = 0; step < 8; ++step)
					{
						const float middle = (low + high) * 0.5f;
						if (isInside(middle) == wasInside)
						{
							low = middle;
						}
						else
						{
							high = middle;
						}
					}
					if (inside)
					{
						visibleStart = high;
					}
					else
					{
						AddSplineSegment(*spline, style, transform, visibleStart, low);
					}
				}
				wasInside = inside;
				previousDistance = distance;
			}
			if (wasInside)
			{
				AddSplineSegment(*spline, style, transform, visibleStart, end);
			}
		}
		return mesh;
	}

	void FSnowGlobeMeshCollector::AddBuildable(AFGBuildable& buildable) const
	{
		const UStaticMesh* splineMesh = AddBuildableSpline(buildable);
		TInlineComponentArray<UMeshComponent*> meshes(&buildable);
		TInlineComponentArray<UStaticMeshComponent*> staticMeshes;
		for (UMeshComponent* mesh : meshes)
		{
			if (UStaticMeshComponent* staticMesh = Cast<UStaticMeshComponent>(mesh))
			{
				staticMeshes.Add(staticMesh);
			}
		}

		AddSkeletalParts(buildable, meshes);
		const FSnowGlobeFactoryBody body = FindStaticFactoryBody(meshes, staticMeshes);
		const FSnowGlobeFactoryBody* copiedBody = nullptr;
		if (AddStaticFactoryBody(body))
		{
			copiedBody = &body;
		}

		for (UStaticMeshComponent* mesh : staticMeshes)
		{
			if (splineMesh && mesh->GetStaticMesh() == splineMesh)
			{
				continue;
			}
			if (AddFurnaceTop(*mesh))
			{
				continue;
			}
			if (copiedBody && (mesh == body.Source || mesh == body.Animation))
			{
				continue;
			}
			AddComponent(*mesh);
		}

		AddHandles(buildable.GetLightweightInstanceHandles().HandleArray, copiedBody, splineMesh);
		AddHandles(buildable.GetDynamicLightweightInstanceHandles().HandleArray, copiedBody, splineMesh);
	}

	void FSnowGlobeMeshCollector::AddHandles(TConstArrayView<FInstanceHandlePtr> handles, const FSnowGlobeFactoryBody* copiedBody, const UStaticMesh* splineMesh) const
	{
		for (const FInstanceHandlePtr& handle : handles)
		{
			if (handle)
			{
				const UInstancedStaticMeshComponent* component = handle->GetInstanceComponent();
				if (splineMesh && component && component->GetStaticMesh() == splineMesh)
				{
					continue;
				}
				AddHandle(*handle, copiedBody);
			}
		}
	}

	void FSnowGlobeMeshCollector::AddLightweightBuildable(const FRuntimeBuildableInstanceData& data, double radiusSquared) const
	{
		if (!data.IsValid())
		{
			return;
		}

		const FBox& bounds = data.BoundingBox;
		const double maxLocalCoordinate = FMath::Max(bounds.Min.GetAbsMax(), bounds.Max.GetAbsMax());
		const double reach = maxLocalCoordinate * data.Transform.GetScale3D().GetAbsMax() * 2.0;

		if ((data.Transform.GetLocation() - Aim).GetAbsMax() > SourceRadius + reach)
		{
			return;
		}

		if (bounds.TransformBy(data.Transform).ComputeSquaredDistanceToPoint(Aim) > radiusSquared)
		{
			return;
		}

		for (const FInstanceOwnerHandlePtr& handle : data.Handles)
		{
			if (handle)
			{
				AddHandle(*handle);
			}
		}
	}

	void FSnowGlobeMeshCollector::AddHandle(const FInstanceHandle& handle, const FSnowGlobeFactoryBody* copiedBody) const
	{
		const UInstancedStaticMeshComponent* mesh = handle.GetInstanceComponent();
		if (handle.IsInstanced() && mesh && IsMiniatureSourceVisible(*mesh))
		{
			const UStaticMesh* asset = mesh->GetStaticMesh();
			if (copiedBody && (asset == copiedBody->Mesh || asset == GetAnimationAsset(*copiedBody->Animation)))
			{
				return;
			}

			TConstArrayView<float> customData = GetMiniatureInstanceData(*mesh, static_cast<int32>(handle.GetHandleID()));
			if (customData.IsEmpty())
			{
				customData = handle.GetCustomData();
			}

			AddMesh(*mesh, handle.GetWorldTransform(), customData, true);
		}
	}

	void FSnowGlobeMeshCollector::AddWireSegment(const FVector& first, const FVector& second, UStaticMesh& cylinder) const
	{
		const FVector delta = second - first;
		const double length = delta.Size();
		if (length <= UE_KINDA_SMALL_NUMBER)
		{
			return;
		}

		const FVector axis = delta / length;
		const double along = FVector::DotProduct(first, axis);
		const double inside = FMath::Square(Radius - WireRadius) - (first - axis * along).SizeSquared();
		if (inside <= 0.0)
		{
			return;
		}

		const double reach = FMath::Sqrt(inside);
		const double start = FMath::Max(0.0, -along - reach);
		const double end = FMath::Min(length, -along + reach);
		if (end <= start)
		{
			return;
		}

		const FVector center = first + axis * ((start + end) * 0.5);
		const FVector size = cylinder.GetBoundingBox().GetSize();
		FSnowGlobeMeshPiece& piece = Pieces.AddDefaulted_GetRef();
		piece.Style.Mesh = &cylinder;
		piece.Transform = FTransform(FRotationMatrix::MakeFromZ(axis).ToQuat(), center,	FVector(2 * WireRadius / size.X, 2 * WireRadius / size.Y, (end - start) / size.Z));
	}

	void FSnowGlobeMeshCollector::AddWire(const AFGBuildableWire& wire, UStaticMesh& cylinder) const
	{
		const FVector first = ToGlobe(wire.GetConnectionLocation(0));
		const FVector last = ToGlobe(wire.GetConnectionLocation(1));
		const double span = FVector::Distance(first, last);
		const double sag = span * 0.08;
		const int32 segments = FMath::Clamp(FMath::CeilToInt(span), 8, 64);
		FVector previous = first;

		for (int32 index = 1; index <= segments; ++index)
		{
			const double fraction = double(index) / segments;
			FVector next = FMath::Lerp(first, last, fraction);
			next.Z -= sag * 4.0 * fraction * (1.0 - fraction);
			AddWireSegment(previous, next, cylinder);
			previous = next;
		}
	}
}

void USnowGlobeMiniatureComponent::CollectMiniatureMeshes()
{
	UWorld* world = GetWorld();
	FSnowGlobeMeshCollector collector{feedAim, worldToGlobe, sourceRadius, GetMiniatureRadius(), pendingPieces};
	const double radiusSquared = FMath::Square(sourceRadius);

	TArray<AFGBuildable*> buildables;
	if (const AFGBuildableSubsystem* subsystem = AFGBuildableSubsystem::Get(world))
	{
		const FVector extent(sourceRadius + 800.0);
		subsystem->GetCollidingBuildablesInBoundingBox(buildables, FBox(feedAim - extent, feedAim + extent));
		for (TActorIterator<AFGBuildableSpaceElevator> elevator(world); elevator; ++elevator)
		{
			buildables.AddUnique(*elevator);
		}
	}
	else
	{
		for (TActorIterator<AFGBuildable> actor(world); actor; ++actor)
		{
			buildables.Add(*actor);
		}
	}

	buildables.Sort([](const AFGBuildable& first, const AFGBuildable& second)
	{
		return first.GetUniqueID() < second.GetUniqueID();
	});

	if (wireSegmentMesh)
	{
		for (TActorIterator<AFGBuildableWire> actor(world); actor; ++actor)
		{
			const AFGBuildableWire& wire = **actor;
			if (!wire.GetIsDismantled() && !wire.IsHidden() && !wire.GetIsLightweightTemporary())
			{
				collector.AddWire(wire, *wireSegmentMesh);
			}
		}
	}

	for (AFGBuildable* buildable : buildables)
	{
		if (buildable->GetIsDismantled() || buildable->IsHidden() || buildable->IsPlayingBuildEffect() || buildable->GetIsLightweightTemporary() ||
			buildable->IsA<ASnowGlobeDisplay>() || buildable->IsA<ASnowGlobeMarker>())
		{
			continue;
		}

		if (wireSegmentMesh && buildable->IsA<AFGBuildableWire>())
		{
			continue;
		}

		collector.AddBuildable(*buildable);
	}

	if (const AFGLightweightBuildableSubsystem* lightweight = AFGLightweightBuildableSubsystem::Get(world))
	{
		for (const auto& group : lightweight->GetAllLightweightBuildableInstances())
		{
			for (const FRuntimeBuildableInstanceData& data : group.Value)
			{
				collector.AddLightweightBuildable(data, radiusSquared);
			}
		}
	}

	const double now = world->GetTimeSeconds();
	if (now >= nextSceneryScan)
	{
		nextSceneryScan = now + 10.0;
		scenerySources.Reset();
		for (TObjectIterator<UStaticMeshComponent> mesh; mesh; ++mesh)
		{
			if (!mesh->IsRegistered() || mesh->Bounds.GetBox().ComputeSquaredDistanceToPoint(feedAim) > radiusSquared ||
				mesh->GetWorld() != world)
			{
				continue;
			}

			const AActor* owner = mesh->GetOwner();
			if (owner && !owner->IsA<AFGBuildable>() && !owner->ActorHasTag(SnowGlobeScene::MiniatureRendererTag) &&
				SnowGlobeScene::IsSceneryMesh(**mesh))
			{
				scenerySources.Add(*mesh);
			}
		}
	}

	for (const TWeakObjectPtr<UStaticMeshComponent>& sourceMesh : scenerySources)
	{
		if (UStaticMeshComponent* mesh = sourceMesh.Get())
		{
			const AActor* owner = mesh->GetOwner();
			if (owner && !owner->IsHidden())
			{
				collector.AddComponent(*mesh);
			}
		}
	}
}
