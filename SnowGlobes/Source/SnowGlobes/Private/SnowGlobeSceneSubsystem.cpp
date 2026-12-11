// Find landmarks, stream the area around them, and take turns updating globes near the player

#include "SnowGlobeSceneSubsystem.h"

#include "Buildables/FGBuildableSpaceElevator.h"
#include "Buildables/FGBuildableTradingPost.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Kismet/GameplayStatics.h"
#include "SnowGlobeDisplay.h"
#include "SnowGlobeMarker.h"
#include "SnowGlobeScene.h"
#include "Subsystem/SubsystemActorManager.h"
#include "WorldPartition/WorldPartitionSubsystem.h"

namespace
{
	constexpr double NearbyCheckInterval = 0.1;
	constexpr double LandmarkSearchInterval = 1.0;
	constexpr float ViewDistance = 20000.0f; 
	constexpr float SceneUpdateInterval = 1.0f / 30.0f;
	constexpr double SceneReleaseDelay = 1.0;
	constexpr float MinimumLandmarkStreamingRadius = 6000.0f;

	bool IsLandmarkAvailable(const AFGBuildable* landmark)
	{
		return IsValid(landmark) && !landmark->GetIsDismantled() && !landmark->IsActorBeingDestroyed();
	}

	AFGBuildable* FindLandmark(UWorld* world, ESnowGlobeFeed feed)
	{
		UClass* landmarkClass = nullptr;

		switch (feed)
		{
		case ESnowGlobeFeed::Hub:
			landmarkClass = AFGBuildableTradingPost::StaticClass();
			break;
		case ESnowGlobeFeed::SpaceElevator:
			landmarkClass = AFGBuildableSpaceElevator::StaticClass();
			break;
		case ESnowGlobeFeed::FicsmasTree:
		{
			static const TSoftClassPtr<AFGBuildable> treeClass(FSoftObjectPath(TEXT("/Game/FactoryGame/Events/Christmas/Buildings/TreeDecor/Build_XmassTree.Build_XmassTree_C")));
			landmarkClass = treeClass.LoadSynchronous();
			break;
		}
		case ESnowGlobeFeed::Custom:
			return ASnowGlobeMarker::FindExistingMarker(world);
		default:
			return nullptr;
		}

		if (!landmarkClass)
		{
			return nullptr;
		}

		for (TActorIterator<AFGBuildable> buildable(world, landmarkClass); buildable; ++buildable)
		{
			if (IsLandmarkAvailable(*buildable))
			{
				return *buildable;
			}
		}

		return nullptr;
	}
}

FSnowGlobeLandmarkStreaming::~FSnowGlobeLandmarkStreaming() = default;

bool FSnowGlobeLandmarkStreaming::GetStreamingSource(FWorldPartitionStreamingSource& streamingSource) const
{
	if (!Active)
	{
		return false;
	}

	streamingSource = Source;

	return true;
}

ASnowGlobeSceneSubsystem::ASnowGlobeSceneSubsystem()
{
	ReplicationPolicy = ESubsystemReplicationPolicy::SpawnOnClient;
}

ASnowGlobeSceneSubsystem* ASnowGlobeSceneSubsystem::Get(UWorld* world)
{
	if (!world)
	{
		return nullptr;
	}

	if (USubsystemActorManager* manager = world->GetSubsystem<USubsystemActorManager>())
	{
		return manager->GetSubsystemActor<ASnowGlobeSceneSubsystem>();
	}

	return nullptr;
}

void ASnowGlobeSceneSubsystem::AddDisplay(ASnowGlobeDisplay* display, ESnowGlobeFeed feed)
{
	FSnowGlobeFeedState& state = displayFeeds.AddDefaulted_GetRef();
	state.Display = display;
	state.Feed = feed;

	nextNearbyCheck = 0.0;
	StartTimer();
}

