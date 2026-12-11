// Manage the miniature's render actor, framing and snow fill, and update the contents of the globe

#include "SnowGlobeMiniatureComponent.h"

#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"
#include "SnowGlobeSettings.h"
#include "SnowGlobeScene.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	// How much of the miniature fills the globe before Blueprint scaling
	constexpr float MiniatureRadius = 39.5f;
}

USnowGlobeMiniatureComponent::USnowGlobeMiniatureComponent() : appliedTilt(FSnowGlobeSettings::IsometricTilt)
{
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> snowMaterial(TEXT("/SnowGlobes/Display/M_SnowGlobeFill.M_SnowGlobeFill"));
	snowFillMaterial = snowMaterial.Object;
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> groundMaterial(TEXT("/SnowGlobes/Display/M_SnowGlobeTerrain.M_SnowGlobeTerrain"));
	terrainMaterial = groundMaterial.Object;
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> snowOverlay(TEXT("/SnowGlobes/Display/M_SnowGlobeMeshSnow.M_SnowGlobeMeshSnow"));
	snowOverlayMaterial = snowOverlay.Object;
	static ConstructorHelpers::FObjectFinder<UStaticMesh> cylinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	wireSegmentMesh = cylinder.Object;
}

ESnowGlobeFeed USnowGlobeMiniatureComponent::GetSource() const
{
	return source;
}

float USnowGlobeMiniatureComponent::GetMiniatureRadius() const
{
	return MiniatureRadius;
}

bool USnowGlobeMiniatureComponent::InitializeRenderer()
{
	if (source >= ESnowGlobeFeed::Count)
	{
		return false;
	}

	if (terrainMaterial)
	{
		snowyTerrainMaterial = UMaterialInstanceDynamic::Create(terrainMaterial, this);
		snowyTerrainMaterial->SetScalarParameterValue(TEXT("SnowCover"), 0.55f);
	}

	return true;
}

bool USnowGlobeMiniatureComponent::CreateRenderActor()
{
	FActorSpawnParameters parameters;
	parameters.ObjectFlags |= RF_Transient;
	parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	renderActor = GetWorld()->SpawnActor<AActor>(AActor::StaticClass(), GetComponentTransform(), parameters);

	if (!renderActor)
	{
		return false;
	}

	// Keep miniature meshes out of the globes placement and dismantle effects.
	renderActor->Tags.Add(SnowGlobeScene::MiniatureRendererTag);
	miniatureMeshRoot = NewObject<USceneComponent>(renderActor, NAME_None, RF_Transient);
	miniatureMeshRoot->SetMobility(EComponentMobility::Movable);
	renderActor->SetRootComponent(miniatureMeshRoot);
	miniatureMeshRoot->RegisterComponent();
	return true;
}

void USnowGlobeMiniatureComponent::UpdateRenderTransform()
{
	if (!renderActor)
	{
		return;
	}

	const float pitchOffset = FSnowGlobeSettings::IsometricTilt - appliedTilt;
	const FTransform tilt(FRotator(pitchOffset, 0.0, 0.0));
	const FTransform transform = tilt * GetComponentTransform();

	if (!renderActor->GetActorTransform().Equals(transform))
	{
		renderActor->SetActorTransform(transform);
	}
}

void USnowGlobeMiniatureComponent::SetTilt(float degrees)
{
	if (degrees == appliedTilt)
	{
		return;
	}

	appliedTilt = degrees;
	UpdateRenderTransform();
}

void USnowGlobeMiniatureComponent::SetSnowCoverEnabled(bool enabled)
{
	if (snowCoverEnabled != enabled)
	{
		snowCoverEnabled = enabled;
		if (terrain)
		{
			UpdateMeshSnowCover(*terrain);
		}
		for (UPrimitiveComponent* mesh : miniatureMeshes)
		{
			UpdateMeshSnowCover(*mesh);
		}
		for (int32 index = 0; index < nextVisiblePendingMesh; ++index)
		{
			UpdateMeshSnowCover(*pendingMeshes[index]);
		}
	}
}

void USnowGlobeMiniatureComponent::SetSnowFillHeight(float height)
{
	if (snowFillHeight == height)
	{
		return;
	}

	snowFillHeight = height;
	UpdateSnowFill();
}

void USnowGlobeMiniatureComponent::UpdateSnowFill()
{
	double height = -MiniatureRadius;
	if (feedWidth > 0.0f)
	{
		constexpr double centimetersPerMeter = 100.0;
		const double heightFromAim = (double(snowFillHeight) - feedAimHeight) * centimetersPerMeter;
		height = heightFromAim * worldToGlobe.GetScale3D().Z;
	}

	if (!snowFillMaterial || height <= -MiniatureRadius)
	{
		if (snowFill)
		{
			snowFill->SetVisibility(false);
		}
		return;
	}

	if (!snowFill)
	{
		snowFill = NewObject<UProceduralMeshComponent>(renderActor, NAME_None, RF_Transient);
		snowFill->SetupAttachment(miniatureMeshRoot);
		snowFill->SetMobility(EComponentMobility::Movable);
		snowFill->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		snowFill->SetGenerateOverlapEvents(false);
		snowFill->SetCastShadow(false);
		snowFill->SetMaterial(0, snowFillMaterial);
		snowFill->RegisterComponent();
	}

	const float meshHeight = FMath::Min(height, double(MiniatureRadius - KINDA_SMALL_NUMBER));
	if (builtSnowFillHeight != meshHeight)
	{
		BuildSnowFill(meshHeight);
		builtSnowFillHeight = meshHeight;
	}

	snowFill->SetVisibility(true);
}

