// Build and swap in miniature meshes in batches and apply snow cover

#include "SnowGlobeMiniatureComponent.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PoseableMeshComponent.h"
#include "Components/SplineMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "HAL/PlatformTime.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Materials/Material.h"
#include "MaterialShared.h"
#include "ProceduralMeshComponent.h"
#include "SnowGlobeScene.h"

namespace
{
	constexpr double MeshScanInterval = 2.0;
	constexpr int32 MaxMeshesPerUpdate = 256;
	constexpr int32 MeshesBetweenTimeChecks = 8;
	constexpr double MeshBuildBudget = 0.0015;
	constexpr int32 TrimAttemptsPerUpdate = 4;
	constexpr float SnowDrawDistance = 2000.0f;
	const FName DisableNaniteTag(TEXT("SnowGlobeDisableNaniteForWPO"));

	void PrepareMiniatureMesh(const FSnowGlobeMeshStyle& style, UMeshComponent& mesh)
	{
		mesh.SetCustomPrimitiveDataFloatArray(0, style.PrimitiveData);
		mesh.SetCollisionEnabled(ECollisionEnabled::NoCollision);
		mesh.SetGenerateOverlapEvents(false);
		mesh.SetCanEverAffectNavigation(false);
		mesh.SetCastShadow(false);
		mesh.SetReceivesDecals(false);
		mesh.SetVisibility(false);
		mesh.SetMobility(EComponentMobility::Movable);
	}

	void CopyMeshSettings(const FSnowGlobeMeshStyle& style, UStaticMeshComponent& mesh)
	{
		PrepareMiniatureMesh(style, mesh);
		if (SnowGlobeScene::UseDetailedFactoryMesh(*mesh.GetStaticMesh()))
		{
			mesh.SetForcedLodModel(1);
		}
		mesh.SetEvaluateWorldPositionOffset(false);
		for (int32 slot = 0; slot < style.Materials.Num(); ++slot)
		{
			UMaterialInterface* material = style.Materials[slot].Get();
			mesh.SetMaterial(slot, material);
			if (material && material->ShouldAlwaysEvaluateWorldPositionOffset())
			{
				mesh.ComponentTags.AddUnique(DisableNaniteTag);
				mesh.SetForceDisableNanite(true);
			}
		}
	}

	bool CanUseArmMaterial(UMaterialInterface* material, ERHIFeatureLevel::Type featureLevel)
	{
		if (!material || material->ShouldAlwaysEvaluateWorldPositionOffset())
		{
			return false;
		}
		const FMaterialResource* resource = material->GetMaterialResource(featureLevel);
		return resource && !resource->MaterialUsesWorldPositionOffset_GameThread();
	}
}

// Tree lights weren't working correctly
bool FSnowGlobeMeshStyle::HasFicsmasStringLights() const
{
	static const FName lightMaterialPackage(TEXT("/Game/FactoryGame/Events/Christmas/Art/PowerLineLights/Material/MI_LightLine_Tree"));
	for (const TWeakObjectPtr<UMaterialInterface>& material : Materials)
	{
		if (material.IsValid() && material->GetOutermost()->GetFName() == lightMaterialPackage)
		{
			return true;
		}
	}
	return false;
}

bool FSnowGlobeMeshStyle::operator==(const FSnowGlobeMeshStyle& other) const
{
	return Mesh == other.Mesh && Materials == other.Materials && PrimitiveData == other.PrimitiveData &&
		InstanceDataCount == other.InstanceDataCount;
}

uint32 GetTypeHash(const FSnowGlobeMeshStyle& style)
{
	uint32 hash = GetTypeHash(style.Mesh);
	for (const TWeakObjectPtr<UMaterialInterface>& material : style.Materials)
	{
		hash = HashCombine(hash, GetTypeHash(material));
	}
	return hash;
}

bool FSnowGlobeSplineSegment::operator==(const FSnowGlobeSplineSegment& other) const = default;

bool FSnowGlobeMeshPiece::operator==(const FSnowGlobeMeshPiece& other) const
{
	return Style == other.Style && Transform.Equals(other.Transform) && InstanceData == other.InstanceData &&
		Spline == other.Spline && SplineSegment == other.SplineSegment && SkeletalMesh == other.SkeletalMesh &&
		UseSafeSkeletalMaterials == other.UseSafeSkeletalMaterials && SkipSkeletalSnowCover == other.SkipSkeletalSnowCover &&
		SplineShape == other.SplineShape && Clip == other.Clip;
}