void ASnowGlobeSceneSubsystem::StartTimer()
{
	if (updateTimer.IsValid())
	{
		return;
	}

	UWorld* world = GetWorld();
	if (!worldPartitionStreaming.IsValid() && world->IsPartitionedWorld())
	{
		if (UWorldPartitionSubsystem* streaming = world->GetSubsystem<UWorldPartitionSubsystem>())
		{
			worldPartitionStreaming = streaming;
			for (int32 index = 0; index < SnowGlobeFeedCount; ++index)
			{
				FSnowGlobeLandmarkStreaming& source = landmarkStreaming[index];
				source.Source.Name = FName(TEXT("SnowGlobeLandmark"), index + 1);
				source.Source.Priority = EStreamingSourcePriority::Low;
				source.Source.Shapes.SetNum(1);
				source.Source.Shapes[0].bUseGridLoadingRange = false;
				streaming->RegisterStreamingSourceProvider(&source);
			}
		}
	}

	FTimerManagerTimerParameters parameters;
	parameters.bLoop = true;
	parameters.bMaxOncePerFrame = true;

	FTimerManager& timers = world->GetTimerManager();
	timers.SetTimer(updateTimer, this, &ASnowGlobeSceneSubsystem::UpdateScenes, SceneUpdateInterval, parameters);
}

void ASnowGlobeSceneSubsystem::RemoveDisplay(ASnowGlobeDisplay* display)
{
	displayFeeds.RemoveAll([display](const FSnowGlobeFeedState& state)
	{
		const ASnowGlobeDisplay* registeredDisplay = state.Display.Get();
		return !registeredDisplay || registeredDisplay == display;
	});

	if (displayFeeds.IsEmpty())
	{
		StopUpdates();
	}
}

void ASnowGlobeSceneSubsystem::EndPlay(const EEndPlayReason::Type endPlayReason)
{
	for (FSnowGlobeFeedState& state : displayFeeds)
	{
		ReleaseScene(state);
	}

	StopUpdates();
	displayFeeds.Reset();
	Super::EndPlay(endPlayReason);
}

void ASnowGlobeSceneSubsystem::StopUpdates()
{
	GetWorld()->GetTimerManager().ClearTimer(updateTimer);

	if (UWorldPartitionSubsystem* streaming = worldPartitionStreaming.Get())
	{
		for (FSnowGlobeLandmarkStreaming& source : landmarkStreaming)
		{
			streaming->UnregisterStreamingSourceProvider(&source);
			source.Active = false;
			source.Ready = false;
		}
	}

	worldPartitionStreaming.Reset();

	nextNearbyCheck = 0.0;
	nextLandmarkSearch = 0.0;
	nextDisplayFeedIndex = 0;
}

void ASnowGlobeSceneSubsystem::UpdateNearbyFeeds(double now)
{
	const APlayerCameraManager* cameraManager = UGameplayStatics::GetPlayerCameraManager(GetWorld(), 0);
	const double viewDistanceSquared = FMath::Square(ViewDistance);
	for (FSnowGlobeFeedState& state : displayFeeds)
	{
		ASnowGlobeDisplay* display = state.Display.Get();
		if (!display)
		{
			continue;
		}

		const bool wasNearby = state.Nearby;
		state.Nearby = false;
		if (cameraManager)
		{
			const FVector location = display->GetActorLocation();
			const double distanceSquared = FVector::DistSquared(cameraManager->GetCameraLocation(), location);
			state.Nearby = distanceSquared < viewDistanceSquared;
		}

		if (state.Nearby)
		{
			state.LastNearbyTime = now;
			if (!wasNearby)
			{
				nextLandmarkSearch = 0.0;
			}
		}
		else if (now - state.LastNearbyTime >= SceneReleaseDelay)
		{
			ReleaseScene(state);
		}
	}
}

void ASnowGlobeSceneSubsystem::UpdateLandmarks(double now)
{
	if (now >= nextLandmarkSearch)
	{
		nextLandmarkSearch = now + LandmarkSearchInterval;
		bool feedsInUse[SnowGlobeFeedCount] = {};
		for (const FSnowGlobeFeedState& state : displayFeeds)
		{
			if (state.Nearby)
			{
				const int32 feedIndex = static_cast<int32>(state.Feed);
				feedsInUse[feedIndex] = true;
			}
		}

		UWorld* world = GetWorld();
		for (int32 index = 0; index < SnowGlobeFeedCount; ++index)
		{
			if (feedsInUse[index] && !IsLandmarkAvailable(landmarks[index].Get()))
			{
				const ESnowGlobeFeed feed = static_cast<ESnowGlobeFeed>(index);
				landmarks[index] = FindLandmark(world, feed);
			}
		}
	}

	for (FSnowGlobeFeedState& state : displayFeeds)
	{
		const int32 feedIndex = static_cast<int32>(state.Feed);
		const AFGBuildable* landmark = landmarks[feedIndex].Get();
		if (!IsLandmarkAvailable(landmark))
		{
			ReleaseScene(state);
		}
	}
}