void USnowGlobeMiniatureComponent::BuildSnowFill(float height)
{
	constexpr int32 ringCount = 16;
	constexpr int32 segments = 64;
	constexpr int32 verticesPerRing = segments + 1;
	const double bottomLatitude = -UE_HALF_PI;
	const double topLatitude = FMath::Asin(height / MiniatureRadius);

	TArray<FVector> vertices;
	TArray<int32> triangles;
	TArray<FVector> normals;
	TArray<FVector2D> uvs;
	TArray<FProcMeshTangent> tangents;
	constexpr int32 vertexCount = 2 + ringCount * verticesPerRing + segments;
	vertices.Reserve(vertexCount);
	normals.Reserve(vertexCount);
	uvs.Reserve(vertexCount);
	tangents.Reserve(vertexCount);
	triangles.Reserve(6 * ringCount * segments);

	const int32 bottomVertex = vertices.Add(FVector(0.0, 0.0, -MiniatureRadius));
	normals.Add(FVector::DownVector);
	uvs.Add(FVector2D::ZeroVector);
	tangents.Emplace(FVector::ForwardVector, false);

	for (int32 ring = 1; ring <= ringCount; ++ring)
	{
		const double latitude = FMath::Lerp(bottomLatitude, topLatitude, double(ring) / ringCount);
		const double radius = MiniatureRadius * FMath::Cos(latitude);
		const double z = MiniatureRadius * FMath::Sin(latitude);

		const int32 ringStart = vertices.Num();
		for (int32 segment = 0; segment <= segments; ++segment)
		{
			const double around = double(segment) / segments;
			const double angle = UE_DOUBLE_TWO_PI * around;
			const double x = FMath::Cos(angle);
			const double y = FMath::Sin(angle);
			const FVector position(radius * x, radius * y, z);
			vertices.Add(position);
			normals.Add(position / MiniatureRadius);
			uvs.Emplace(around * 3.0, (latitude - bottomLatitude) / 2.0);
			tangents.Emplace(FVector(-y, x, 0.0), false);
		}

		for (int32 segment = 0; segment < segments; ++segment)
		{
			const int32 current = ringStart + segment;
			const int32 next = current + 1;
			if (ring == 1)
			{
				triangles.Append({bottomVertex, current, next});
			}
			else
			{
				const int32 below = current - verticesPerRing;
				const int32 belowNext = next - verticesPerRing;
				triangles.Append({below, current, belowNext, belowNext, current, next});
			}
		}
	}

	const int32 sideTopRing = vertices.Num() - verticesPerRing;
	const int32 topCenter = vertices.Add(FVector(0.0, 0.0, height));
	normals.Add(FVector::UpVector);
	uvs.Emplace(0.5, 0.5);
	tangents.Emplace(FVector::ForwardVector, false);
	const int32 topRing = vertices.Num();

	for (int32 segment = 0; segment < segments; ++segment)
	{
		const FVector position = vertices[sideTopRing + segment];
		vertices.Add(position);
		normals.Add(FVector::UpVector);
		uvs.Emplace(0.5 + position.X / (2.0 * MiniatureRadius), 0.5 + position.Y / (2.0 * MiniatureRadius));
		tangents.Emplace(FVector::ForwardVector, false);
		triangles.Append({topCenter, topRing + (segment + 1) % segments, topRing + segment});
	}

	snowFill->CreateMeshSection(0, vertices, triangles, normals, uvs, {}, tangents, false);
}

void USnowGlobeMiniatureComponent::UpdateScene(const FVector& aim, float heading, float width, float aimHeight, bool landscapeReady)
{
	if (!renderActor && !CreateRenderActor())
	{
		return;
	}

	UpdateRenderTransform();

	const bool framingChanged = feedAim != aim || feedHeading != heading || feedWidth != width;

	if (framingChanged)
	{
		ClearMiniatureMeshes();
		feedAim = aim;
		feedHeading = heading;
		feedWidth = width;
		sourceRadius = SnowGlobeScene::GetSourceRadius(width);
		const double scale = GetMiniatureRadius() / sourceRadius;
		const FQuat turn = FRotator(0.0, -heading, 0.0).Quaternion();
		worldToGlobe = FTransform(turn, turn.RotateVector(-aim) * scale, FVector(scale));
		terrainNeedsUpdate = true;
		nextVehicleScan = 0.0;
	}

	if (framingChanged || feedAimHeight != aimHeight)
	{
		feedAimHeight = aimHeight;
		UpdateSnowFill();
	}

	if (landscapeReady && !terrainStreamingReady)
	{
		terrainNeedsUpdate = true;
		nextMeshScan = 0.0;
		nextSceneryScan = 0.0;
		nextVehicleScan = 0.0;
	}

	terrainStreamingReady = landscapeReady;
	UpdateVehicles();
	UpdateMiniatureMeshes();

	if (landscapeReady)
	{
		UpdateTerrain();
	}
}

void USnowGlobeMiniatureComponent::ClearScene()
{
	ClearMiniatureMeshes();
	clippedMeshSources.Reset();
	if (terrain)
	{
		terrain->DestroyComponent();
		terrain = nullptr;
	}

	if (snowFill)
	{
		snowFill->DestroyComponent();
		snowFill = nullptr;
		builtSnowFillHeight.Reset();
	}

	if (IsValid(renderActor))
	{
		renderActor->Destroy();
	}

	renderActor = nullptr;
	miniatureMeshRoot = nullptr;
	vehicleMeshes.Reset();
	nextVehicleScan = 0.0;
	feedWidth = 0.0f;
	terrainNeedsUpdate = true;
	terrainStreamingReady = false;
}