void USnowGlobeMiniatureComponent::UpdateMiniatureMeshes()
{
	UWorld* world = GetWorld();
	if (!miniatureMeshRoot || feedWidth <= 0.0f)
	{
		return;
	}

	const double now = world->GetTimeSeconds();
	if (pendingPieces.IsEmpty() && now >= nextMeshScan)
	{
		nextMeshScan = now + MeshScanInterval;
		CollectMiniatureMeshes();

		if (pendingPieces == currentPieces)
		{
			pendingPieces.Reset();
			return;
		}
	}
	else if (pendingPieces.IsEmpty())
	{
		return;
	}

	const int32 start = nextMeshPiece;
	const int32 end = FMath::Min(start + MaxMeshesPerUpdate, pendingPieces.Num());
	const double finishBy = FPlatformTime::Seconds() + MeshBuildBudget;
	for (; nextMeshPiece < end; ++nextMeshPiece)
	{
		const int32 built = nextMeshPiece - start;
		if (built > 0 && built % MeshesBetweenTimeChecks == 0 && FPlatformTime::Seconds() >= finishBy)
		{
			break;
		}
		const FSnowGlobeMeshPiece& piece = pendingPieces[nextMeshPiece];
		if (piece.Clip != ESnowGlobeMeshClip::None)
		{
			pendingTrimmedPieces.Add(nextMeshPiece);
			continue;
		}
		AddMiniatureMesh(piece);
	}

	// Clip at one mesh per update to limit stuttering
	const int32 attempts = FMath::Min(TrimAttemptsPerUpdate, pendingTrimmedPieces.Num());
	for (int32 attempt = 0; attempt < attempts; ++attempt)
	{
		if (nextTrimmedPiece >= pendingTrimmedPieces.Num())
		{
			nextTrimmedPiece = 0;
		}
		const FSnowGlobeMeshPiece& piece = pendingPieces[pendingTrimmedPieces[nextTrimmedPiece]];
		if (AddMiniatureMesh(piece))
		{
			pendingTrimmedPieces.RemoveAtSwap(nextTrimmedPiece, 1, EAllowShrinking::No);
			break;
		}
		++nextTrimmedPiece;
	}

	if (miniatureMeshes.IsEmpty())
	{
		ShowPendingMiniatureMeshes();
	}
	if (nextMeshPiece == pendingPieces.Num() && pendingTrimmedPieces.IsEmpty())
	{
		FinishMiniatureMeshes();
	}
}

bool USnowGlobeMiniatureComponent::AddMiniatureMesh(const FSnowGlobeMeshPiece& piece)
{
	if (USkeletalMesh* asset = piece.SkeletalMesh.Get())
	{
		AddSkeletalMesh(piece, *asset);
		return true;
	}
	if (!piece.Style.Mesh.IsValid() || piece.Spline.IsStale())
	{
		return true;
	}
	if (piece.Clip == ESnowGlobeMeshClip::Building)
	{
		return AddTrimmedBuilding(piece);
	}
	if (piece.Clip == ESnowGlobeMeshClip::Scenery)
	{
		return AddTrimmedScenery(piece);
	}
	const USplineMeshComponent* sourceSpline = piece.Spline.Get();
	if (sourceSpline || piece.SplineSegment.IsSet())
	{
		USplineMeshComponent* mesh = NewObject<USplineMeshComponent>(renderActor, NAME_None, RF_Transient);
		mesh->SetupAttachment(miniatureMeshRoot);
		mesh->SetRelativeTransform(piece.Transform);
		mesh->SetStaticMesh(piece.Style.Mesh.Get());
		CopyMeshSettings(piece.Style, *mesh);
		mesh->SetForcedLodModel(1);
		if (sourceSpline)
		{
			mesh->SplineParams = sourceSpline->SplineParams;
			mesh->SetForwardAxis(sourceSpline->GetForwardAxis(), false);
			mesh->SetSplineUpDir(sourceSpline->GetSplineUpDir(), false);
			mesh->SetBoundaryMin(sourceSpline->GetBoundaryMin(), false);
			mesh->SetBoundaryMax(sourceSpline->GetBoundaryMax(), false);
			mesh->bSmoothInterpRollScale = sourceSpline->bSmoothInterpRollScale;
			mesh->SetStartAndEnd(sourceSpline->GetStartPosition(), sourceSpline->GetStartTangent(),
				sourceSpline->GetEndPosition(), sourceSpline->GetEndTangent(), false);
		}
		else
		{
			const FSnowGlobeSplineSegment& segment = piece.SplineSegment.GetValue();
			mesh->SetStartAndEnd(segment.StartPosition, segment.StartTangent, segment.EndPosition, segment.EndTangent, false);
		}
		mesh->RegisterComponent();
		pendingMeshes.Add(mesh);
		return true;
	}

	if (piece.Style.HasFicsmasStringLights())
	{
		UStaticMeshComponent* lights = NewObject<UStaticMeshComponent>(renderActor, NAME_None, RF_Transient);
		lights->SetupAttachment(miniatureMeshRoot);
		lights->SetRelativeTransform(piece.Transform);
		lights->SetStaticMesh(piece.Style.Mesh.Get());
		CopyMeshSettings(piece.Style, *lights);
		lights->ComponentTags.Add(SnowGlobeScene::NoSnowCoverTag);
		pendingMeshes.Add(lights);
		return true;
	}

	TWeakObjectPtr<UInstancedStaticMeshComponent>& group = pendingMeshGroups.FindOrAdd(piece.Style);
	UInstancedStaticMeshComponent* mesh = group.Get();
	if (!mesh)
	{
		mesh = NewObject<UInstancedStaticMeshComponent>(renderActor, NAME_None, RF_Transient);
		mesh->SetupAttachment(miniatureMeshRoot);
		mesh->SetStaticMesh(piece.Style.Mesh.Get());
		CopyMeshSettings(piece.Style, *mesh);
		mesh->SetNumCustomDataFloats(piece.Style.InstanceDataCount);
		if (SnowGlobeScene::IsWaterSurface(*piece.Style.Mesh.Get()))
		{
			mesh->ComponentTags.Add(SnowGlobeScene::NoSnowCoverTag);
		}
		group = mesh;
		pendingMeshes.Add(mesh);
	}
	const int32 index = mesh->AddInstance(piece.Transform);
	if (UInstancedStaticMeshComponent* snow = naniteSnowOverlays.FindRef(mesh))
	{
		snow->AddInstance(piece.Transform);
	}
	if (!piece.InstanceData.IsEmpty())
	{
		mesh->SetCustomData(index, piece.InstanceData, mesh->IsRegistered());
	}
	return true;
}

