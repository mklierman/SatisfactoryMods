#pragma once

#include "Components/SceneComponent.h"
#include "SnowGlobeFeed.h"
#include "SnowGlobeMiniatureComponent.generated.h"

class UInstancedStaticMeshComponent;
class UMaterialInterface;
class UMaterialInstanceDynamic;
class UMeshComponent;
class UProceduralMeshComponent;
class UPrimitiveComponent;
class USkeletalMesh;
class USplineMeshComponent;
class UStaticMesh;
class UStaticMeshComponent;
class FSnowGlobeMeshReadback;

enum class ESnowGlobeMeshClip
{
	None,
	Building,
	Scenery
};

struct FSnowGlobeMeshStyle
{
	TWeakObjectPtr<UStaticMesh> Mesh;
	TArray<TWeakObjectPtr<UMaterialInterface>> Materials;
	TArray<float> PrimitiveData;
	int32 InstanceDataCount = 0;

	bool HasFicsmasStringLights() const;
	bool operator==(const FSnowGlobeMeshStyle& other) const;
	friend uint32 GetTypeHash(const FSnowGlobeMeshStyle& style);
};

struct FSnowGlobeSplineSegment
{
	FVector StartPosition;
	FVector StartTangent;
	FVector EndPosition;
	FVector EndTangent;

	bool operator==(const FSnowGlobeSplineSegment& other) const;
};

struct FSnowGlobeMeshPiece
{
	FSnowGlobeMeshStyle Style;
	FTransform Transform;
	TArray<float> InstanceData;
	TWeakObjectPtr<const USplineMeshComponent> Spline;
	TOptional<FSnowGlobeSplineSegment> SplineSegment;
	TWeakObjectPtr<USkeletalMesh> SkeletalMesh;
	bool UseSafeSkeletalMaterials = false;
	bool SkipSkeletalSnowCover = false;
	uint32 SplineShape = 0;
	ESnowGlobeMeshClip Clip = ESnowGlobeMeshClip::None;

	bool operator==(const FSnowGlobeMeshPiece& other) const;
};

UCLASS(meta = (BlueprintSpawnableComponent))
class USnowGlobeMiniatureComponent : public USceneComponent
{
	GENERATED_BODY()

public:
	USnowGlobeMiniatureComponent();

	ESnowGlobeFeed GetSource() const;
	bool InitializeRenderer();

	void SetTilt(float degrees);
	void SetSnowCoverEnabled(bool enabled);
	void SetSnowFillHeight(float height);

	void UpdateScene(const FVector& aim, float heading, float width, float aimHeight, bool landscapeReady);
	void ClearScene();

	using FVehicleMeshes = TMap<TWeakObjectPtr<UMeshComponent>, TWeakObjectPtr<UMeshComponent>>;

	bool CreateRenderActor();
	void UpdateRenderTransform();
	float GetMiniatureRadius() const;

	void UpdateSnowFill();
	void BuildSnowFill(float height);
	void UpdateTerrain();

	void UpdateVehicles();
	void ScanVehicles(double scanRadius);
	void ScanVehicleMeshes(AActor& vehicle, FVehicleMeshes& meshes);
	UMeshComponent* CreateVehicleMesh(UMeshComponent& sourceMesh);

	void UpdateMiniatureMeshes();
	void CollectMiniatureMeshes();
	void ShowPendingMiniatureMeshes();
	void FinishMiniatureMeshes();
	void ClearMiniatureMeshes();
	void DestroyMiniatureMeshes(TArray<TObjectPtr<UPrimitiveComponent>>& meshes);
	void ResetPendingMeshBuild();

	bool AddMiniatureMesh(const FSnowGlobeMeshPiece& piece);
	void AddSkeletalMesh(const FSnowGlobeMeshPiece& piece, USkeletalMesh& asset);
	bool AddTrimmedBuilding(const FSnowGlobeMeshPiece& piece);
	bool AddTrimmedScenery(const FSnowGlobeMeshPiece& piece);
	FSnowGlobeMeshReadback* GetClippedMeshSource(UStaticMesh& sourceMesh);

	void UpdateMeshSnowCover(UPrimitiveComponent& mesh);
	void UpdateNaniteSnowCover(UInstancedStaticMeshComponent& mesh, bool enabled);
	void RemoveNaniteSnowCover(UPrimitiveComponent& mesh);

	UPROPERTY()
	TObjectPtr<UMaterialInterface> snowFillMaterial;

	UPROPERTY()
	TObjectPtr<UStaticMesh> wireSegmentMesh;

	UPROPERTY(Transient)
	TObjectPtr<UProceduralMeshComponent> snowFill;

	UPROPERTY(EditAnywhere)
	ESnowGlobeFeed source = ESnowGlobeFeed::Hub;

	UPROPERTY(EditAnywhere)
	TObjectPtr<UMaterialInterface> terrainMaterial;

	UPROPERTY()
	TObjectPtr<UMaterialInterface> snowOverlayMaterial;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> snowyTerrainMaterial;

	UPROPERTY(Transient)
	TObjectPtr<UProceduralMeshComponent> terrain;

	float appliedTilt;
	bool snowCoverEnabled = true;
	bool terrainNeedsUpdate = true;
	bool terrainStreamingReady = false;
	double nextTerrainRetry = 0.0;
	float snowFillHeight = 0.0f;
	FVector feedAim = FVector::ZeroVector;
	float feedHeading = 0.0f;
	float feedAimHeight = 0.0f;
	float feedWidth = 0.0f;
	double sourceRadius = 0.0;
	FTransform worldToGlobe = FTransform::Identity;
	TOptional<float> builtSnowFillHeight;

	UPROPERTY(Transient)
	TObjectPtr<AActor> renderActor;

	UPROPERTY(Transient)
	TObjectPtr<USceneComponent> miniatureMeshRoot;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UPrimitiveComponent>> miniatureMeshes;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UPrimitiveComponent>> pendingMeshes;

	UPROPERTY(Transient)
	TMap<TObjectPtr<UPrimitiveComponent>, TObjectPtr<UInstancedStaticMeshComponent>> naniteSnowOverlays;

	TMap<FSnowGlobeMeshStyle, TWeakObjectPtr<UInstancedStaticMeshComponent>> pendingMeshGroups;
	TMap<TWeakObjectPtr<AActor>, FVehicleMeshes> vehicleMeshes;
	TArray<FSnowGlobeMeshPiece> currentPieces;
	TArray<FSnowGlobeMeshPiece> pendingPieces;
	TArray<TWeakObjectPtr<UStaticMeshComponent>> scenerySources;
	TArray<int32> pendingTrimmedPieces;
	TMap<TWeakObjectPtr<UStaticMesh>, TSharedPtr<FSnowGlobeMeshReadback, ESPMode::ThreadSafe>> clippedMeshSources;
	double nextMeshScan = 0.0;
	double nextVehicleScan = 0.0;
	double nextSceneryScan = 0.0;
	int32 nextMeshPiece = 0;
	int32 nextTrimmedPiece = 0;
	int32 nextVisiblePendingMesh = 0;
};
