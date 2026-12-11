// Copy visible vehicle meshes and follow their movement separately from the scenery updates

#include "SnowGlobeMiniatureComponent.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PoseableMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SplineMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "FGVehicle.h"
#include "SnowGlobeScene.h"
#include "WheeledVehicles/FGWheeledVehicleProxyActor.h"

namespace
{
	// Start tracking vehicles before they reach the glovbe
	constexpr double VehicleScanPadding = 2500.0;
	constexpr double VehicleScanInterval = 0.25;

	bool IsVisibleVehicleMesh(const UMeshComponent& mesh)
	{
		return mesh.IsRegistered() && mesh.ShouldRender() && !mesh.bHiddenInGame &&	mesh.bRenderInMainPass && !mesh.bOnlyOwnerSee && !mesh.IsEditorOnly();
	}

	const UObject* GetVehicleMeshAsset(const UMeshComponent& mesh)
	{
		if (const USkinnedMeshComponent* skinnedMesh = Cast<USkinnedMeshComponent>(&mesh))
		{
			return skinnedMesh->GetSkinnedAsset();
		}

		if (const UStaticMeshComponent* staticMesh = Cast<UStaticMeshComponent>(&mesh))
		{
			return staticMesh->GetStaticMesh();
		}

		return nullptr;
	}
}

void USnowGlobeMiniatureComponent::UpdateVehicles()
{
	if (feedWidth <= 0.0f)
	{
		return;
	}

	const double now = GetWorld()->GetTimeSeconds();
	if (now >= nextVehicleScan)
	{
		nextVehicleScan = now + VehicleScanInterval;
		ScanVehicles(sourceRadius + VehicleScanPadding);
	}

	const double radiusSquared = FMath::Square(sourceRadius);
	for (const auto& vehicle : vehicleMeshes)
	{
		bool fits = vehicle.Key.IsValid();
		if (fits)
		{
			for (const auto& mesh : vehicle.Value)
			{
				const UMeshComponent* original = mesh.Key.Get();
				if (!original || !IsVisibleVehicleMesh(*original))
				{
					continue;
				}

				const FVector farthestCorner = (original->Bounds.Origin - feedAim).GetAbs() + original->Bounds.BoxExtent;
				if (farthestCorner.SizeSquared() > radiusSquared)
				{
					fits = false;
					break;
				}
			}
		}

		for (const auto& mesh : vehicle.Value)
		{
			UMeshComponent* copy = mesh.Value.Get();
			if (!copy)
			{
				continue;
			}

			UMeshComponent* original = mesh.Key.Get();
			if (!fits || !original || !IsVisibleVehicleMesh(*original) || GetVehicleMeshAsset(*copy) != GetVehicleMeshAsset(*original))
			{
				copy->SetVisibility(false);
				continue;
			}

			copy->SetRelativeTransform(SnowGlobeScene::TransformMesh(original->GetComponentTransform(), worldToGlobe));
			if (UPoseableMeshComponent* pose = Cast<UPoseableMeshComponent>(copy))
			{
				pose->CopyPoseFromSkeletalComponent(CastChecked<USkeletalMeshComponent>(original));
			}

			copy->SetVisibility(true);
		}
	}
}

void USnowGlobeMiniatureComponent::ScanVehicles(double scanRadius)
{
	const double scanRadiusSquared = FMath::Square(scanRadius);
	TSet<TWeakObjectPtr<AActor>> nearby;
	for (TActorIterator<AFGVehicle> vehicle(GetWorld()); vehicle; ++vehicle)
	{
		if (FVector::DistSquared(vehicle->GetActorLocation(), feedAim) <= scanRadiusSquared)
		{
			nearby.Add(*vehicle);
		}
	}

	for (TActorIterator<AFGWheeledVehicleProxyActor> proxy(GetWorld()); proxy; ++proxy)
	{
		if (FVector::DistSquared(proxy->GetActorLocation(), feedAim) <= scanRadiusSquared)
		{
			nearby.Add(*proxy);
		}
	}

	for (auto vehicle = vehicleMeshes.CreateIterator(); vehicle; ++vehicle)
	{
		if (nearby.Contains(vehicle.Key()))
		{
			continue;
		}

		for (const auto& mesh : vehicle.Value())
		{
			if (UMeshComponent* copy = mesh.Value.Get())
			{
				copy->DestroyComponent();
			}
		}

		vehicle.RemoveCurrent();
	}

	for (const TWeakObjectPtr<AActor>& vehicle : nearby)
	{
		if (AActor* actor = vehicle.Get())
		{
			ScanVehicleMeshes(*actor, vehicleMeshes.FindOrAdd(vehicle));
		}
	}
}

void USnowGlobeMiniatureComponent::ScanVehicleMeshes(AActor& vehicle, FVehicleMeshes& meshes)
{
	for (auto mesh = meshes.CreateIterator(); mesh; ++mesh)
	{
		const UMeshComponent* original = mesh.Key().Get();
		UMeshComponent* copy = mesh.Value().Get();

		if (original && copy && IsVisibleVehicleMesh(*original) && GetVehicleMeshAsset(*original) == GetVehicleMeshAsset(*copy))
		{
			continue;
		}

		if (copy)
		{
			copy->DestroyComponent();
		}

		mesh.RemoveCurrent();
	}

	TInlineComponentArray<UMeshComponent*> components(&vehicle);
	for (UMeshComponent* original : components)
	{
		if (!IsVisibleVehicleMesh(*original))
		{
			continue;
		}

		UMeshComponent* copy = meshes.FindRef(original).Get();
		if (!copy)
		{
			copy = CreateVehicleMesh(*original);
			if (!copy)
			{
				continue;
			}
			meshes.Add(original, copy);
		}

		for (int32 slot = 0; slot < original->GetNumMaterials(); ++slot)
		{
			copy->SetMaterial(slot, original->GetMaterial(slot));
		}

		copy->SetCustomPrimitiveDataFloatArray(0, original->GetCustomPrimitiveData().Data);
	}
}

UMeshComponent* USnowGlobeMiniatureComponent::CreateVehicleMesh(UMeshComponent& sourceMesh)
{
	UMeshComponent* copy = nullptr;
	if (const USkeletalMeshComponent* skinned = Cast<USkeletalMeshComponent>(&sourceMesh))
	{
		if (USkeletalMesh* asset = skinned->GetSkeletalMeshAsset())
		{
			UPoseableMeshComponent* pose = NewObject<UPoseableMeshComponent>(renderActor, NAME_None, RF_Transient);
			pose->SetSkinnedAssetAndUpdate(asset);
			copy = pose;
		}
	}
	else if (const UStaticMeshComponent* staticMesh = Cast<UStaticMeshComponent>(&sourceMesh))
	{
		if (staticMesh->GetStaticMesh() && !staticMesh->IsA<UInstancedStaticMeshComponent>() && !staticMesh->IsA<USplineMeshComponent>())
		{
			UStaticMeshComponent* mesh = NewObject<UStaticMeshComponent>(renderActor, NAME_None, RF_Transient);
			mesh->SetStaticMesh(staticMesh->GetStaticMesh());
			copy = mesh;
		}
	}

	if (!copy)
	{
		return nullptr;
	}

	copy->SetupAttachment(miniatureMeshRoot);
	copy->SetMobility(EComponentMobility::Movable);
	copy->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	copy->SetGenerateOverlapEvents(false);
	copy->SetCanEverAffectNavigation(false);
	copy->SetCastShadow(false);
	copy->SetReceivesDecals(false);
	copy->SetVisibility(false);
	copy->RegisterComponent();

	return copy;
}