void USnowGlobeMiniatureComponent::AddSkeletalMesh(const FSnowGlobeMeshPiece& piece, USkeletalMesh& asset)
{
	UPoseableMeshComponent* mesh = NewObject<UPoseableMeshComponent>(renderActor, NAME_None, RF_Transient);
	mesh->SetupAttachment(miniatureMeshRoot);
	mesh->SetRelativeTransform(piece.Transform);
	mesh->SetSkinnedAssetAndUpdate(&asset);
	mesh->bComponentUseFixedSkelBounds = true;
	mesh->SetForcedLOD(1);
	PrepareMiniatureMesh(piece.Style, *mesh);
	if (piece.SkipSkeletalSnowCover)
	{
		mesh->ComponentTags.Add(SnowGlobeScene::NoSnowCoverTag);
	}

	const ERHIFeatureLevel::Type featureLevel = GetWorld()->GetFeatureLevel();
	const TArray<FSkeletalMaterial>& materials = asset.GetMaterials();
	for (int32 slot = 0; slot < materials.Num(); ++slot)
	{
		UMaterialInterface* material = nullptr;
		if (piece.Style.Materials.IsValidIndex(slot))
		{
			material = piece.Style.Materials[slot].Get();
		}
		if (!material || (piece.UseSafeSkeletalMaterials && !CanUseArmMaterial(material, featureLevel)))
		{
			material = materials[slot].MaterialInterface;
		}
		if (piece.UseSafeSkeletalMaterials && !CanUseArmMaterial(material, featureLevel))
		{
			material = UMaterial::GetDefaultMaterial(MD_Surface);
		}
		mesh->SetMaterial(slot, material);
	}
	pendingMeshes.Add(mesh);
}

void USnowGlobeMiniatureComponent::ShowPendingMiniatureMeshes()
{
	for (; nextVisiblePendingMesh < pendingMeshes.Num(); ++nextVisiblePendingMesh)
	{
		UPrimitiveComponent* mesh = pendingMeshes[nextVisiblePendingMesh];
		UpdateMeshSnowCover(*mesh);
		mesh->SetVisibility(true);
		if (!mesh->IsRegistered())
		{
			mesh->RegisterComponent();
		}
	}
}

void USnowGlobeMiniatureComponent::FinishMiniatureMeshes()
{
	DestroyMiniatureMeshes(miniatureMeshes);
	ShowPendingMiniatureMeshes();
	miniatureMeshes = MoveTemp(pendingMeshes);
	currentPieces = MoveTemp(pendingPieces);
	ResetPendingMeshBuild();
}

void USnowGlobeMiniatureComponent::ResetPendingMeshBuild()
{
	pendingPieces.Reset();
	pendingMeshGroups.Reset();
	pendingTrimmedPieces.Reset();
	nextMeshPiece = 0;
	nextTrimmedPiece = 0;
	nextVisiblePendingMesh = 0;
}