void ASnowGlobeSceneSubsystem::UpdateLandmarkStreaming()
{
	UWorldPartitionSubsystem* streaming = worldPartitionStreaming.Get();
	if (!streaming)
	{
		return;
	}

	constexpr float centimetersPerMeter = 100.0f;
	float radii[SnowGlobeFeedCount] = {};

	for (const FSnowGlobeFeedState& state : displayFeeds)
	{
		const ASnowGlobeDisplay* display = state.Display.Get();
		if (!display || !state.Nearby)
		{
			continue;
		}

		const FSnowGlobeSettings& settings = display->GetCameraSettings();
		const float sceneRadius = static_cast<float>(SnowGlobeScene::GetSourceRadius(settings.Width));
		const float radius = (sceneRadius + FMath::Abs(settings.AimHeight)) * centimetersPerMeter;
		const int32 feedIndex = static_cast<int32>(state.Feed);
		radii[feedIndex] = FMath::Max3(radii[feedIndex], radius, MinimumLandmarkStreamingRadius);
	}

	for (int32 index = 0; index < SnowGlobeFeedCount; ++index)
	{
		FSnowGlobeLandmarkStreaming& source = landmarkStreaming[index];
		const AFGBuildable* landmark = landmarks[index].Get();
		source.Active = radii[index] > 0.0f && IsLandmarkAvailable(landmark);
		source.Ready = false;
		if (source.Active)
		{
			source.Source.Location = landmark->GetActorLocation();
			source.Source.Shapes[0].Radius = radii[index];
			source.Ready = streaming->IsStreamingCompleted(&source);
		}
	}
}

void ASnowGlobeSceneSubsystem::UpdateScenes()
{
	const double now = GetWorld()->GetTimeSeconds();
	const bool checkNearby = now >= nextNearbyCheck;
	if (checkNearby)
	{
		UpdateNearbyFeeds(now);
		nextNearbyCheck = now + NearbyCheckInterval;
	}

	UpdateLandmarks(now);

	if (checkNearby)
	{
		UpdateLandmarkStreaming();
	}

	const int32 count = displayFeeds.Num();
	for (int32 offset = 0; offset < count; ++offset)
	{
		const int32 index = (nextDisplayFeedIndex + offset) % count;
		FSnowGlobeFeedState& state = displayFeeds[index];
		ASnowGlobeDisplay* display = state.Display.Get();
		if (!display || !state.Nearby)
		{
			continue;
		}
		if (display->IsPlayingBuildEffect() || display->IsHidden())
		{
			ReleaseScene(state);
			continue;
		}

		const int32 feedIndex = static_cast<int32>(state.Feed);
		AFGBuildable* landmark = landmarks[feedIndex].Get();
		if (!IsLandmarkAvailable(landmark))
		{
			continue;
		}

		const FSnowGlobeLandmarkStreaming& source = landmarkStreaming[feedIndex];
		const bool landscapeReady = !worldPartitionStreaming.IsValid() || (source.Ready && source.Source.Location == landmark->GetActorLocation());

		nextDisplayFeedIndex = (index + 1) % count;
		display->UpdateMiniatureScene(*landmark, landscapeReady);
		state.SceneReady = true;
		return;
	}
}

void ASnowGlobeSceneSubsystem::ReleaseScene(FSnowGlobeFeedState& state)
{
	if (!state.SceneReady)
	{
		return;
	}

	state.SceneReady = false;

	if (ASnowGlobeDisplay* display = state.Display.Get())
	{
		display->ClearMiniatureScene();
	}
}
