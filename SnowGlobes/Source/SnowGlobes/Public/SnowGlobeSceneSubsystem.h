#pragma once

#include "SnowGlobeFeed.h"
#include "Subsystem/ModSubsystem.h"
#include "TimerManager.h"
#include "WorldPartition/WorldPartitionStreamingSource.h"
#include "SnowGlobeSceneSubsystem.generated.h"

class ASnowGlobeDisplay;
class AFGBuildable;
class UWorldPartitionSubsystem;

struct FSnowGlobeLandmarkStreaming : IWorldPartitionStreamingSourceProvider
{
	virtual ~FSnowGlobeLandmarkStreaming();
	virtual bool GetStreamingSource(FWorldPartitionStreamingSource& streamingSource) const override;

	FWorldPartitionStreamingSource Source;
	bool Active = false;
	bool Ready = false;
};

USTRUCT()
struct FSnowGlobeFeedState
{
	GENERATED_BODY()

	TWeakObjectPtr<ASnowGlobeDisplay> Display;
	ESnowGlobeFeed Feed = ESnowGlobeFeed::Hub;
	double LastNearbyTime = 0.0;
	bool Nearby = false;
	bool SceneReady = false;
};

UCLASS(BlueprintType)
class ASnowGlobeSceneSubsystem : public AModSubsystem
{
	GENERATED_BODY()

public:
	ASnowGlobeSceneSubsystem();
	static ASnowGlobeSceneSubsystem* Get(UWorld* world);
	void AddDisplay(ASnowGlobeDisplay* display, ESnowGlobeFeed feed);
	void RemoveDisplay(ASnowGlobeDisplay* display);

	virtual void EndPlay(const EEndPlayReason::Type endPlayReason) override;

	void StartTimer();
	void StopUpdates();
	void UpdateScenes();
	void UpdateNearbyFeeds(double now);
	void UpdateLandmarks(double now);
	void UpdateLandmarkStreaming();

	void ReleaseScene(FSnowGlobeFeedState& state);

	UPROPERTY(Transient)
	TArray<FSnowGlobeFeedState> displayFeeds;

	TWeakObjectPtr<AFGBuildable> landmarks[SnowGlobeFeedCount];
	FSnowGlobeLandmarkStreaming landmarkStreaming[SnowGlobeFeedCount];
	TWeakObjectPtr<UWorldPartitionSubsystem> worldPartitionStreaming;

	FTimerHandle updateTimer;
	double nextNearbyCheck = 0.0;
	double nextLandmarkSearch = 0.0;
	int32 nextDisplayFeedIndex = 0;
};