void USnowGlobeMiniatureComponent::ClearMiniatureMeshes()
{
	DestroyMiniatureMeshes(pendingMeshes);
	DestroyMiniatureMeshes(miniatureMeshes);
	ResetPendingMeshBuild();
	currentPieces.Reset();
	nextMeshScan = 0.0;
	nextSceneryScan = 0.0;
	scenerySources.Reset();
}

void USnowGlobeMiniatureComponent::DestroyMiniatureMeshes(TArray<TObjectPtr<UPrimitiveComponent>>& meshes)
{
	for (UPrimitiveComponent* mesh : meshes)
	{
		RemoveNaniteSnowCover(*mesh);
		mesh->DestroyComponent();
	}
	meshes.Reset();
}

void USnowGlobeMiniatureComponent::UpdateMeshSnowCover(UPrimitiveComponent& mesh)
{
	const bool covered = snowCoverEnabled && !mesh.ComponentHasTag(SnowGlobeScene::NoSnowCoverTag);
	if (UProceduralMeshComponent* ground = Cast<UProceduralMeshComponent>(&mesh))
	{
		UMaterialInterface* material = terrainMaterial;
		if (covered && snowyTerrainMaterial)
		{
			material = snowyTerrainMaterial;
		}
		ground->SetMaterial(0, material);
		return;
	}

	UMeshComponent* model = Cast<UMeshComponent>(&mesh);
	if (!model)
	{
		return;
	}
	const bool showOverlay = covered && snowOverlayMaterial;
	if (UInstancedStaticMeshComponent* instances = Cast<UInstancedStaticMeshComponent>(model))
	{
		const UStaticMesh* asset = instances->GetStaticMesh();
		if (asset && asset->HasValidNaniteData() && !instances->IsForceDisableNanite())
		{
			UpdateNaniteSnowCover(*instances, showOverlay);
			return;
		}
	}
	if (UStaticMeshComponent* staticModel = Cast<UStaticMeshComponent>(model))
	{
		const UStaticMesh* asset = staticModel->GetStaticMesh();
		if (asset && asset->HasValidNaniteData())
		{
			staticModel->SetForceDisableNanite(showOverlay || staticModel->ComponentHasTag(DisableNaniteTag));
		}
	}
	if (showOverlay)
	{
		model->SetOverlayMaterial(snowOverlayMaterial);
		model->SetOverlayMaterialMaxDrawDistance(SnowDrawDistance);
		model->SetTranslucentSortPriority(-1);
	}
	else
	{
		model->SetOverlayMaterial(nullptr);
		model->SetTranslucentSortPriority(0);
	}
}

void USnowGlobeMiniatureComponent::UpdateNaniteSnowCover(UInstancedStaticMeshComponent& mesh, bool enabled)
{
	if (!enabled)
	{
		RemoveNaniteSnowCover(mesh);
		return;
	}
	if (naniteSnowOverlays.Contains(&mesh))
	{
		return;
	}

	UInstancedStaticMeshComponent* snow = NewObject<UInstancedStaticMeshComponent>(renderActor, NAME_None, RF_Transient);
	snow->SetupAttachment(miniatureMeshRoot);
	snow->SetRelativeTransform(mesh.GetRelativeTransform());
	snow->SetMobility(EComponentMobility::Movable);
	snow->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	snow->SetGenerateOverlapEvents(false);
	snow->SetCanEverAffectNavigation(false);
	snow->SetCastShadow(false);
	snow->SetReceivesDecals(false);
	snow->SetForceDisableNanite(true);
	snow->SetStaticMesh(mesh.GetStaticMesh());
	snow->SetForcedLodModel(mesh.GetForcedLodModel());
	snow->SetCullDistance(SnowDrawDistance);
	snow->SetCullDistances(1700, 2000);
	snow->SetTranslucentSortPriority(-1);
	for (int32 slot = 0; slot < snow->GetNumMaterials(); ++slot)
	{
		snow->SetMaterial(slot, snowOverlayMaterial);
	}
	for (int32 index = 0; index < mesh.GetInstanceCount(); ++index)
	{
		FTransform transform;
		if (mesh.GetInstanceTransform(index, transform))
		{
			snow->AddInstance(transform);
		}
	}
	snow->RegisterComponent();
	naniteSnowOverlays.Add(&mesh, snow);
}

void USnowGlobeMiniatureComponent::RemoveNaniteSnowCover(UPrimitiveComponent& mesh)
{
	TObjectPtr<UInstancedStaticMeshComponent> snow;
	if (naniteSnowOverlays.RemoveAndCopyValue(&mesh, snow))
	{
		snow->DestroyComponent();
	}
}

