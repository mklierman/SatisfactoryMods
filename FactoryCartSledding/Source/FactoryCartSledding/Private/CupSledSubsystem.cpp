#include "CupSledSubsystem.h"

#include "AbstractInstanceManager.h"
#include "Components/LineBatchComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Core/SledCombo.h"
#include "Core/SledConfigJson.h"
#include "Core/SledDevAuth.h"
#include "Core/SledOfflineCleanup.h"
#include "Core/SledPhysics.h"
#include "Core/SledProfileJson.h"
#include "Core/SledTrickCatalog.h"
#include "Core/SledTricksitLandmark.h"
#include "CupSledLog.h"
#include "DrawDebugHelpers.h"
#include "Engine/CupSledAccess.h"
#include "Engine/CupSledAudioAdapter.h"
#include "Engine/CupSledCameraAdapter.h"
#include "Engine/CupSledNetConfigActor.h"
#include "Engine/CupSledPlayerBridgeActor.h"
#include "Engine/CupSledRespawnPointBuildable.h"
#include "Engine/CupSledSimCallback.h"
#include "Engine/CupSledTricksitCamBuildable.h"
#include "Engine/CupSledVanillaHudAdapter.h"
#include "Engine/CupSledVisualAdapter.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Equipment/FGEquipment.h"
#include "FGCharacterPlayer.h"
#include "FGDriveablePawn.h"
#include "FGGameMode.h"
#include "FGInventoryComponent.h"
#include "FGInventoryComponentEquipment.h"
#include "FGLightweightBuildableSubsystem.h"
#include "FGPlayerController.h"
#include "FGPlayerState.h"
#include "Resources/FGItemDescriptor.h"
#include "GameFramework/GameMode.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "InputCoreTypes.h"
#include "InstanceData.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "PBDRigidsSolver.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "Physics/Experimental/PhysScene_Chaos.h"
#include "PhysicsEngine/BodyInstance.h"
#include "PhysicsProxy/SingleParticlePhysicsProxy.h"
#include "UI/FGGameUI.h"
#include "WheeledVehicles/FGWheeledVehicle.h"
#include "WheeledVehicles/FGWheeledVehicleMovementComponent.h"

#if !UE_SERVER
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/PlatformApplicationMisc.h"
#if CUPSLED_ENABLE_LIVE_EDITOR
#include "UI/SCupSledLiveEditor.h"
#endif
#include "UI/CupSledUiColors.h"
#include "UI/SCupSledRespawnEditor.h"
#include "UI/SCupSledTrickHUD.h"
#include "UI/SCupSledTricksitEditor.h"
#endif

namespace
{
constexpr float kRespawnHoldSummitThresholdSec = 0.55f;
constexpr double kCheckpointTouchRadiusCm = 1800.0;

FString ResolveSavedFileForRead(const FString& CurrentPath)
{
	if (FPaths::FileExists(CurrentPath))
	{
		return CurrentPath;
	}
	return FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("CupSleddingRedux"), FPaths::GetCleanFilename(CurrentPath));
}

ACupSledPlayerBridgeActor* FindPlayerBridgeForController(UWorld* World, const AController* TargetCtrl)
{
	if (!IsValid(World) || !IsValid(TargetCtrl))
	{
		return nullptr;
	}
	for (TActorIterator<ACupSledPlayerBridgeActor> BridgeIt(World); BridgeIt; ++BridgeIt)
	{
		ACupSledPlayerBridgeActor* Bridge = *BridgeIt;
		if (!IsValid(Bridge) || Bridge->IsActorBeingDestroyed())
		{
			continue;
		}
		const AController* OwnerCtrl = Cast<AController>(Bridge->GetOwner());
		if (IsValid(OwnerCtrl) && OwnerCtrl == TargetCtrl)
		{
			return Bridge;
		}
	}
	return nullptr;
}
} // namespace

void UCupSledSubsystem::RestoreGameInputModeIfClear() const
{
#if !UE_SERVER
	UWorld* World = GetWorld();
	if (!IsValid(World) || World->bIsTearingDown)
	{
		return;
	}
	if (AFGPlayerController* FGPC = Cast<AFGPlayerController>(World->GetFirstPlayerController()); IsValid(FGPC))
	{
		UFGGameUI* GameUI = FGPC->GetGameUI();
		const bool bOtherUIOpen = FGPC->IsPauseMenuOpen() || IsTricksitEditorOpen() || IsRespawnEditorOpen() ||
		                          IsLiveEditorOpen() || (IsValid(GameUI) && GameUI->HasActiveInteractWidget());
		if (!bOtherUIOpen)
		{
			FInputModeGameOnly GameMode;
			FGPC->SetInputMode(GameMode);
			FGPC->SetShowMouseCursor(false);
			if (FSlateApplication::IsInitialized())
			{
				FSlateApplication::Get().SetAllUserFocusToGameViewport();
			}
		}
	}
#endif
}

UCupSledSubsystem::UCupSledSubsystem() = default;
UCupSledSubsystem::~UCupSledSubsystem() = default;

bool UCupSledSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	if (!Super::ShouldCreateSubsystem(Outer))
	{
		return false;
	}
	const UWorld* World = Cast<UWorld>(Outer);
	if (!IsValid(World) || (World->WorldType != EWorldType::Game && World->WorldType != EWorldType::PIE))
	{
		return false;
	}
	if (World->GetMapName().Contains(TEXT("Menu"), ESearchCase::IgnoreCase))
	{
		return false;
	}
	return true;
}

void UCupSledSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	ActiveProfile = CupSled::Core::FSledFullProfile{};
	ActiveProfile.Tuning.ClampAndSanitize();
	ActiveProfile.Keybinds.SanitizeDefaults();
	ActiveProfile.HudStyle.ClampAndSanitize();
	ResolveKeybinds();

	FString LoadMsg;
	if (FPaths::FileExists(ResolveSavedFileForRead(GetEditorProfileFilePath())))
	{
		LoadEditorProfileFromDisk(LoadMsg);
	}
	else
	{
		LoadConfigFromDisk(LoadMsg);
	}

	if (!IsRunningDedicatedServer() && FPaths::FileExists(ResolveSavedFileForRead(GetUserSettingsFilePath())))
	{
		LoadUserSettingsFromDisk(LoadMsg);
	}

	if (!IsRunningDedicatedServer())
	{
		LoadPlaytestNotesFromDisk();
	}

	FrictionlessPhysMat = FCupSledVisualAdapter::CreateFrictionlessPhysMat(this);
	VisualAdapter = MakeUnique<FCupSledVisualAdapter>();
	if (!IsRunningDedicatedServer())
	{
		AudioAdapter = MakeUnique<FCupSledAudioAdapter>();
		CameraAdapter = MakeUnique<FCupSledCameraAdapter>();
		VanillaHudAdapter = MakeUnique<FCupSledVanillaHudAdapter>();
		FCupSledCameraAdapter::AcquireHooks();
	}

	UWorld* World = GetWorld();
	if (IsValid(World))
	{
		OnActorSpawnedHandle = World->AddOnActorSpawnedHandler(
		    FOnActorSpawned::FDelegate::CreateUObject(this, &UCupSledSubsystem::HandleActorSpawned));

		if (World->GetNetMode() != NM_Client)
		{
			OnGameModeLogoutHandle =
			    FGameModeEvents::OnGameModeLogoutEvent().AddUObject(this, &UCupSledSubsystem::HandleGameModeLogout);
		}

		for (TActorIterator<AFGWheeledVehicle> It(World); It; ++It)
		{
			TryRegisterCart(*It);
		}
	}

	EnsurePhysicsHooks();

	UE_LOG(LogFactoryCartSledding, Log,
	       TEXT("FactoryCartSledding initialized (%d cart(s), GrindMode=%s, LiveEditor=%s)."), TrackedSleds.Num(),
	       ActiveProfile.Tuning.bEnableGrindTestMode ? TEXT("ON") : TEXT("OFF"),
	       CUPSLED_ENABLE_LIVE_EDITOR ? TEXT("ON") : TEXT("OFF"));
}

void UCupSledSubsystem::Deinitialize()
{
	SavePlaytestNotesIfDirty();

	const UWorld* World = GetWorld();
	const bool bWorldTearingDown = !IsValid(World) || World->bIsTearingDown || GExitPurge;

	if (IsValid(World) && OnActorSpawnedHandle.IsValid())
	{
		World->RemoveOnActorSpawnedHandler(OnActorSpawnedHandle);
		OnActorSpawnedHandle.Reset();
	}
	if (OnGameModeLogoutHandle.IsValid())
	{
		FGameModeEvents::OnGameModeLogoutEvent().Remove(OnGameModeLogoutHandle);
		OnGameModeLogoutHandle.Reset();
	}
	PendingLogoutCleanups.Empty();
	ActiveControllerCharacters.Empty();
	bInitialRetroactiveCleanupDone = false;
	OfflineSweepReadyElapsedSec = 0.0;
	PeriodicOfflineSweepAccumSec = 0.0f;

	ReleasePhysicsHooks();
	ActiveRagdollWipeouts.Empty();
	if (VanillaHudAdapter)
	{
		AFGPlayerController* LocalPC = (IsValid(World) && !bWorldTearingDown)
		                                   ? Cast<AFGPlayerController>(World->GetFirstPlayerController())
		                                   : nullptr;
		VanillaHudAdapter->RestoreAll(LocalPC, bWorldTearingDown);
		VanillaHudAdapter.Reset();
	}
	CloseLiveEditor();
	CloseTricksitEditor();
	CloseRespawnEditor();
	ReleaseHUDWidget();

	for (auto& Pair : TrackedSleds)
	{
		AFGWheeledVehicle* Cart = Pair.Value.Cart.Get();
		if (CameraAdapter && IsValid(Cart))
		{
			CameraAdapter->RestoreDefaultCamera(Cart);
		}
		if (VisualAdapter && IsValid(Cart))
		{
			VisualAdapter->RestoreCart(Cart, bWorldTearingDown);
		}
	}

	TrackedSleds.Empty();
	CartToIdMap.Empty();
	PendingRemovedSledIds.Empty();

	if (VisualAdapter)
	{
		VisualAdapter->ClearAll();
		VisualAdapter.Reset();
	}

	if (AudioAdapter)
	{
		AudioAdapter->ClearAll();
		AudioAdapter.Reset();
	}

	if (CameraAdapter)
	{
		FCupSledCameraAdapter::ReleaseHooks();
		CameraAdapter.Reset();
	}

	if (!bWorldTearingDown)
	{
		for (auto& BridgePair : PlayerBridges)
		{
			if (IsValid(BridgePair.Value))
			{
				BridgePair.Value->Destroy();
			}
		}
		if (IsValid(NetConfigActor))
		{
			NetConfigActor->Destroy();
		}
	}
	PlayerBridges.Empty();
	PlayerLastCheckpoints.Empty();
	PersonalSleds.Empty();
	RespawnEditorTarget.Reset();
	CachedGolfCartClass = nullptr;
	CachedGolfCartGoldClass = nullptr;
	CachedGolfCartDescClass = nullptr;
	CachedGolfCartGoldDescClass = nullptr;
	bWasQuickMountKeyDown = false;
	bWasRespawnKeyDown = false;
	bWasToggleGrindTagKeyDown = false;
	bWasToggleVertTagKeyDown = false;
	bRespawnKeyHeld = false;
	bRespawnHoldFired = false;
	RespawnHoldSec = 0.0f;
	GrindTagFlashTimerSec = 0.0f;
	VertTagFlashTimerSec = 0.0f;
	NetConfigActor = nullptr;
	FrictionlessPhysMat = nullptr;

	Super::Deinitialize();
}

void UCupSledSubsystem::EnsurePhysicsHooks()
{
	UWorld* World = GetWorld();
	if (!IsValid(World))
	{
		return;
	}
	FPhysScene_Chaos* PhysScene = World->GetPhysicsScene();
	if (PhysScene == nullptr)
	{
		return;
	}

	if (!OnPhysScenePreTickHandle.IsValid())
	{
		OnPhysScenePreTickHandle =
		    PhysScene->OnPhysScenePreTick.AddUObject(this, &UCupSledSubsystem::HandlePhysScenePreTick);
	}

	if (SimCallback == nullptr && PhysScene->GetSolver() != nullptr)
	{
		SimCallback = PhysScene->GetSolver()->CreateAndRegisterSimCallbackObject_External<FCupSledSimCallback>();
	}
}

void UCupSledSubsystem::ReleasePhysicsHooks()
{
	UWorld* World = GetWorld();
	FPhysScene_Chaos* PhysScene = IsValid(World) ? World->GetPhysicsScene() : nullptr;

	if (PhysScene != nullptr && OnPhysScenePreTickHandle.IsValid())
	{
		PhysScene->OnPhysScenePreTick.Remove(OnPhysScenePreTickHandle);
	}
	OnPhysScenePreTickHandle.Reset();

	if (SimCallback != nullptr)
	{
		if (PhysScene != nullptr && PhysScene->GetSolver() != nullptr)
		{
			PhysScene->GetSolver()->UnregisterAndFreeSimCallbackObject_External(SimCallback);
		}
		SimCallback = nullptr;
	}
}

void UCupSledSubsystem::EnsureNetConfigActor()
{
	UWorld* World = GetWorld();
	if (!IsValid(World) || World->GetNetMode() == NM_Client || !World->HasBegunPlay())
	{
		return;
	}

	if (!IsValid(NetConfigActor))
	{
		FActorSpawnParameters Params;
		Params.ObjectFlags |= RF_Transient;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		NetConfigActor = World->SpawnActor<ACupSledNetConfigActor>(ACupSledNetConfigActor::StaticClass(), Params);
		if (IsValid(NetConfigActor))
		{
			NetConfigActor->BroadcastConfig(ActiveProfile.Tuning);
		}
	}
}

void UCupSledSubsystem::EnsurePlayerBridges()
{
	UWorld* World = GetWorld();
	if (!IsValid(World) || World->GetNetMode() == NM_Client || !World->HasBegunPlay())
	{
		return;
	}

	TArray<TWeakObjectPtr<APlayerController>> StalePCs;
	for (const auto& Pair : PlayerBridges)
	{
		if (!Pair.Key.IsValid() || !IsValid(Pair.Value))
		{
			if (IsValid(Pair.Value))
			{
				Pair.Value->Destroy();
			}
			StalePCs.Add(Pair.Key);
		}
	}
	for (const auto& PCKey : StalePCs)
	{
		PlayerBridges.Remove(PCKey);
	}

	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		APlayerController* PC = It->Get();
		if (!IsValid(PC) || PC->IsActorBeingDestroyed())
		{
			continue;
		}

		if (APawn* Pawn = PC->GetPawn(); IsValid(Pawn))
		{
			if (AFGCharacterPlayer* DirectChar = Cast<AFGCharacterPlayer>(Pawn);
			    IsValid(DirectChar) && !DirectChar->IsActorBeingDestroyed())
			{
				ActiveControllerCharacters.FindOrAdd(PC) = DirectChar;
			}
			else if (AFGDriveablePawn* Driveable = Cast<AFGDriveablePawn>(Pawn); IsValid(Driveable))
			{
				if (AFGCharacterPlayer* Driver = Driveable->GetDriver();
				    IsValid(Driver) && !Driver->IsActorBeingDestroyed())
				{
					ActiveControllerCharacters.FindOrAdd(PC) = Driver;
				}
			}
		}

		if (PlayerBridges.Contains(PC))
		{
			continue;
		}
		FActorSpawnParameters Params;
		Params.Owner = PC;
		Params.ObjectFlags |= RF_Transient;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		if (ACupSledPlayerBridgeActor* Bridge =
		        World->SpawnActor<ACupSledPlayerBridgeActor>(ACupSledPlayerBridgeActor::StaticClass(), Params);
		    IsValid(Bridge))
		{
			PlayerBridges.Add(PC, Bridge);
		}
	}
	for (auto It = ActiveControllerCharacters.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid() || !It.Value().IsValid())
		{
			It.RemoveCurrent();
		}
	}
}

void UCupSledSubsystem::EnsureHUDWidget()
{
#if !UE_SERVER
	if (IsRunningDedicatedServer() || TrickHUDWidget.IsValid())
	{
		return;
	}
	const UWorld* World = GetWorld();
	if (!IsValid(World) || !World->HasBegunPlay() ||
	    World->GetMapName().Contains(TEXT("Menu"), ESearchCase::IgnoreCase))
	{
		return;
	}
	if (AFGGameMode* GM = Cast<AFGGameMode>(World->GetAuthGameMode()); IsValid(GM) && GM->IsMainMenuGameMode())
	{
		return;
	}
	if (GEngine && GEngine->GameViewport)
	{
		TrickHUDWidget = SNew(SCupSledTrickHUD).Subsystem(this);
		GEngine->GameViewport->AddViewportWidgetContent(TrickHUDWidget.ToSharedRef(), 45);
	}
#endif
}

void UCupSledSubsystem::ReleaseHUDWidget()
{
#if !UE_SERVER
	if (TrickHUDWidget.IsValid())
	{
		if (TrickHUDWidget->HasMouseCapture() && FSlateApplication::IsInitialized())
		{
			FSlateApplication::Get().ReleaseAllPointerCapture();
		}
		if (GEngine && GEngine->GameViewport)
		{
			GEngine->GameViewport->RemoveViewportWidgetContent(TrickHUDWidget.ToSharedRef());
		}
		TrickHUDWidget.Reset();
	}
#endif
}

namespace
{
void AccumulateTrickMouseDelta(FVector2D& InOutAccum, const FVector2D& Delta)
{
	double AccumX = InOutAccum.X;
	double AccumY = InOutAccum.Y;
	CupSled::Core::AccumulateMouseGrabOffset(AccumX, AccumY, Delta.X, Delta.Y, 42.0);
	InOutAccum.X = AccumX;
	InOutAccum.Y = AccumY;
}

FString FormatShortKeyLabel(const FKey& Key, const TCHAR* Fallback)
{
	if (!Key.IsValid())
	{
		return FString(Fallback);
	}
	if (Key == EKeys::LeftMouseButton)
	{
		return TEXT("LMB");
	}
	if (Key == EKeys::RightMouseButton)
	{
		return TEXT("RMB");
	}
	if (Key == EKeys::MiddleMouseButton)
	{
		return TEXT("MMB");
	}
	if (Key == EKeys::LeftControl || Key == EKeys::RightControl)
	{
		return TEXT("Ctrl");
	}
	if (Key == EKeys::LeftShift || Key == EKeys::RightShift)
	{
		return TEXT("Shift");
	}
	if (Key == EKeys::SpaceBar)
	{
		return TEXT("Space");
	}
	return Key.GetDisplayName().ToString();
}
} // namespace

void UCupSledSubsystem::AccumulateGrabMouseDelta(const FVector2D& Delta)
{
	AccumulateTrickMouseDelta(GrabMouseAccum, Delta);
}

void UCupSledSubsystem::AccumulateFlipMouseDelta(const FVector2D& Delta)
{
	AccumulateTrickMouseDelta(FlipMouseAccum, Delta);
}

void UCupSledSubsystem::AccumulateGrindMouseDelta(const FVector2D& Delta)
{
	AccumulateTrickMouseDelta(GrindMouseAccum, Delta);
}

void UCupSledSubsystem::AccumulateGroundRevertMouseDelta(const FVector2D& Delta)
{
	const int8 Dir = CupSled::Core::AccumulateRevertCircleGesture(RevertGestureState, Delta.X, Delta.Y);
	if (Dir != 0)
	{
		PendingRevertDir = Dir;
	}
}

void UCupSledSubsystem::BroadcastCurrentConfigIfAuthority()
{
	EnsureNetConfigActor();
	if (IsValid(NetConfigActor) && NetConfigActor->HasAuthority())
	{
		NetConfigActor->BroadcastConfig(ActiveProfile.Tuning);
	}
}

bool UCupSledSubsystem::IsFactoryCartActor(const AActor* Actor)
{
	const AFGWheeledVehicle* Cart = Cast<AFGWheeledVehicle>(Actor);
	if (!IsValid(Cart) || Cart->IsActorBeingDestroyed())
	{
		return false;
	}

	const UClass* Cls = Cart->GetClass();
	if (!IsValid(Cls))
	{
		return false;
	}

	const FString Name = Cls->GetName();
	if (Name.Contains(TEXT("Proxy"), ESearchCase::IgnoreCase))
	{
		return false;
	}

	return Name.StartsWith(TEXT("BP_Golfcart"), ESearchCase::IgnoreCase);
}

void UCupSledSubsystem::HandleActorSpawned(AActor* SpawnedActor)
{
	if (AFGWheeledVehicle* Cart = Cast<AFGWheeledVehicle>(SpawnedActor))
	{
		TryRegisterCart(Cart);
	}
}

void UCupSledSubsystem::TryRegisterCart(AFGWheeledVehicle* Cart)
{
	if (!IsFactoryCartActor(Cart) || CartToIdMap.Contains(Cart))
	{
		return;
	}

	const uint32 AssignedId = NextSledId++;
	FTrackedSled Entry;
	Entry.SledId = AssignedId;
	Entry.Cart = Cart;
	TrackedSleds.Add(AssignedId, MoveTemp(Entry));
	CartToIdMap.Add(Cart, AssignedId);

	FCupSledVisualAdapter::ConfigureCartPhysics(Cart, FrictionlessPhysMat);
	FCupSledVehicleAccess::ClearHonkStatus(Cart);
	if (UFunction* StopSirenFn = Cart->FindFunction(TEXT("StopSirenSFX")))
	{
		Cart->ProcessEvent(StopSirenFn, nullptr);
	}
	if (VisualAdapter && !IsRunningDedicatedServer())
	{
		VisualAdapter->AttachOrGetVisualSled(Cart);
	}
}

void UCupSledSubsystem::UntrackCart(uint32 SledId, AFGWheeledVehicle* Cart, bool bWorldTearingDown)
{
	PendingRemovedSledIds.AddUnique(SledId);
	if (AudioAdapter)
	{
		if (IsValid(Cart))
		{
			AudioAdapter->StopGrindAudio(Cart);
		}
		else
		{
			AudioAdapter->PruneInvalidGrindLoops();
		}
	}
	if (CameraAdapter && IsValid(Cart))
	{
		CameraAdapter->RestoreDefaultCamera(Cart);
	}
	if (VisualAdapter)
	{
		if (IsValid(Cart))
		{
			VisualAdapter->RestoreCart(Cart, bWorldTearingDown);
		}
		else
		{
			VisualAdapter->PruneInvalidEntries(bWorldTearingDown);
		}
	}
	if (Cart != nullptr)
	{
		CartToIdMap.Remove(Cart);
	}
	TrackedSleds.Remove(SledId);
}

bool UCupSledSubsystem::IsTrackedSled(const AFGWheeledVehicle* Cart) const
{
	if (!IsValid(Cart))
	{
		return false;
	}
	return CartToIdMap.Contains(const_cast<AFGWheeledVehicle*>(Cart));
}

void UCupSledSubsystem::SetExternalAimMode(bool bEnabled, float AdsZoomAlpha, float InAdsArmPullCm,
                                           float InAdsFovDeltaDeg)
{
	if (bEnabled && !bExternalAimMode)
	{
		bWasLocalGrabHeld = false;
		bWasLocalFlipHeld = false;
		GrabMouseAccum = FVector2D::ZeroVector;
		FlipMouseAccum = FVector2D::ZeroVector;
		CupSled::Core::ResetRevertCircleGesture(RevertGestureState);
		PendingRevertDir = 0;
	}
	bExternalAimMode = bEnabled;
	if (CameraAdapter)
	{
		CameraAdapter->SetExternalAimMode(bEnabled, AdsZoomAlpha, InAdsArmPullCm, InAdsFovDeltaDeg);
	}
}

bool UCupSledSubsystem::TrySpendLocalSessionScore(int32 Points)
{
	if (Points <= 0 || LocalComboState.SessionScore < Points)
	{
		return false;
	}
	LocalComboState.SessionScore -= Points;
	return true;
}

void UCupSledSubsystem::ApplyExternalTrickScorePenalty(int32 ActiveBaseDrain, int32 SessionScoreDrain)
{
	if (ActiveBaseDrain > 0 && LocalComboState.bComboActive)
	{
		LocalComboState.BasePoints = FMath::Max(0, LocalComboState.BasePoints - ActiveBaseDrain);
		if (LocalComboState.BasePoints == 0)
		{
			LocalComboState.Multiplier = FMath::Max(1, LocalComboState.Multiplier);
		}
	}
	if (SessionScoreDrain > 0)
	{
		LocalComboState.SessionScore = FMath::Max(0, LocalComboState.SessionScore - SessionScoreDrain);
	}
}

bool UCupSledSubsystem::GetSummitStartLocation(FVector& OutLocation) const
{
	TArray<ACupSledRespawnPointBuildable*> Points;
	GetWorldRespawnPoints(Points);
	if (Points.Num() == 0)
	{
		return false;
	}
	// GetWorldRespawnPoints sorts bIsSummitStart first, then OrderIndex, then highest Z.
	OutLocation = Points[0]->GetActorLocation();
	return true;
}

UStaticMeshComponent* UCupSledSubsystem::GetVisualSledMesh(const AFGWheeledVehicle* Cart) const
{
	return VisualAdapter ? VisualAdapter->FindVisualSledMesh(Cart) : nullptr;
}

AFGWheeledVehicle* UCupSledSubsystem::GetLocalDrivenSled() const
{
	for (const auto& Pair : TrackedSleds)
	{
		AFGWheeledVehicle* Cart = Pair.Value.Cart.Get();
		if (IsValid(Cart) && !Cart->IsActorBeingDestroyed() && Cart->HasActiveDriver() && Cart->IsLocallyControlled())
		{
			return Cart;
		}
	}
	return nullptr;
}

void UCupSledSubsystem::HandlePhysScenePreTick(FPhysScene_Chaos* /*PhysScene*/, float /*DeltaTime*/)
{
	DrainSimOutputs();

	if (SimCallback == nullptr)
	{
		return;
	}

	FCupSledSimInput* SimInput = SimCallback->GetProducerInputData_External();
	if (SimInput == nullptr)
	{
		return;
	}
	SimInput->Reset();

	if (PendingRemovedSledIds.Num() > 0)
	{
		SimInput->RemovedSledIds = MoveTemp(PendingRemovedSledIds);
		PendingRemovedSledIds.Reset();
	}

	UWorld* World = GetWorld();
	const double GravityZ = IsValid(World) ? static_cast<double>(World->GetGravityZ()) : -980.0;

	TArray<uint32> InvalidIds;
	for (auto& Pair : TrackedSleds)
	{
		FTrackedSled& Entry = Pair.Value;
		AFGWheeledVehicle* Cart = Entry.Cart.Get();
		if (!IsValid(Cart) || Cart->IsActorBeingDestroyed())
		{
			InvalidIds.Add(Pair.Key);
			continue;
		}

		const bool bProxyMode = Cart->IsVehicleInProxyMode() || Cart->IsSimulated();
		if (bProxyMode)
		{
			Entry.bWasProxyMode = true;
			Entry.GrindTrack.Reset();
			continue;
		}

		if (Entry.bWasProxyMode)
		{
			Entry.bWasProxyMode = false;
			FCupSledVisualAdapter::ConfigureCartPhysics(Cart, FrictionlessPhysMat);
		}

		const bool bHasDriver = Cart->HasActiveDriver();
		const bool bLocalAuth = bHasDriver ? Cart->IsLocallyControlled() : Cart->HasAuthority();
		if (!bLocalAuth)
		{
			continue;
		}

		USkeletalMeshComponent* Mesh = Cart->GetMesh();
		FBodyInstance* BI = IsValid(Mesh) ? Mesh->GetBodyInstance() : nullptr;
		if (BI == nullptr || !BI->IsInstanceSimulatingPhysics())
		{
			continue;
		}

		Chaos::FSingleParticlePhysicsProxy* Proxy = BI->GetPhysicsActor();
		if (Proxy == nullptr || Proxy->GetMarkedDeleted())
		{
			continue;
		}

		// Keep stock wheeled movement disabled defensively in case vehicle state reset occurred.
		FCupSledVisualAdapter::ConfigureCartPhysics(Cart, FrictionlessPhysMat);

		FCupSledVehicleSimPacket Packet;
		Packet.Proxy = Proxy;
		Packet.SledId = Entry.SledId;
		Packet.Config = ActiveProfile.Tuning;
		const int32 FlipCount = FMath::Min(9, static_cast<int32>(ActiveProfile.Tricks.CartFlipTricks.size()));
		Packet.NumCartFlipSpecs = FlipCount;
		for (int32 fi = 0; fi < FlipCount; ++fi)
		{
			const CupSled::Core::FCartFlipTrickDef& Def = ActiveProfile.Tricks.CartFlipTricks[fi];
			Packet.CartFlipSpecs[fi].Id = Def.Id;
			Packet.CartFlipSpecs[fi].SpinRateDegPerSec = Def.SpinRateDegPerSec;
		}
		Packet.GravityZCmPerSec2 = GravityZ;
		Packet.bHasDriver = bHasDriver;
		Packet.bSubmergedInWater = Cart->IsSubmergedInWater();
		Packet.bForceResetState = Entry.bPendingResetSimState;
		Entry.bPendingResetSimState = false;
		Packet.Input = bHasDriver ? GatherCartInput(Cart, Entry) : CupSled::Core::FSledInputState{};
		Entry.LastInput = Packet.Input;

		FCollisionQueryParams ProbeQueryParams(SCENE_QUERY_STAT(CupSledSledProbes), false);
		ProbeQueryParams.AddIgnoredActor(Cart);
		if (const AActor* Driver = Cast<AActor>(Cart->GetDriver()))
		{
			ProbeQueryParams.AddIgnoredActor(Driver);
		}
		if (IsValid(World))
		{
			for (TActorIterator<ACupSledTricksitCamBuildable> CamIt(World); CamIt; ++CamIt)
			{
				ProbeQueryParams.AddIgnoredActor(*CamIt);
			}
			for (TActorIterator<ACupSledRespawnPointBuildable> RpIt(World); RpIt; ++RpIt)
			{
				ProbeQueryParams.AddIgnoredActor(*RpIt);
			}
		}
		const FCollisionResponseParams ProbeRespParams = FCupSledSplineFinder::MakeSolidWorldResponseParams();

		BuildGroundProbes(Cart, ProbeQueryParams, ProbeRespParams, Packet.Probes);
		FMemory::Memcpy(Entry.LastProbes, Packet.Probes, sizeof(Packet.Probes));
		BuildVertProbe(Cart, Entry, ProbeQueryParams, ProbeRespParams, Packet.VertProbe);

		if (bHasDriver && ActiveProfile.Tuning.bEnableGrindTestMode && IsValid(World))
		{
			Packet.GrindSample =
			    FCupSledSplineFinder::SampleGrindSpline(World, Cart, Cart->GetActorLocation(), Cart->GetVelocity(),
			                                            Entry.LatestSimState, ActiveProfile.Tuning, Entry.GrindTrack);
		}
		else
		{
			Entry.GrindTrack.Reset();
		}

		if (CameraAdapter && bHasDriver && Cart->IsLocallyControlled())
		{
			CameraAdapter->SetLastLocalCartState(Packet.Input.bSpaceHeld, Entry.LatestSimState.bEffectivelyAirborne,
			                                     Entry.LatestSimState.bIsGrinding, Packet.Input.bMenuPauseBrake);
		}

		SimInput->Packets.Add(MoveTemp(Packet));
	}

	for (const uint32 Id : InvalidIds)
	{
		FTrackedSled* Entry = TrackedSleds.Find(Id);
		UntrackCart(Id, Entry ? Entry->Cart.Get() : nullptr, !IsValid(World) || World->bIsTearingDown);
	}
}

void UCupSledSubsystem::DrainSimOutputs()
{
	if (SimCallback == nullptr)
	{
		return;
	}

	Chaos::TSimCallbackOutputHandle<FCupSledSimOutput> OutHandle;
	while ((OutHandle = SimCallback->PopOutputData_External()))
	{
		for (const FCupSledVehicleSimResult& Res : OutHandle->Results)
		{
			FTrackedSled* Entry = TrackedSleds.Find(Res.SledId);
			if (!Entry)
			{
				continue;
			}
			Entry->LatestSimState = Res.SimState;
			Entry->LatestVisualBankDeg = Res.VisualBankAngleDeg;

			AFGWheeledVehicle* Cart = Entry->Cart.Get();
			if (IsValid(Cart))
			{
				const bool bLocalCart =
				    !IsRunningDedicatedServer() && Cart->HasActiveDriver() && Cart->IsLocallyControlled();
				const bool bSfx = ActiveProfile.Tuning.bEnableTrickAudio;
				const float SfxVol = static_cast<float>(FMath::Clamp(ActiveProfile.Tuning.SfxVolume, 0.0, 1.0));
				UWorld* World = GetWorld();

				if (bLocalCart && CameraAdapter)
				{
					if (Res.SimState.ActiveGrabTrickId != 0 &&
					    Res.SimState.ActiveGrabTrickId != Entry->PrevVisualGrabId)
					{
						CameraAdapter->TriggerCameraPunch(1.2f, -3.0f);
					}
					if (Res.SimState.ActiveGrindTrickId != 0 &&
					    Res.SimState.ActiveGrindTrickId != Entry->PrevVisualGrindId)
					{
						CameraAdapter->TriggerCameraPunch(-1.2f, -4.0f);
					}
					if (Res.SimState.ActiveCartFlipId != 0 &&
					    Res.SimState.ActiveCartFlipId != Entry->PrevVisualCartFlipId)
					{
						CameraAdapter->TriggerCameraPunch(1.4f, -3.5f);
					}
				}
				Entry->PrevVisualGrabId = Res.SimState.ActiveGrabTrickId;
				Entry->PrevVisualGrindId = Res.SimState.ActiveGrindTrickId;
				Entry->PrevVisualCartFlipId = Res.SimState.ActiveCartFlipId;

				bool bBatchHadTrick = false;
				for (const CupSled::Core::FSledTrickEvent& Ev : Res.Events)
				{
					OnTrickEvent.Broadcast(Cart, Ev);
					if (Ev.Type == CupSled::Core::ETrickEventType::GrindStart ||
					    Ev.Type == CupSled::Core::ETrickEventType::FlipMilestone ||
					    Ev.Type == CupSled::Core::ETrickEventType::CartFlipCaught)
					{
						bBatchHadTrick = true;
					}
					if (AudioAdapter && (Ev.Type == CupSled::Core::ETrickEventType::GrindEnd ||
					                     Ev.Type == CupSled::Core::ETrickEventType::Bailed))
					{
						AudioAdapter->StopGrindAudio(Cart,
						                             (bSfx && ActiveProfile.Tuning.bEnableGrindSfx) ? SfxVol : 0.0f);
					}
					if (AudioAdapter && bSfx && bLocalCart)
					{
						const FVector CartLoc = Cart->GetActorLocation();
						switch (Ev.Type)
						{
						case CupSled::Core::ETrickEventType::GrindStart:
							if (ActiveProfile.Tuning.bEnableGrindSfx)
							{
								AudioAdapter->StartGrindAudio(Cart, SfxVol);
							}
							break;
						case CupSled::Core::ETrickEventType::Landed:
							if (ActiveProfile.Tuning.bEnableLandingSfx)
							{
								const bool bDidTrickOrBigAir =
								    LocalComboState.bComboActive || bBatchHadTrick ||
								    (Ev.Frontflips + Ev.Backflips + Ev.BarrelRolls + Ev.SpinHalfTurns > 0) ||
								    (Ev.AirTimeSeconds >= 0.45);
								AudioAdapter->PlayRandomLandingCue(World, CartLoc, bDidTrickOrBigAir, SfxVol);
							}
							break;
						case CupSled::Core::ETrickEventType::Bailed:
							if (ActiveProfile.Tuning.bEnableWipeoutSfx)
							{
								AudioAdapter->PlayCueAtLocation(World, ECupSledSoundCue::WipeoutFuseBlown, CartLoc,
								                                SfxVol);
							}
							break;
						case CupSled::Core::ETrickEventType::Revert:
							if (ActiveProfile.Tuning.bEnableLandingSfx)
							{
								AudioAdapter->PlayCueAtLocation(World, ECupSledSoundCue::LandSlide, CartLoc,
								                                SfxVol * 0.75f);
							}
							break;
						default:
							break;
						}
					}

					if (bLocalCart && CameraAdapter)
					{
						switch (Ev.Type)
						{
						case CupSled::Core::ETrickEventType::OlliePop:
							CameraAdapter->TriggerCameraPunch(1.5f, -5.0f);
							break;
						case CupSled::Core::ETrickEventType::Revert:
							CameraAdapter->TriggerCameraPunch(1.2f, -4.0f);
							break;
						case CupSled::Core::ETrickEventType::GrindStart:
							CameraAdapter->TriggerCameraPunch(-2.0f, -8.0f);
							break;
						case CupSled::Core::ETrickEventType::FlipMilestone:
						case CupSled::Core::ETrickEventType::CartFlipCaught:
							CameraAdapter->TriggerCameraPunch(2.4f, -6.0f);
							break;
						case CupSled::Core::ETrickEventType::Landed:
							CameraAdapter->TriggerCameraPunch(
							    Ev.LandingQuality == CupSled::Core::ELandingQuality::Sketchy ? -2.2f : 1.5f, -8.0f);
							break;
						default:
							break;
						}
					}

					if (Ev.Type == CupSled::Core::ETrickEventType::Bailed && Cart->HasActiveDriver())
					{
						if (VisualAdapter && !IsRunningDedicatedServer())
						{
							VisualAdapter->RestoreDriverPoseForCart(Cart);
						}
						if (bLocalCart && CameraAdapter)
						{
							CameraAdapter->SyncControllerToLastCamera(Cart);
						}
						const float WipeDur = static_cast<float>(ActiveProfile.Tuning.WipeoutDurationSec);
						if (Cart->HasAuthority())
						{
							TriggerRagdollWipeoutOnAuthority(Cart, Cart->GetVelocity(), WipeDur);
						}
						else if (Cart->IsLocallyControlled())
						{
							if (IsValid(World))
							{
								for (TActorIterator<ACupSledPlayerBridgeActor> BridgeIt(World); BridgeIt; ++BridgeIt)
								{
									ACupSledPlayerBridgeActor* Bridge = *BridgeIt;
									if (IsValid(Bridge) && !Bridge->IsActorBeingDestroyed())
									{
										if (const AController* OwnerCtrl = Cast<AController>(Bridge->GetOwner());
										    IsValid(OwnerCtrl) && OwnerCtrl->IsLocalController())
										{
											Bridge->Server_TriggerWipeoutRagdoll(Cart, Cart->GetVelocity(), WipeDur);
											break;
										}
									}
								}
							}
						}
					}
				}

				if (bLocalCart)
				{
					if (LocalComboCart.Get() != Cart)
					{
						LocalComboCart = Cart;
						LocalComboState = CupSled::Core::FSledComboState{};
						LocalTricksitTracker.Reset();
					}
					LocalComboState.SwitchBonusMultiplier = ActiveProfile.Tuning.SwitchTrickBonusMultiplier;
					std::vector<CupSled::Core::FSledTrickEvent> EvVec;
					EvVec.reserve(Res.Events.Num());
					for (const CupSled::Core::FSledTrickEvent& Ev : Res.Events)
					{
						EvVec.push_back(Ev);
					}
					LocalComboState.GraceMaxSec = ActiveProfile.Tuning.ComboGraceSec;
					CupSled::Core::StepSledCombo(Res.SimState, EvVec, static_cast<double>(Res.SimDt), LocalComboState,
					                             &ActiveProfile.Tricks);
				}
			}
		}
	}
}

namespace
{
void FillProbeHitFromResult(const FHitResult& Hit, CupSled::Core::FSledGroundProbe& OutHit)
{
	OutHit.bHit = true;
	OutHit.VertKind = FCupSledSplineFinder::ClassifyVertSurfaceHit(Hit);
	OutHit.HitPoint = {Hit.ImpactPoint.X, Hit.ImpactPoint.Y, Hit.ImpactPoint.Z};
	OutHit.HitNormal = {Hit.ImpactNormal.X, Hit.ImpactNormal.Y, Hit.ImpactNormal.Z};
	OutHit.HitDistanceCm = Hit.Distance;
}
} // namespace

void UCupSledSubsystem::BuildGroundProbes(AFGWheeledVehicle* Cart, const FCollisionQueryParams& QueryParams,
                                          const FCollisionResponseParams& ResponseParams,
                                          CupSled::Core::FSledGroundProbe OutProbes[5]) const
{
	CupSled::Core::DVec3 Anchors[5];
	CupSled::Core::DefaultProbeLocalAnchors(Anchors);

	const UWorld* World = GetWorld();
	if (!IsValid(World) || !IsValid(Cart))
	{
		for (int32 i = 0; i < 5; ++i)
		{
			OutProbes[i].LocalAnchor = Anchors[i];
			OutProbes[i].bHit = false;
			OutProbes[i].VertKind = CupSled::Core::EVertSurfaceKind::None;
		}
		return;
	}

	const FTransform CartTx = Cart->GetActorTransform();
	const FVector CartFwd = CartTx.GetUnitAxis(EAxis::X);
	const FVector CartUp = CartTx.GetUnitAxis(EAxis::Z);
	const double SpeedSq = Cart->GetVelocity().SizeSquared();
	const uint32* FoundId = CartToIdMap.Find(Cart);
	const FTrackedSled* FoundEntry = FoundId ? TrackedSleds.Find(*FoundId) : nullptr;
	const FVector SmoothedN(FoundEntry ? FoundEntry->LatestSimState.SmoothedGroundNormal.X : 0.0,
	                        FoundEntry ? FoundEntry->LatestSimState.SmoothedGroundNormal.Y : 0.0,
	                        FoundEntry ? FoundEntry->LatestSimState.SmoothedGroundNormal.Z : 1.0);
	const FVector SafeSmoothedN = SmoothedN.GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
	const bool bPrevOnVert =
	    ActiveProfile.Tuning.bEnableVertRampSnap && FoundEntry != nullptr && FoundEntry->LatestSimState.bOnVertRamp;
	const bool bPrevInVertAir =
	    ActiveProfile.Tuning.bEnableVertRampSnap && FoundEntry != nullptr && FoundEntry->LatestSimState.bInVertAir;
	const bool bUpsideDown = CupSled::Core::IsSledUpsideDownOnGround(
	    {CartUp.X, CartUp.Y, CartUp.Z}, {SafeSmoothedN.X, SafeSmoothedN.Y, SafeSmoothedN.Z}, bPrevOnVert,
	    bPrevInVertAir);
	const bool bOnVertRamp = !bUpsideDown && bPrevOnVert;
	const bool bVertAirSweep = !bUpsideDown && ActiveProfile.Tuning.bEnableVertRampSnap && bPrevInVertAir;
	const FVector VertInward = FVector(FoundEntry ? FoundEntry->LatestSimState.VertWallNormal.X : 1.0,
	                                   FoundEntry ? FoundEntry->LatestSimState.VertWallNormal.Y : 0.0, 0.0)
	                               .GetSafeNormal(UE_SMALL_NUMBER, FVector::ForwardVector);
	FVector SweepDir = -CartUp;
	if (bUpsideDown || bVertAirSweep)
	{
		SweepDir = -FVector::UpVector;
	}
	else if (bOnVertRamp)
	{
		SweepDir = -SafeSmoothedN;
	}
	FVector NoseSweepDir = SweepDir;
	if (!bUpsideDown && ActiveProfile.Tuning.bEnableVertRampSnap)
	{
		if (bVertAirSweep)
		{
			NoseSweepDir = (-VertInward * 0.65 - FVector::UpVector * 0.75).GetSafeNormal();
		}
		else if (bOnVertRamp)
		{
			NoseSweepDir = (-SafeSmoothedN * 0.85 + CartFwd * 0.35).GetSafeNormal();
		}
		else if (SmoothedN.Z < 0.90 && SpeedSq > (300.0 * 300.0))
		{
			NoseSweepDir = (-CartUp * 0.80 + CartFwd * 0.45).GetSafeNormal();
		}
		else if (SpeedSq > (450.0 * 450.0))
		{
			NoseSweepDir = (-CartUp + CartFwd * 0.28).GetSafeNormal();
		}
	}
	const float ProbeLenScale = bVertAirSweep ? 1.50f : (bOnVertRamp ? 1.35f : 1.0f);
	const float ProbeLen = static_cast<float>(ActiveProfile.Tuning.ProbeLengthCm) * ProbeLenScale;
	const float SphereRadius = static_cast<float>(ActiveProfile.Tuning.ProbeSphereRadiusCm);

	for (int32 i = 0; i < 5; ++i)
	{
		OutProbes[i].LocalAnchor = Anchors[i];
		OutProbes[i].bHit = false;
		OutProbes[i].VertKind = CupSled::Core::EVertSurfaceKind::None;

		const FVector AnchorWorld = bUpsideDown
		                                ? (Cart->GetActorLocation() + FVector(0.0, 0.0, 28.0))
		                                : CartTx.TransformPosition(FVector(Anchors[i].X, Anchors[i].Y, Anchors[i].Z));
		const FVector UseSweepDir = (i == 4) ? NoseSweepDir : SweepDir;
		const FVector SweepEnd = AnchorWorld + UseSweepDir * ProbeLen;

		FHitResult Hit;
		if (World->SweepSingleByChannel(Hit, AnchorWorld, SweepEnd, FQuat::Identity, ECC_Vehicle,
		                                FCollisionShape::MakeSphere(SphereRadius), QueryParams, ResponseParams))
		{
			FillProbeHitFromResult(Hit, OutProbes[i]);
		}
	}
}

void UCupSledSubsystem::BuildVertProbe(AFGWheeledVehicle* Cart, const FTrackedSled& Entry,
                                       const FCollisionQueryParams& QueryParams,
                                       const FCollisionResponseParams& ResponseParams,
                                       CupSled::Core::FSledVertProbe& OutVertProbe) const
{
	OutVertProbe = CupSled::Core::FSledVertProbe{};
	const UWorld* World = GetWorld();
	if (!IsValid(World) || !IsValid(Cart) || !ActiveProfile.Tuning.bEnableVertRampSnap)
	{
		return;
	}

	OutVertProbe.bValid = true;
	const FCollisionShape SphereShape = FCollisionShape::MakeSphere(14.0f);

	const FVector CartLoc = Cart->GetActorLocation();
	const FVector CartUp =
	    Cart->GetActorTransform().GetUnitAxis(EAxis::Z).GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
	const FVector CartFwd =
	    Cart->GetActorTransform().GetUnitAxis(EAxis::X).GetSafeNormal(UE_SMALL_NUMBER, FVector::ForwardVector);
	const FVector Vel = Cart->GetVelocity();
	const FVector VertInward =
	    FVector(Entry.LatestSimState.VertWallNormal.X, Entry.LatestSimState.VertWallNormal.Y, 0.0)
	        .GetSafeNormal(UE_SMALL_NUMBER, FVector::ForwardVector);

	auto DoVertSweep = [&](const FVector& Start, const FVector& Dir, float LenCm,
	                       CupSled::Core::FSledGroundProbe& OutHit) -> bool
	{
		FHitResult Hit;
		if (World->SweepSingleByChannel(Hit, Start, Start + Dir * LenCm, FQuat::Identity, ECC_Vehicle, SphereShape,
		                                QueryParams, ResponseParams))
		{
			FillProbeHitFromResult(Hit, OutHit);
			return true;
		}
		return false;
	};

	if (Entry.LatestSimState.bOnVertRamp)
	{
		const FVector CurveN = FVector(Entry.LatestSimState.VertCurveNormal.X, Entry.LatestSimState.VertCurveNormal.Y,
		                               Entry.LatestSimState.VertCurveNormal.Z)
		                           .GetSafeNormal(UE_SMALL_NUMBER, CartUp);
		FVector CurveUpTan = FVector::VectorPlaneProject(FVector::UpVector, CurveN).GetSafeNormal();
		if (CurveUpTan.IsNearlyZero())
		{
			CurveUpTan = (-VertInward).GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
		}

		DoVertSweep(CartLoc + CurveN * 42.0, -CurveN, 155.0f, OutVertProbe.CenterHit);

		const FVector AheadDir = Entry.LatestSimState.bVertDescending ? -CurveUpTan : CurveUpTan;
		const FVector AheadStart = CartLoc + AheadDir * 72.0 + CurveN * 48.0;
		const FVector AheadSweepDir = Entry.LatestSimState.bVertDescending
		                                  ? (-CurveN * 0.80 - FVector::UpVector * 0.20).GetSafeNormal()
		                                  : -CurveN;
		DoVertSweep(AheadStart, AheadSweepDir, 160.0f, OutVertProbe.AheadHit);
	}
	else if (Entry.LatestSimState.bInVertAir)
	{
		if (Vel.Z < 20.0)
		{
			const FVector CenterDir = (-VertInward * 0.72 - FVector::UpVector * 0.69).GetSafeNormal();
			if (!DoVertSweep(CartLoc + VertInward * 25.0 + FVector(0.0, 0.0, 25.0), CenterDir, 195.0f,
			                 OutVertProbe.CenterHit))
			{
				DoVertSweep(CartLoc + FVector(0.0, 0.0, 25.0), -FVector::UpVector, 160.0f, OutVertProbe.CenterHit);
			}
			const FVector AheadDir = (-VertInward * 0.80 - FVector::UpVector * 0.60).GetSafeNormal();
			DoVertSweep(CartLoc - FVector(0.0, 0.0, 35.0), AheadDir, 195.0f, OutVertProbe.AheadHit);
		}
	}
	else
	{
		DoVertSweep(CartLoc + CartUp * 35.0, -CartUp, 120.0f, OutVertProbe.CenterHit);

		const FVector VelHoriz(Vel.X, Vel.Y, 0.0);
		const FVector TravelDir =
		    (VelHoriz.SizeSquared() > 2500.0)
		        ? VelHoriz.GetSafeNormal()
		        : FVector(CartFwd.X, CartFwd.Y, 0.0).GetSafeNormal(UE_SMALL_NUMBER, FVector::ForwardVector);
		const FVector AheadStart = CartLoc + TravelDir * 55.0 + FVector(0.0, 0.0, 38.0);
		const FVector AheadSweepDir = (-FVector::UpVector * 0.72 + TravelDir * 0.69).GetSafeNormal();
		DoVertSweep(AheadStart, AheadSweepDir, 120.0f, OutVertProbe.AheadHit);
	}
}

CupSled::Core::FSledInputState UCupSledSubsystem::GatherCartInput(AFGWheeledVehicle* Cart, FTrackedSled& Entry)
{
	CupSled::Core::FSledInputState Out;
	if (!IsValid(Cart) || !Cart->IsLocallyControlled())
	{
		Entry.bWasSpaceHeld = false;
		bWasLocalGrabHeld = false;
		bWasLocalFlipHeld = false;
		bWasLocalGrindHeld = false;
		GrabMouseAccum = FVector2D::ZeroVector;
		FlipMouseAccum = FVector2D::ZeroVector;
		GrindMouseAccum = FVector2D::ZeroVector;
		CupSled::Core::ResetRevertCircleGesture(RevertGestureState);
		PendingRevertDir = 0;
		return Out;
	}

	AFGPlayerController* FGPC = Cast<AFGPlayerController>(Cart->GetController());
	if (!IsValid(FGPC))
	{
		Entry.bWasSpaceHeld = false;
		bWasLocalGrabHeld = false;
		bWasLocalFlipHeld = false;
		bWasLocalGrindHeld = false;
		GrabMouseAccum = FVector2D::ZeroVector;
		FlipMouseAccum = FVector2D::ZeroVector;
		GrindMouseAccum = FVector2D::ZeroVector;
		CupSled::Core::ResetRevertCircleGesture(RevertGestureState);
		PendingRevertDir = 0;
		return Out;
	}
	UFGGameUI* GameUI = FGPC->GetGameUI();
	const bool bEditorKeyboardBusy = IsLiveEditorOpen() && IsLiveEditorTakingKeyboardInput();
	const bool bUIOpen = FGPC->IsPauseMenuOpen() || (FGPC->bShowMouseCursor && !IsLiveEditorOpen()) ||
	                     FGPC->IsMoveInputIgnored() || IsTricksitEditorOpen() || IsRespawnEditorOpen() ||
	                     bEditorKeyboardBusy || (IsValid(GameUI) && GameUI->HasActiveInteractWidget()) ||
	                     (IsValid(GetWorld()) && GetWorld()->IsPaused());

	if (bUIOpen)
	{
		Entry.bWasSpaceHeld = false;
		Entry.bPendingCancelWipeout = false;
		bWasLocalGrabHeld = false;
		bWasLocalFlipHeld = false;
		bWasLocalGrindHeld = false;
		GrabMouseAccum = FVector2D::ZeroVector;
		FlipMouseAccum = FVector2D::ZeroVector;
		GrindMouseAccum = FVector2D::ZeroVector;
		CupSled::Core::ResetRevertCircleGesture(RevertGestureState);
		PendingRevertDir = 0;
		Out.bMenuPauseBrake = true;
		if (UFGWheeledVehicleMovementComponent* Move = Cart->GetVehicleMovementComponent())
		{
			Move->SetThrottleInput(0.0f);
			Move->SetSteeringInput(0.0f);
			Move->SetBrakeInput(0.0f);
		}
		return Out;
	}

	FCupSledVehicleAccess::ClearHonkStatus(Cart);

	if (UFGWheeledVehicleMovementComponent* Move = Cart->GetVehicleMovementComponent())
	{
		Move->SetThrottleInput(0.0f);
		Move->SetSteeringInput(0.0f);
		Move->SetBrakeInput(0.0f);
	}

	// Read raw keys directly instead of Chaos movement state so reversing / bReverseAsBrake
	// never injects phantom brake input when holding Space in the air.
	Out.Throttle = (ResolvedKeys.ThrottleFwd.IsValid() && FGPC->IsInputKeyDown(ResolvedKeys.ThrottleFwd)) ? 1.0 : 0.0;
	Out.Brake = (ResolvedKeys.BrakeBack.IsValid() && FGPC->IsInputKeyDown(ResolvedKeys.BrakeBack)) ? 1.0 : 0.0;
	if ((ResolvedKeys.SteerLeft.IsValid() && FGPC->IsInputKeyDown(ResolvedKeys.SteerLeft)) ||
	    (ResolvedKeys.SteerRight.IsValid() && FGPC->IsInputKeyDown(ResolvedKeys.SteerRight)))
	{
		const double R =
		    (ResolvedKeys.SteerRight.IsValid() && FGPC->IsInputKeyDown(ResolvedKeys.SteerRight)) ? 1.0 : 0.0;
		const double L = (ResolvedKeys.SteerLeft.IsValid() && FGPC->IsInputKeyDown(ResolvedKeys.SteerLeft)) ? 1.0 : 0.0;
		Out.Steer = R - L;
	}
	Out.bSpaceHeld = ResolvedKeys.Ollie.IsValid() && FGPC->IsInputKeyDown(ResolvedKeys.Ollie);
	Out.bSpaceJustPressed = Out.bSpaceHeld && !Entry.bWasSpaceHeld;
	Entry.bWasSpaceHeld = Out.bSpaceHeld;

	const double YawRight =
	    (ResolvedKeys.AirYawRight.IsValid() && FGPC->IsInputKeyDown(ResolvedKeys.AirYawRight)) ? 1.0 : 0.0;
	const double YawLeft =
	    (ResolvedKeys.AirYawLeft.IsValid() && FGPC->IsInputKeyDown(ResolvedKeys.AirYawLeft)) ? 1.0 : 0.0;
	Out.YawInputQE = YawRight - YawLeft;

	Out.bBarrelRollHeld = ResolvedKeys.BarrelRoll.IsValid() && FGPC->IsInputKeyDown(ResolvedKeys.BarrelRoll);

	const bool bEditorHovered = IsLiveEditorHovered();

	// Hold Ctrl (+ optional Mouse direction): Grind-ready + 9-way grind stance without clicking.
	const bool bGrindKeyDown = FCupSledCameraAdapter::IsModifierKeyDown(FGPC, ResolvedKeys.GrindReady);
	Out.bGrindReadyHeld = bGrindKeyDown;

	if (!bGrindKeyDown || (!Entry.LatestSimState.bEffectivelyAirborne && !Entry.LatestSimState.bIsGrinding) ||
	    Entry.LatestSimState.bIsWipedOut)
	{
		GrindMouseAccum = FVector2D::ZeroVector;
	}
	bWasLocalGrindHeld = bGrindKeyDown;

	if (Out.bGrindReadyHeld)
	{
		const CupSled::Core::EMouseDir8 GrindMouseDir =
		    CupSled::Core::ClassifyMouseGrabDirection(GrindMouseAccum.X, GrindMouseAccum.Y, 12.0);
		CupSled::Core::EGrindDir9 GDir = CupSled::Core::MapMouseDir8ToGrindDir9(GrindMouseDir);
		if (GDir == CupSled::Core::EGrindDir9::Neutral &&
		    (FMath::Abs(Out.Throttle - Out.Brake) > 0.1 || FMath::Abs(Out.Steer) > 0.1))
		{
			GDir = CupSled::Core::ClassifyGrindDirection(Out.Throttle, Out.Brake, Out.Steer);
		}
		if (const CupSled::Core::FGrindTrickDef* Grind = CupSled::Core::FindGrindTrickByDir(ActiveProfile.Tricks, GDir))
		{
			Out.RequestedGrindTrickId = Grind->Id;
		}
	}

	// Grab Modifier (default C + Mouse direction, no click needed)
	const bool bGrabKeyDown = FCupSledCameraAdapter::IsModifierKeyDown(FGPC, ResolvedKeys.GrabModifier);
	const bool bGrabDown = !bExternalAimMode && bGrabKeyDown && !bEditorHovered;
	const bool bCanGrab = bGrabDown && Entry.LatestSimState.bEffectivelyAirborne && !Entry.LatestSimState.bIsGrinding &&
	                      !Entry.LatestSimState.bIsWipedOut;

	if (!bCanGrab)
	{
		GrabMouseAccum = FVector2D::ZeroVector;
	}
	bWasLocalGrabHeld = bCanGrab;

	Out.bGrabHeld = bGrabDown;
	if (bCanGrab)
	{
		const CupSled::Core::EMouseDir8 Dir =
		    CupSled::Core::ClassifyMouseGrabDirection(GrabMouseAccum.X, GrabMouseAccum.Y, 12.0);
		if (const CupSled::Core::FGrabTrickDef* Grab = CupSled::Core::FindGrabTrickByDir(ActiveProfile.Tricks, Dir))
		{
			Out.RequestedGrabTrickId = Grab->Id;
		}
	}

	// Mouse Click (LMB) + Mouse direction: Cart Flip tricks (Kickflip, Pop Shuv-It, 360 Flip) + release to Catch.
	const bool bFlipKeyDown =
	    (ResolvedKeys.FlipTrickModifier.IsValid() && FGPC->IsInputKeyDown(ResolvedKeys.FlipTrickModifier));
	const bool bFlipDown = !bExternalAimMode && bFlipKeyDown && !bEditorHovered;
	const bool bCanCartFlip = bFlipDown && Entry.LatestSimState.bEffectivelyAirborne &&
	                          !Entry.LatestSimState.bIsGrinding && !Entry.LatestSimState.bIsWipedOut;

	if (!bCanCartFlip)
	{
		FlipMouseAccum = FVector2D::ZeroVector;
	}
	bWasLocalFlipHeld = bCanCartFlip;

	Out.bFlipTrickHeld = bFlipDown;
	if (bCanCartFlip)
	{
		const CupSled::Core::EMouseDir8 Dir =
		    CupSled::Core::ClassifyMouseGrabDirection(FlipMouseAccum.X, FlipMouseAccum.Y, 12.0);
		if (const CupSled::Core::FCartFlipTrickDef* CartFlip =
		        CupSled::Core::FindCartFlipTrickByDir(ActiveProfile.Tricks, Dir))
		{
			Out.RequestedCartFlipId = CartFlip->Id;
		}
	}

	const bool bCanGroundRevert = bFlipDown && !Entry.LatestSimState.bEffectivelyAirborne &&
	                              !Entry.LatestSimState.bIsGrinding && !Entry.LatestSimState.bIsWipedOut;
	if (!bCanGroundRevert)
	{
		CupSled::Core::ResetRevertCircleGesture(RevertGestureState);
		PendingRevertDir = 0;
	}
	else if (PendingRevertDir != 0)
	{
		Out.RequestedRevertDir = PendingRevertDir;
		PendingRevertDir = 0;
	}

	// Lean Forward / Pump / Vert Deck Air-Out (default Shift): speed up downhill, stomp small humps, or step over quarter-pipe lips.
	Out.bLeanForwardHeld = FCupSledCameraAdapter::IsModifierKeyDown(FGPC, ResolvedKeys.LeanForward);
	Out.bCancelWipeoutJustPressed = Entry.bPendingCancelWipeout;
	Entry.bPendingCancelWipeout = false;

	return Out;
}

void UCupSledSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	EnsurePhysicsHooks();
	EnsureNetConfigActor();
	EnsurePlayerBridges();
	DrainSimOutputs();
	TickRagdollWipeouts(DeltaTime);
	for (auto& Pair : TrackedSleds)
	{
		FTrackedSled& Entry = Pair.Value;
		AFGWheeledVehicle* Cart = Entry.Cart.Get();
		if (!Entry.bFoldAnimationSkipped && IsValid(Cart) && !Cart->IsActorBeingDestroyed() &&
		    Cart->HasActorBegunPlay())
		{
			FCupSledVisualAdapter::SkipCartFoldAnimation(Cart);
			Entry.bFoldAnimationSkipped = true;
		}
	}
	UpdatePlayerCheckpointsOnAuthority();
	TickPersonalSledsOnAuthority();
	TickOfflineCleanupOnAuthority(DeltaTime);

	if (IsRunningDedicatedServer())
	{
		return;
	}

	if (bPlaytestNotesDirty)
	{
		PlaytestNotesAutoSaveTimerSec -= FMath::Max(DeltaTime, 0.0f);
		if (PlaytestNotesAutoSaveTimerSec <= 0.0f)
		{
			FString NotesMsg;
			SavePlaytestNotesToDisk(NotesMsg);
		}
	}

	CupSled::Core::DecayRevertCircleGesture(RevertGestureState, static_cast<double>(DeltaTime));
	EnsureHUDWidget();

	UWorld* World = GetWorld();
	if (!IsValid(World) || World->bIsTearingDown)
	{
		return;
	}

#if CUPSLED_ENABLE_LIVE_EDITOR
	if (!World->GetMapName().Contains(TEXT("Menu"), ESearchCase::IgnoreCase))
	{
		AFGPlayerController* FGPC = Cast<AFGPlayerController>(World->GetFirstPlayerController());
		if (IsValid(FGPC))
		{
			UFGGameUI* GameUI = FGPC->GetGameUI();
			const bool bPauseOrOtherUI = FGPC->IsPauseMenuOpen() || IsTricksitEditorOpen() || IsRespawnEditorOpen() ||
			                             (IsValid(GameUI) && GameUI->HasActiveInteractWidget());
			if (bPauseOrOtherUI)
			{
				if (IsLiveEditorOpen())
				{
					CloseLiveEditor();
				}
				bWasToggleEditorKeyDown = false;
			}
			else if (!IsLiveEditorCapturingKeybind() && !IsLiveEditorTakingKeyboardInput())
			{
				const FKey ToggleKey = ResolvedKeys.ToggleEditor.IsValid() ? ResolvedKeys.ToggleEditor : EKeys::F7;
				const bool bToggleDown = FGPC->IsInputKeyDown(ToggleKey);
				if (bToggleDown && !bWasToggleEditorKeyDown)
				{
					ToggleLiveEditor();
				}
				bWasToggleEditorKeyDown = bToggleDown;
			}
			else
			{
				bWasToggleEditorKeyDown = false;
			}
		}
	}
#endif

	// Collect replicated remote player trick states and locate local player's bridge actor.
	ACupSledPlayerBridgeActor* LocalOwnedBridge = nullptr;
	TMap<AFGWheeledVehicle*, FCupSledRepTrickState> RemoteTrickStates;
	TSet<const AFGCharacterPlayer*> RemoteCarryingPlayers;
	for (TActorIterator<ACupSledPlayerBridgeActor> BridgeIt(World); BridgeIt; ++BridgeIt)
	{
		ACupSledPlayerBridgeActor* Bridge = *BridgeIt;
		if (!IsValid(Bridge) || Bridge->IsActorBeingDestroyed())
		{
			continue;
		}
		const AController* OwnerCtrl = Cast<AController>(Bridge->GetOwner());
		if (IsValid(OwnerCtrl) && OwnerCtrl->IsLocalController())
		{
			LocalOwnedBridge = Bridge;
		}
		else
		{
			const FCupSledRepTrickState& Rep = Bridge->GetRepTrickState();
			if (IsValid(Rep.Cart))
			{
				RemoteTrickStates.Add(Rep.Cart.Get(), Rep);
			}
			else if ((Rep.Flags & 16) != 0 && IsValid(Rep.OnFootCharacter))
			{
				RemoteCarryingPlayers.Add(Rep.OnFootCharacter.Get());
			}
		}
	}

	AFGWheeledVehicle* LocalCart = nullptr;
	FTrackedSled* MutableLocalEntry = nullptr;
	for (auto& Pair : TrackedSleds)
	{
		FTrackedSled& Entry = Pair.Value;
		AFGWheeledVehicle* Cart = Entry.Cart.Get();
		if (IsValid(Cart) && !Cart->IsActorBeingDestroyed() && Cart->HasActiveDriver() && Cart->IsLocallyControlled())
		{
			LocalCart = Cart;
			MutableLocalEntry = &Entry;
			break;
		}
	}
	const FTrackedSled* LocalEntry = MutableLocalEntry;

#if !UE_SERVER
	// Keep 1P Zipline grind loop in lockstep with sim state so client SFX never sticks or drops.
	if (AudioAdapter && !IsRunningDedicatedServer())
	{
		const bool bShouldGrindAudio = IsValid(LocalCart) && LocalEntry != nullptr &&
		                               LocalEntry->LatestSimState.bIsGrinding &&
		                               ActiveProfile.Tuning.bEnableTrickAudio && ActiveProfile.Tuning.bEnableGrindSfx;
		const float SfxVol = static_cast<float>(ActiveProfile.Tuning.SfxVolume);
		AudioAdapter->StopGrindAudioExcept(bShouldGrindAudio ? LocalCart : nullptr, SfxVol);
		if (bShouldGrindAudio && !AudioAdapter->HasActiveGrindLoop(LocalCart))
		{
			AudioAdapter->StartGrindAudio(LocalCart, SfxVol);
		}
	}

	if (!World->GetMapName().Contains(TEXT("Menu"), ESearchCase::IgnoreCase))
	{
		AFGPlayerController* LocalFGPC = Cast<AFGPlayerController>(World->GetFirstPlayerController());
		UFGGameUI* LocalGameUI = IsValid(LocalFGPC) ? LocalFGPC->GetGameUI() : nullptr;
		const bool bUIBlockingInput = !IsValid(LocalFGPC) || LocalFGPC->IsPauseMenuOpen() ||
		                              LocalFGPC->bShowMouseCursor || IsTricksitEditorOpen() || IsRespawnEditorOpen() ||
		                              (IsValid(LocalGameUI) && LocalGameUI->HasActiveInteractWidget()) ||
		                              IsLiveEditorTakingKeyboardInput() || IsLiveEditorCapturingKeybind();
		AFGCharacterPlayer* LocalInputChar =
		    IsValid(LocalFGPC) ? Cast<AFGCharacterPlayer>(LocalFGPC->GetCharacter()) : nullptr;
		if (!IsValid(LocalInputChar) && IsValid(LocalFGPC))
		{
			LocalInputChar = Cast<AFGCharacterPlayer>(LocalFGPC->GetPawn());
		}
		const bool bLocalInWipeout =
		    (IsValid(LocalCart) && LocalEntry != nullptr && LocalEntry->LatestSimState.bIsWipedOut) ||
		    (IsValid(LocalInputChar) &&
		     (LocalInputChar->IsRagdolled() || IsDriverInActiveRagdollWipeout(LocalInputChar)));
		if (QuickMountCooldownSec > 0.0f)
		{
			QuickMountCooldownSec = FMath::Max(0.0f, QuickMountCooldownSec - FMath::Max(DeltaTime, 0.0f));
		}
		const FKey MountKey = ResolvedKeys.QuickMountSled.IsValid() ? ResolvedKeys.QuickMountSled : EKeys::E;
		const bool bOnSledHandledByLeaveHook = IsValid(LocalCart) && (MountKey == EKeys::E);
		const bool bOnFootCanMount = !IsValid(LocalCart) && IsValid(LocalInputChar) &&
		                             !LocalInputChar->IsBuildGunEquipped() &&
		                             (!IsValid(LocalInputChar->GetBestUsableActor()) || bLocalInWipeout);
		const bool bAllowQuickMount =
		    !bUIBlockingInput && !bOnSledHandledByLeaveHook && (IsValid(LocalCart) || bOnFootCanMount);
		const bool bRawMountDown = IsValid(LocalFGPC) && FCupSledCameraAdapter::IsModifierKeyDown(LocalFGPC, MountKey);
		if (bAllowQuickMount && QuickMountCooldownSec <= 0.0f && bRawMountDown && !bWasQuickMountKeyDown)
		{
			RequestQuickMountOrStowSled();
		}
		bWasQuickMountKeyDown = bRawMountDown || (QuickMountCooldownSec > 0.20f);

		const FKey RespawnKey = ResolvedKeys.QuickRespawn.IsValid() ? ResolvedKeys.QuickRespawn : EKeys::R;
		const bool bRawRespawnDown =
		    IsValid(LocalFGPC) && FCupSledCameraAdapter::IsModifierKeyDown(LocalFGPC, RespawnKey);
		const bool bCanRespawnOnFoot = !IsValid(LocalCart) && IsValid(LocalInputChar) &&
		                               !LocalInputChar->IsBuildGunEquipped() &&
		                               LocalInputChar->GetActiveEquipments().Num() == 0;
		const bool bCanRespawnKey = !bUIBlockingInput && HasCachedRespawnPoints(DeltaTime) &&
		                            (IsValid(LocalCart) || bLocalInWipeout || bCanRespawnOnFoot);
		if (!bCanRespawnKey)
		{
			bRespawnKeyHeld = false;
			bRespawnHoldFired = false;
			RespawnHoldSec = 0.0f;
		}
		else if (bRawRespawnDown)
		{
			if (!bRespawnKeyHeld && !bWasRespawnKeyDown)
			{
				bRespawnKeyHeld = true;
				bRespawnHoldFired = false;
				RespawnHoldSec = 0.0f;
			}
			else if (bRespawnKeyHeld && !bRespawnHoldFired)
			{
				RespawnHoldSec += FMath::Max(DeltaTime, 0.0f);
				if (RespawnHoldSec >= kRespawnHoldSummitThresholdSec)
				{
					bRespawnHoldFired = true;
					RequestRespawn(true);
				}
			}
		}
		else if (bRespawnKeyHeld)
		{
			if (!bRespawnHoldFired)
			{
				RequestRespawn(false);
			}
			bRespawnKeyHeld = false;
			bRespawnHoldFired = false;
			RespawnHoldSec = 0.0f;
		}
		bWasRespawnKeyDown = bRawRespawnDown;

		const bool bAllowTagTrace = IsDevMenuUnlocked() && !bUIBlockingInput && !IsValid(LocalCart) &&
		                            IsValid(LocalFGPC) && IsValid(LocalInputChar);
		auto DispatchTagTrace = [&](bool bIsVertTag)
		{
			FVector CamLoc = FVector::ZeroVector;
			FRotator CamRot = FRotator::ZeroRotator;
			LocalFGPC->GetPlayerViewPoint(CamLoc, CamRot);
			const FVector TraceStart = CamLoc;
			const FVector TraceEnd = CamLoc + CamRot.Vector() * 3000.0;
			if (LocalFGPC->HasAuthority())
			{
				if (bIsVertTag)
				{
					ToggleVertTagOnAuthority(LocalInputChar, TraceStart, TraceEnd);
				}
				else
				{
					ToggleGrindTagOnAuthority(LocalInputChar, TraceStart, TraceEnd);
				}
			}
			else if (IsValid(LocalOwnedBridge))
			{
				if (bIsVertTag)
				{
					LocalOwnedBridge->Server_ToggleVertTag(TraceStart, TraceEnd);
				}
				else
				{
					LocalOwnedBridge->Server_ToggleGrindTag(TraceStart, TraceEnd);
				}
			}
		};

		const FKey TagKey = ResolvedKeys.ToggleGrindTag.IsValid() ? ResolvedKeys.ToggleGrindTag : EKeys::Z;
		const bool bTagDown = bAllowTagTrace && FCupSledCameraAdapter::IsModifierKeyDown(LocalFGPC, TagKey);
		if (bTagDown && !bWasToggleGrindTagKeyDown)
		{
			DispatchTagTrace(false);
		}
		bWasToggleGrindTagKeyDown = bTagDown;
		if (GrindTagFlashTimerSec > 0.0f)
		{
			GrindTagFlashTimerSec = FMath::Max(0.0f, GrindTagFlashTimerSec - FMath::Max(DeltaTime, 0.0f));
		}

		const FKey VertTagKey = ResolvedKeys.ToggleVertTag.IsValid() ? ResolvedKeys.ToggleVertTag : EKeys::G;
		const bool bVertTagDown = bAllowTagTrace && FCupSledCameraAdapter::IsModifierKeyDown(LocalFGPC, VertTagKey);
		if (bVertTagDown && !bWasToggleVertTagKeyDown)
		{
			DispatchTagTrace(true);
		}
		bWasToggleVertTagKeyDown = bVertTagDown;
		if (VertTagFlashTimerSec > 0.0f)
		{
			VertTagFlashTimerSec = FMath::Max(0.0f, VertTagFlashTimerSec - FMath::Max(DeltaTime, 0.0f));
		}

		const bool bBlockingToggleControls = !IsValid(LocalFGPC) || LocalFGPC->IsPauseMenuOpen() ||
		                                     (LocalFGPC->bShowMouseCursor && !IsLiveEditorOpen()) ||
		                                     IsTricksitEditorOpen() || IsRespawnEditorOpen() ||
		                                     (IsValid(LocalGameUI) && LocalGameUI->HasActiveInteractWidget()) ||
		                                     IsLiveEditorTakingKeyboardInput() || IsLiveEditorCapturingKeybind();
		const FKey ToggleControlsKey =
		    ResolvedKeys.ToggleControlsHints.IsValid() ? ResolvedKeys.ToggleControlsHints : EKeys::F6;
		const bool bToggleControlsDown =
		    !bBlockingToggleControls && FCupSledCameraAdapter::IsModifierKeyDown(LocalFGPC, ToggleControlsKey);
		if (bToggleControlsDown && !bWasToggleControlsKeyDown)
		{
			ActiveProfile.HudStyle.bShowControlsOverlay = !ActiveProfile.HudStyle.bShowControlsOverlay;
			NotifyHudStyleModified();
		}
		bWasToggleControlsKeyDown = bToggleControlsDown;
	}
#endif

	if (IsValid(LocalCart) && LocalEntry != nullptr)
	{
		const bool bCurSwitch = LocalEntry->LatestSimState.bRidingSwitch && !LocalEntry->LatestSimState.bIsWipedOut;
		if (bLastRidingSwitchForHud && !bCurSwitch && !LocalEntry->LatestSimState.bIsWipedOut)
		{
			StanceFlashTimerSec = 1.2f;
		}
		else if (LocalEntry->LatestSimState.bIsWipedOut || bCurSwitch)
		{
			StanceFlashTimerSec = 0.0f;
		}
		else
		{
			StanceFlashTimerSec = FMath::Max(0.0f, StanceFlashTimerSec - FMath::Max(DeltaTime, 0.0f));
		}
		bLastRidingSwitchForHud = bCurSwitch;
	}
	else
	{
		bLastRidingSwitchForHud = false;
		StanceFlashTimerSec = 0.0f;
	}

	if (!IsValid(LocalCart))
	{
		if (CameraAdapter)
		{
			CameraAdapter->RestoreActiveIfNeeded();
		}
		if (LocalComboCart.IsValid())
		{
			const bool bKeepWipeBanner = LocalComboState.bLastBannerWipeout && LocalComboState.BannerTimerSec > 0.0;
			const double SavedWipeBannerSec = LocalComboState.BannerTimerSec;
			const int32 SavedSessionScore = LocalComboState.SessionScore;
			LocalComboCart.Reset();
			LocalComboState = CupSled::Core::FSledComboState{};
			if (bKeepWipeBanner)
			{
				LocalComboState.bLastBannerWipeout = true;
				LocalComboState.BannerTimerSec = SavedWipeBannerSec;
				LocalComboState.SessionScore = SavedSessionScore;
			}
			LocalTricksitTracker.Reset();
			GrabMouseAccum = FVector2D::ZeroVector;
			FlipMouseAccum = FVector2D::ZeroVector;
			GrindMouseAccum = FVector2D::ZeroVector;
			bWasLocalGrabHeld = false;
			bWasLocalFlipHeld = false;
			bWasLocalGrindHeld = false;
		}
		else if (LocalComboState.bLastBannerWipeout && LocalComboState.BannerTimerSec > 0.0)
		{
			LocalComboState.BannerTimerSec =
			    FMath::Max(0.0, LocalComboState.BannerTimerSec - static_cast<double>(DeltaTime));
			if (LocalComboState.BannerTimerSec <= 0.0)
			{
				LocalComboState.bLastBannerWipeout = false;
			}
		}
		if (LocalComboState.LandmarkBannerTimerSec > 0.0)
		{
			LocalComboState.LandmarkBannerTimerSec =
			    FMath::Max(0.0, LocalComboState.LandmarkBannerTimerSec - static_cast<double>(DeltaTime));
			if (LocalComboState.LandmarkBannerTimerSec <= 0.0)
			{
				LocalComboState.LandmarkBannerText.clear();
			}
		}
		if (IsValid(LocalOwnedBridge))
		{
			const AController* BridgeOwnerCtrl = Cast<AController>(LocalOwnedBridge->GetOwner());
			AFGCharacterPlayer* LocalOnFootChar =
			    IsValid(BridgeOwnerCtrl) ? Cast<AFGCharacterPlayer>(BridgeOwnerCtrl->GetPawn()) : nullptr;
			const uint8 OnFootFlags = (IsValid(LocalOnFootChar) && !LocalOnFootChar->IsDrivingVehicle() &&
			                           HasAnyGolfCartInInventory(LocalOnFootChar))
			                              ? 16
			                              : 0;
			if (LastSentTrickId != 0 || LastSentFlags != OnFootFlags || LastSentCartFlipId != 0 ||
			    LastSentCart.IsValid())
			{
				if (LocalOwnedBridge->HasAuthority())
				{
					LocalOwnedBridge->ApplyTrickStateOnAuthority(nullptr, 0, OnFootFlags, 0, 0, 0, 0, 0);
				}
				else
				{
					LocalOwnedBridge->Server_UpdateTrickVisual(nullptr, 0, OnFootFlags, 0, 0, 0, 0, 0);
				}
				LastSentCart.Reset();
				LastSentTrickId = 0;
				LastSentFlags = OnFootFlags;
				LastSentQuantBank = 0;
				LastSentCartFlipId = 0;
				LastSentFlipPitch = 0;
				LastSentFlipYaw = 0;
				LastSentFlipRoll = 0;
			}
		}
	}
	else if (IsValid(LocalOwnedBridge) && LocalEntry != nullptr)
	{
		const bool bGrab =
		    LocalEntry->LatestSimState.bEffectivelyAirborne && (LocalEntry->LatestSimState.ActiveGrabTrickId != 0);
		const bool bGrind =
		    LocalEntry->LatestSimState.bIsGrinding && (LocalEntry->LatestSimState.ActiveGrindTrickId != 0);
		const bool bWipedOut = LocalEntry->LatestSimState.bIsWipedOut;
		const bool bCatchPop = LocalEntry->LatestSimState.CartFlipCatchPopTimerSec > 0.0;
		const uint8 TrickId = bGrab ? LocalEntry->LatestSimState.ActiveGrabTrickId
		                            : (bGrind ? LocalEntry->LatestSimState.ActiveGrindTrickId : 0);
		const uint8 Flags =
		    static_cast<uint8>((bGrab ? 1 : 0) | (bGrind ? 2 : 0) | (bWipedOut ? 4 : 0) | (bCatchPop ? 8 : 0));
		const int8 QuantBank =
		    static_cast<int8>(FMath::Clamp(FMath::RoundToInt(LocalEntry->LatestVisualBankDeg), -60, 60));
		const uint8 CartFlipId =
		    LocalEntry->LatestSimState.bEffectivelyAirborne ? LocalEntry->LatestSimState.ActiveCartFlipId : 0;
		const bool bHasCartFlipAngle = LocalEntry->LatestSimState.bEffectivelyAirborne &&
		                               (CartFlipId != 0 || LocalEntry->LatestSimState.bCartFlipUncaughtRisk);
		const int16 FlipPitch = bHasCartFlipAngle
		                            ? static_cast<int16>(FMath::RoundToInt(FRotator::NormalizeAxis(
		                                  static_cast<float>(LocalEntry->LatestSimState.CartFlipAnglesDeg.X))))
		                            : 0;
		const int16 FlipYaw = bHasCartFlipAngle
		                          ? static_cast<int16>(FMath::RoundToInt(FRotator::NormalizeAxis(
		                                static_cast<float>(LocalEntry->LatestSimState.CartFlipAnglesDeg.Y))))
		                          : 0;
		const int16 FlipRoll = bHasCartFlipAngle
		                           ? static_cast<int16>(FMath::RoundToInt(FRotator::NormalizeAxis(
		                                 static_cast<float>(LocalEntry->LatestSimState.CartFlipAnglesDeg.Z))))
		                           : 0;
		const uint8 SendCartFlipId =
		    bHasCartFlipAngle ? (CartFlipId != 0 ? CartFlipId : CupSled::Core::kNeutralCartFlipId) : 0;

		if (LastSentCart.Get() != LocalCart || TrickId != LastSentTrickId || Flags != LastSentFlags ||
		    SendCartFlipId != LastSentCartFlipId ||
		    FMath::Abs(static_cast<int32>(QuantBank) - static_cast<int32>(LastSentQuantBank)) >= 3 ||
		    FMath::Abs(static_cast<int32>(FlipPitch) - static_cast<int32>(LastSentFlipPitch)) >= 12 ||
		    FMath::Abs(static_cast<int32>(FlipYaw) - static_cast<int32>(LastSentFlipYaw)) >= 12 ||
		    FMath::Abs(static_cast<int32>(FlipRoll) - static_cast<int32>(LastSentFlipRoll)) >= 12)
		{
			if (LocalOwnedBridge->HasAuthority())
			{
				LocalOwnedBridge->ApplyTrickStateOnAuthority(LocalCart, TrickId, Flags, QuantBank, SendCartFlipId,
				                                             FlipPitch, FlipYaw, FlipRoll);
			}
			else
			{
				LocalOwnedBridge->Server_UpdateTrickVisual(LocalCart, TrickId, Flags, QuantBank, SendCartFlipId,
				                                           FlipPitch, FlipYaw, FlipRoll);
			}
			LastSentCart = LocalCart;
			LastSentTrickId = TrickId;
			LastSentFlags = Flags;
			LastSentQuantBank = QuantBank;
			LastSentCartFlipId = SendCartFlipId;
			LastSentFlipPitch = FlipPitch;
			LastSentFlipYaw = FlipYaw;
			LastSentFlipRoll = FlipRoll;
		}
	}

	for (auto& Pair : TrackedSleds)
	{
		FTrackedSled& Entry = Pair.Value;
		AFGWheeledVehicle* Cart = Entry.Cart.Get();
		if (!IsValid(Cart) || Cart->IsActorBeingDestroyed())
		{
			continue;
		}

		uint8 ActiveTrickId = 0;
		bool bIsGrab = false;
		bool bIsGrind = false;
		bool bIsWipedOut = false;
		uint8 ActiveCartFlipId = 0;
		FVector CartFlipAnglesDeg = FVector::ZeroVector;
		bool bCatchPop = false;
		float BankDeg = static_cast<float>(Entry.LatestVisualBankDeg);

		if (Cart == LocalCart)
		{
			bIsGrab = Entry.LatestSimState.bEffectivelyAirborne && (Entry.LatestSimState.ActiveGrabTrickId != 0);
			bIsGrind = Entry.LatestSimState.bIsGrinding && (Entry.LatestSimState.ActiveGrindTrickId != 0);
			bIsWipedOut = Entry.LatestSimState.bIsWipedOut;
			ActiveTrickId = bIsGrab ? Entry.LatestSimState.ActiveGrabTrickId
			                        : (bIsGrind ? Entry.LatestSimState.ActiveGrindTrickId : 0);
			if (Entry.LatestSimState.bEffectivelyAirborne &&
			    (Entry.LatestSimState.ActiveCartFlipId != 0 || Entry.LatestSimState.bCartFlipUncaughtRisk))
			{
				ActiveCartFlipId = Entry.LatestSimState.ActiveCartFlipId != 0 ? Entry.LatestSimState.ActiveCartFlipId
				                                                              : CupSled::Core::kNeutralCartFlipId;
				CartFlipAnglesDeg =
				    FVector(Entry.LatestSimState.CartFlipAnglesDeg.X, Entry.LatestSimState.CartFlipAnglesDeg.Y,
				            Entry.LatestSimState.CartFlipAnglesDeg.Z);
			}
			bCatchPop = Entry.LatestSimState.CartFlipCatchPopTimerSec > 0.0;

#if CUPSLED_ENABLE_LIVE_EDITOR
			if (IsLiveEditorOpen())
			{
				if (bLivePreviewPose && LivePreviewTrickId != 0 && !bIsGrab && !bIsGrind && ActiveCartFlipId == 0)
				{
					if (bLivePreviewIsCartFlip)
					{
						ActiveCartFlipId = LivePreviewTrickId;
						if (const auto* FlipDef =
						        CupSled::Core::FindCartFlipTrickById(ActiveProfile.Tricks, LivePreviewTrickId))
						{
							LivePreviewCartFlipAnglesDeg +=
							    FVector(FlipDef->SpinRateDegPerSec.X, FlipDef->SpinRateDegPerSec.Y,
							            FlipDef->SpinRateDegPerSec.Z) *
							    DeltaTime;
						}
						CartFlipAnglesDeg = LivePreviewCartFlipAnglesDeg;
					}
					else
					{
						ActiveTrickId = LivePreviewTrickId;
						bIsGrab = bLivePreviewIsGrab;
						bIsGrind = !bLivePreviewIsGrab;
					}
				}
				if (bLivePreviewBank)
				{
					BankDeg = LivePreviewBankDeg;
				}
			}
#endif
		}
		else if (const FCupSledRepTrickState* Rep = RemoteTrickStates.Find(Cart))
		{
			ActiveTrickId = Rep->TrickId;
			bIsGrab = (Rep->Flags & 1) != 0;
			bIsGrind = (Rep->Flags & 2) != 0;
			bIsWipedOut = (Rep->Flags & 4) != 0;
			bCatchPop = (Rep->Flags & 8) != 0;
			BankDeg = static_cast<float>(Rep->QuantizedBankDeg);
			ActiveCartFlipId = Rep->CartFlipId;
			CartFlipAnglesDeg = FVector(Rep->CartFlipPitchDeg, Rep->CartFlipYawDeg, Rep->CartFlipRollDeg);
		}
		else if (!Cart->IsLocallyControlled())
		{
			const FVector LocalVel = Cart->GetActorTransform().InverseTransformVectorNoScale(Cart->GetVelocity());
			if (LocalVel.X > 200.0)
			{
				const FVector LocalAngVel = Cart->GetMesh() ? Cart->GetActorTransform().InverseTransformVectorNoScale(
				                                                  Cart->GetMesh()->GetPhysicsAngularVelocityInRadians())
				                                            : FVector::ZeroVector;
				BankDeg = FMath::Clamp(static_cast<float>(LocalAngVel.Z) * 10.0f, -20.0f, 20.0f);
			}
			else
			{
				BankDeg = 0.0f;
			}
		}

		if (VisualAdapter)
		{
			VisualAdapter->UpdateTrickAndBankVisuals(Cart, ActiveProfile.Tricks, ActiveTrickId, bIsGrab, bIsGrind,
			                                         bIsWipedOut, ActiveCartFlipId, CartFlipAnglesDeg, bCatchPop,
			                                         BankDeg, DeltaTime,
			                                         static_cast<float>(ActiveProfile.Tuning.TrickPoseBlendInSec));
		}

		if (CameraAdapter && Cart->HasActiveDriver() && Cart->IsLocallyControlled() && !Cart->IsVehicleInProxyMode() &&
		    !Cart->IsSimulated())
		{
			const float PreviewCamYaw = IsLiveEditorOpen() ? LivePreviewCamYawDeg : 0.0f;
			CameraAdapter->UpdateLocalCamera(Cart, Entry.LatestSimState, Entry.LastInput, ActiveProfile.Tuning,
			                                 DeltaTime, PreviewCamYaw);
		}

		if (bDebugDraw && Cart->HasActiveDriver() && Cart->IsLocallyControlled())
		{
			const FVector CartPos = Cart->GetActorLocation();
			const FVector Vel = Cart->GetVelocity();
			DrawDebugDirectionalArrow(World, CartPos + FVector(0.0, 0.0, 60.0),
			                          CartPos + FVector(0.0, 0.0, 60.0) + Vel * 0.25, 20.0f, FColor::Cyan, false, -1.0f,
			                          0, 2.0f);

			for (int32 i = 0; i < 5; ++i)
			{
				const auto& P = Entry.LastProbes[i];
				if (P.bHit)
				{
					const FVector HitPt(P.HitPoint.X, P.HitPoint.Y, P.HitPoint.Z);
					const FVector HitN(P.HitNormal.X, P.HitNormal.Y, P.HitNormal.Z);
					const FColor ProbeColor = (P.VertKind == CupSled::Core::EVertSurfaceKind::QuarterPipe)
					                              ? FColor::Cyan
					                              : ((P.VertKind == CupSled::Core::EVertSurfaceKind::BlockedVert)
					                                     ? FColor::Red
					                                     : (i == 4 ? FColor::Yellow : FColor::Green));
					DrawDebugSphere(World, HitPt, 8.0f, 8, ProbeColor, false, -1.0f, 0, 1.5f);
					DrawDebugLine(World, HitPt, HitPt + HitN * 40.0, FColor::Orange, false, -1.0f, 0, 1.5f);
				}
			}

			if (Entry.LatestSimState.bIsGrinding && Entry.GrindTrack.Spline.IsValid())
			{
				DrawDebugSphere(World, CartPos, 35.0f, 12, FColor::Magenta, false, -1.0f, 0, 2.5f);
			}
		}
	}

	if (VisualAdapter)
	{
		VisualAdapter->PruneInvalidEntries(false);
		EnsureGolfCartClassesLoaded();
		VisualAdapter->UpdateCarriedSledVisuals(World, ActiveProfile.Tuning.bCarrySledVisualOnFoot,
		                                        CachedGolfCartDescClass.Get(), CachedGolfCartGoldDescClass.Get(),
		                                        RemoteCarryingPlayers);
	}

	// Evaluate Tricksit Cam landmark bonuses for the local driver
	if (IsValid(LocalCart) && LocalEntry != nullptr)
	{
		std::vector<CupSled::Core::FTricksitLandmarkDef> Landmarks;
		GatherWorldLandmarks(Landmarks);

		if (!Landmarks.empty())
		{
			const FVector SledLoc = LocalCart->GetActorLocation();
			const std::vector<CupSled::Core::FTricksitTriggerEvent> Triggered = CupSled::Core::StepTricksitLandmarks(
			    {SledLoc.X, SledLoc.Y, SledLoc.Z}, LocalEntry->LatestSimState, LocalComboState, Landmarks,
			    static_cast<double>(DeltaTime), LocalTricksitTracker, &ActiveProfile.Tricks);

			for (const CupSled::Core::FTricksitTriggerEvent& Ev : Triggered)
			{
				std::string BannerTitle = Ev.DisplayTitle;
				for (TActorIterator<ACupSledTricksitCamBuildable> CamIt(World); CamIt; ++CamIt)
				{
					ACupSledTricksitCamBuildable* Cam = *CamIt;
					if (IsValid(Cam) && Cam->GetUniqueID() == Ev.LandmarkId)
					{
						if (Cam->GetHiddenUntilDiscovered() && !Cam->IsDiscoveredLocally())
						{
							Cam->MarkDiscoveredLocally();
							const FString SecretLabel =
							    FString::Printf(TEXT("SECRET DISCOVERED: %s"), *Cam->GetLandmarkName());
							const FTCHARToUTF8 SecretUtf8(*SecretLabel);
							BannerTitle.assign(SecretUtf8.Get(), SecretUtf8.Length());
						}
						break;
					}
				}
				LocalComboState.GraceMaxSec = ActiveProfile.Tuning.ComboGraceSec;
				CupSled::Core::PushLandmarkBonusToCombo(LocalComboState, BannerTitle, Ev.BonusPoints);
				if (AudioAdapter && ActiveProfile.Tuning.bEnableTrickAudio && ActiveProfile.Tuning.bEnableLandingSfx)
				{
					AudioAdapter->PlayCueAtLocation(World, ECupSledSoundCue::LandBonus, SledLoc,
					                                static_cast<float>(ActiveProfile.Tuning.SfxVolume));
				}
			}
		}
	}

	if (VanillaHudAdapter)
	{
		AFGPlayerController* FGPC = Cast<AFGPlayerController>(World->GetFirstPlayerController());
		UFGGameUI* GameUI = IsValid(FGPC) ? FGPC->GetGameUI() : nullptr;
		const bool bBlockingUI = !IsValid(FGPC) || FGPC->IsPauseMenuOpen() ||
		                         (FGPC->bShowMouseCursor && !IsLiveEditorOpen()) || IsTricksitEditorOpen() ||
		                         IsRespawnEditorOpen() || (IsValid(GameUI) && GameUI->HasActiveInteractWidget());
		const bool bDrivingSled =
		    IsValid(LocalCart) && (!CameraAdapter || CameraAdapter->ShouldOverrideCameraForCart(LocalCart));
		AFGCharacterPlayer* LocalChar = IsValid(FGPC) ? Cast<AFGCharacterPlayer>(FGPC->GetCharacter()) : nullptr;
		if (!IsValid(LocalChar) && IsValid(FGPC))
		{
			LocalChar = Cast<AFGCharacterPlayer>(FGPC->GetPawn());
		}
		const bool bCharRagdolled = IsValid(LocalChar) && LocalChar->IsRagdolled();
		if (bCharRagdolled)
		{
			if (USkeletalMeshComponent* Mesh3P = LocalChar->GetMesh3P();
			    IsValid(Mesh3P) && Mesh3P->IsSimulatingPhysics())
			{
				Mesh3P->SetAllUseCCD(true);
			}
			LocalRagdollHudGraceSec = 0.35f;
		}
		else if (LocalRagdollHudGraceSec > 0.0f)
		{
			if (IsValid(LocalChar))
			{
				if (USkeletalMeshComponent* Mesh3P = LocalChar->GetMesh3P(); IsValid(Mesh3P))
				{
					Mesh3P->SetAllUseCCD(false);
				}
			}
			LocalRagdollHudGraceSec = FMath::Max(0.0f, LocalRagdollHudGraceSec - FMath::Max(DeltaTime, 0.0f));
		}
		const bool bLocalRagdolled = bCharRagdolled || IsDriverInActiveRagdollWipeout(LocalChar) ||
		                             (LocalRagdollHudGraceSec > 0.0f && !IsValid(LocalCart));
		const bool bShouldApplyVanillaHide =
		    !bBlockingUI && (bDrivingSled || bLocalRagdolled || (IsLiveEditorOpen() && bPreviewVanillaHideInEditor));
		VanillaHudAdapter->Update(FGPC, bShouldApplyVanillaHide, ActiveProfile.HudStyle);
	}

	// Visualize trigger radius rings in Shipping builds while editing a Tricksit Cam landmark
	// and color-safe grind/vert tag wireframes when toggling [Z]/[G] or previewing outlines on foot.
#if !UE_SERVER
	if (IsValid(World))
	{
		if (ULineBatchComponent* Batcher = World->GetLineBatcher(UWorld::ELineBatcherType::World); IsValid(Batcher))
		{
			if (const ACupSledTricksitCamBuildable* EditCam = TricksitEditorTarget.Get();
			    IsValid(EditCam) && !EditCam->IsActorBeingDestroyed())
			{
				const FVector Center = EditCam->GetActorLocation();
				const float Rad = EditCam->GetTriggerRadiusCm();
				const FLinearColor RingCol = CupSled::UI::Srgb01ToLinear(0.98, 0.58, 0.14, 0.95f);
				constexpr int32 kSegs = 36;
				auto DrawRing = [&](const FVector& AxisU, const FVector& AxisV)
				{
					for (int32 i = 0; i < kSegs; ++i)
					{
						const float A0 = (static_cast<float>(i) / static_cast<float>(kSegs)) * UE_TWO_PI;
						const float A1 = (static_cast<float>(i + 1) / static_cast<float>(kSegs)) * UE_TWO_PI;
						const FVector P0 = Center + (AxisU * FMath::Cos(A0) + AxisV * FMath::Sin(A0)) * Rad;
						const FVector P1 = Center + (AxisU * FMath::Cos(A1) + AxisV * FMath::Sin(A1)) * Rad;
						Batcher->DrawLine(P0, P1, RingCol, SDPG_World, 3.5f, 0.0f);
					}
				};
				DrawRing(FVector::ForwardVector, FVector::RightVector);
				DrawRing(FVector::ForwardVector, FVector::UpVector);
				DrawRing(FVector::RightVector, FVector::UpVector);
			}

			auto DrawColoredOBB = [&](const FVector& Center, const FVector& Ext, const FQuat& Rot,
			                          const FLinearColor& Col, float Thickness)
			{
				if (Ext.IsNearlyZero())
				{
					return;
				}
				const FVector C[8] = {Center + Rot.RotateVector(FVector(-Ext.X, -Ext.Y, -Ext.Z)),
				                      Center + Rot.RotateVector(FVector(Ext.X, -Ext.Y, -Ext.Z)),
				                      Center + Rot.RotateVector(FVector(Ext.X, Ext.Y, -Ext.Z)),
				                      Center + Rot.RotateVector(FVector(-Ext.X, Ext.Y, -Ext.Z)),
				                      Center + Rot.RotateVector(FVector(-Ext.X, -Ext.Y, Ext.Z)),
				                      Center + Rot.RotateVector(FVector(Ext.X, -Ext.Y, Ext.Z)),
				                      Center + Rot.RotateVector(FVector(Ext.X, Ext.Y, Ext.Z)),
				                      Center + Rot.RotateVector(FVector(-Ext.X, Ext.Y, Ext.Z))};
				static constexpr int32 kEdges[12][2] = {{0, 1}, {1, 2}, {2, 3}, {3, 0}, {4, 5}, {5, 6},
				                                        {6, 7}, {7, 4}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
				for (int32 e = 0; e < 12; ++e)
				{
					Batcher->DrawLine(C[kEdges[e][0]], C[kEdges[e][1]], Col, SDPG_World, Thickness, 0.0f);
				}
			};
			auto DrawOBB =
			    [&](const FVector& Center, const FVector& Ext, const FQuat& Rot, bool bEnabled, float Thickness)
			{
				const FLinearColor Col = bEnabled ? CupSled::UI::Srgb01ToLinear(0.18, 0.92, 0.42, 0.95f)
				                                  : CupSled::UI::Srgb01ToLinear(0.95, 0.25, 0.20, 0.95f);
				DrawColoredOBB(Center, Ext, Rot, Col, Thickness);
			};

			if (VertTagFlashTimerSec > 0.0f && !VertTagFlashExtent.IsNearlyZero())
			{
				const FLinearColor VertCol =
				    (VertTagFlashMode == 1)
				        ? CupSled::UI::Srgb01ToLinear(0.15, 0.85, 1.0, 0.95f)
				        : ((VertTagFlashMode == 2) ? CupSled::UI::Srgb01ToLinear(1.0, 0.35, 0.15, 0.95f)
				                                   : CupSled::UI::Srgb01ToLinear(0.65, 0.85, 1.0, 0.95f));
				DrawColoredOBB(VertTagFlashCenter, VertTagFlashExtent, VertTagFlashRot, VertCol, 3.0f);
			}
			if (GrindTagFlashTimerSec > 0.0f && !GrindTagFlashExtent.IsNearlyZero())
			{
				DrawOBB(GrindTagFlashCenter, GrindTagFlashExtent, GrindTagFlashRot, bGrindTagFlashEnabled, 3.0f);
			}
			else if (ActiveProfile.Tuning.bShowGrindTagOutlines && !IsValid(LocalCart))
			{
				if (APlayerController* LocalPC = World->GetFirstPlayerController(); IsValid(LocalPC))
				{
					FVector CamLoc = FVector::ZeroVector;
					FRotator CamRot = FRotator::ZeroRotator;
					LocalPC->GetPlayerViewPoint(CamLoc, CamRot);
					FCupSledGrindTagResult InspectRes;
					if (FCupSledSplineFinder::TryInspectGrindTagAlongRay(
					        World, LocalPC->GetPawn(), CamLoc, CamLoc + CamRot.Vector() * 3000.0, InspectRes) &&
					    InspectRes.bSuccess)
					{
						DrawOBB(InspectRes.BoxCenter, InspectRes.BoxExtent, InspectRes.BoxRot, InspectRes.bGrindEnabled,
						        2.0f);
					}
				}
			}
		}
	}
#endif
}

TStatId UCupSledSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UCupSledSubsystem, STATGROUP_Tickables);
}

void UCupSledSubsystem::ResolveKeybinds()
{
	ActiveProfile.Keybinds.SanitizeDefaults();

	auto Resolve = [](const std::string& KeyName, const FKey& Fallback) -> FKey
	{
		if (KeyName.empty())
		{
			return Fallback;
		}
		const FKey Parsed(FName(UTF8_TO_TCHAR(KeyName.c_str())));
		return Parsed.IsValid() ? Parsed : Fallback;
	};

	ResolvedKeys.ThrottleFwd = Resolve(ActiveProfile.Keybinds.ThrottleFwd, EKeys::W);
	ResolvedKeys.BrakeBack = Resolve(ActiveProfile.Keybinds.BrakeBack, EKeys::S);
	ResolvedKeys.SteerLeft = Resolve(ActiveProfile.Keybinds.SteerLeft, EKeys::A);
	ResolvedKeys.SteerRight = Resolve(ActiveProfile.Keybinds.SteerRight, EKeys::D);
	ResolvedKeys.AirYawLeft = Resolve(ActiveProfile.Keybinds.AirYawLeft, EKeys::A);
	ResolvedKeys.AirYawRight = Resolve(ActiveProfile.Keybinds.AirYawRight, EKeys::D);
	ResolvedKeys.Ollie = Resolve(ActiveProfile.Keybinds.Ollie, EKeys::SpaceBar);
	ResolvedKeys.BarrelRoll = Resolve(ActiveProfile.Keybinds.BarrelRoll, EKeys::F);
	ResolvedKeys.FlipTrickModifier = Resolve(ActiveProfile.Keybinds.FlipTrickModifier, EKeys::LeftMouseButton);
	ResolvedKeys.GrabModifier = Resolve(ActiveProfile.Keybinds.GrabModifier, EKeys::RightMouseButton);
	ResolvedKeys.GrindReady = Resolve(ActiveProfile.Keybinds.GrindReady, EKeys::LeftControl);
	ResolvedKeys.LeanForward = Resolve(ActiveProfile.Keybinds.LeanForward, EKeys::LeftShift);
	ResolvedKeys.CameraOrbit = Resolve(ActiveProfile.Keybinds.CameraOrbit, EKeys::MiddleMouseButton);
	ResolvedKeys.ToggleEditor = Resolve(ActiveProfile.Keybinds.ToggleEditor, EKeys::F7);
	ResolvedKeys.ToggleControlsHints = Resolve(ActiveProfile.Keybinds.ToggleControlsHints, EKeys::F6);
	ResolvedKeys.QuickMountSled = Resolve(ActiveProfile.Keybinds.QuickMountSled, EKeys::E);
	ResolvedKeys.QuickRespawn = Resolve(ActiveProfile.Keybinds.QuickRespawn, EKeys::R);
	ResolvedKeys.ToggleGrindTag = Resolve(ActiveProfile.Keybinds.ToggleGrindTag, EKeys::Z);
	ResolvedKeys.ToggleVertTag = Resolve(ActiveProfile.Keybinds.ToggleVertTag, EKeys::G);
}

void UCupSledSubsystem::GatherWorldLandmarks(std::vector<CupSled::Core::FTricksitLandmarkDef>& OutLandmarks) const
{
	OutLandmarks.clear();
	const UWorld* World = GetWorld();
	if (!IsValid(World))
	{
		return;
	}

	for (TActorIterator<ACupSledTricksitCamBuildable> CamIt(World); CamIt; ++CamIt)
	{
		const ACupSledTricksitCamBuildable* Cam = *CamIt;
		if (!IsValid(Cam) || Cam->IsActorBeingDestroyed())
		{
			continue;
		}
		CupSled::Core::FTricksitLandmarkDef Def;
		Def.Id = Cam->GetUniqueID();
		const FTCHARToUTF8 NameUtf8(*Cam->GetLandmarkName());
		Def.Name.assign(NameUtf8.Get(), NameUtf8.Length());
		Def.BonusPoints = Cam->GetBonusPoints();
		Def.Condition = static_cast<CupSled::Core::ETricksitCondition>(Cam->GetConditionType());
		const FVector Loc = Cam->GetActorLocation();
		Def.Position = {Loc.X, Loc.Y, Loc.Z};
		Def.RadiusCm = static_cast<double>(Cam->GetTriggerRadiusCm());
		Def.CooldownSec = static_cast<double>(Cam->GetCooldownSec());
		const FTCHARToUTF8 TagUtf8(*Cam->GetGapPairTag());
		Def.GapPairTag.assign(TagUtf8.Get(), TagUtf8.Length());
		Def.GapRole = static_cast<CupSled::Core::ETricksitGapRole>(Cam->GetGapRole());
		Def.VisibleDistanceCm = static_cast<double>(Cam->GetVisibleDistanceCm());
		Def.bHiddenUntilDiscovered = Cam->GetHiddenUntilDiscovered();
		OutLandmarks.push_back(MoveTemp(Def));
	}
}

void UCupSledSubsystem::NotifyTuningModified()
{
	ActiveProfile.Tuning.ClampAndSanitize();
	LocalComboState.GraceMaxSec = ActiveProfile.Tuning.ComboGraceSec;
	if (AudioAdapter)
	{
		const float LoopVol = (ActiveProfile.Tuning.bEnableTrickAudio && ActiveProfile.Tuning.bEnableGrindSfx)
		                          ? static_cast<float>(ActiveProfile.Tuning.SfxVolume)
		                          : 0.0f;
		AudioAdapter->UpdateActiveLoopVolumes(LoopVol);
	}
	BroadcastCurrentConfigIfAuthority();
}

void UCupSledSubsystem::NotifyProfileModified()
{
	ActiveProfile.SchemaVersion = CupSled::Core::FSledFullProfile::CurrentSchemaVersion;
	ActiveProfile.Tuning.ClampAndSanitize();
	ActiveProfile.Keybinds.SanitizeDefaults();
	ActiveProfile.HudStyle.ClampAndSanitize();
	LocalComboState.GraceMaxSec = ActiveProfile.Tuning.ComboGraceSec;
	++HudStyleRevision;
	ResolveKeybinds();
	if (AudioAdapter)
	{
		const float LoopVol = (ActiveProfile.Tuning.bEnableTrickAudio && ActiveProfile.Tuning.bEnableGrindSfx)
		                          ? static_cast<float>(ActiveProfile.Tuning.SfxVolume)
		                          : 0.0f;
		AudioAdapter->UpdateActiveLoopVolumes(LoopVol);
	}
	BroadcastCurrentConfigIfAuthority();
}

void UCupSledSubsystem::NotifyHudStyleModified()
{
	ActiveProfile.HudStyle.ClampAndSanitize();
	++HudStyleRevision;
}

void UCupSledSubsystem::NotifyAudioSettingsModified()
{
	ActiveProfile.Tuning.ClampAndSanitize();
	if (AudioAdapter)
	{
		const float LoopVol = (ActiveProfile.Tuning.bEnableTrickAudio && ActiveProfile.Tuning.bEnableGrindSfx)
		                          ? static_cast<float>(ActiveProfile.Tuning.SfxVolume)
		                          : 0.0f;
		AudioAdapter->UpdateActiveLoopVolumes(LoopVol);
	}
}

void UCupSledSubsystem::NotifyKeybindsModified()
{
	ActiveProfile.Keybinds.SanitizeDefaults();
	ResolveKeybinds();
}

void UCupSledSubsystem::ResetHudStyleToDefaults()
{
	ActiveProfile.HudStyle = CupSled::Core::FSledHudStyleConfig{};
	NotifyHudStyleModified();
}

void UCupSledSubsystem::SetHudDragEditMode(bool bEnabled)
{
	bHudDragEditMode = bEnabled && IsLiveEditorOpen();
	++HudStyleRevision;
}

void UCupSledSubsystem::SetHudPreviewSample(bool bEnabled)
{
	bHudPreviewSample = bEnabled && IsLiveEditorOpen();
	++HudStyleRevision;
}

namespace
{
FVector ResolveLocalAudioLocation(const UWorld* World)
{
	if (!IsValid(World))
	{
		return FVector::ZeroVector;
	}
	if (const APlayerController* PC = World->GetFirstPlayerController(); IsValid(PC))
	{
		if (const APawn* P = PC->GetPawn(); IsValid(P))
		{
			return P->GetActorLocation();
		}
		if (IsValid(PC->PlayerCameraManager))
		{
			return PC->PlayerCameraManager->GetCameraLocation();
		}
	}
	return FVector::ZeroVector;
}
} // namespace

void UCupSledSubsystem::PlayTestLandingSfx()
{
	UWorld* World = GetWorld();
	if (!AudioAdapter || IsRunningDedicatedServer() || !IsValid(World) || World->bIsTearingDown)
	{
		return;
	}
	AudioAdapter->PlayRandomLandingCue(World, ResolveLocalAudioLocation(World), true,
	                                   static_cast<float>(FMath::Clamp(ActiveProfile.Tuning.SfxVolume, 0.0, 1.0)));
}

void UCupSledSubsystem::PlayTestWipeoutSfx()
{
	UWorld* World = GetWorld();
	if (!AudioAdapter || IsRunningDedicatedServer() || !IsValid(World) || World->bIsTearingDown)
	{
		return;
	}
	AudioAdapter->PlayCueAtLocation(World, ECupSledSoundCue::WipeoutFuseBlown, ResolveLocalAudioLocation(World),
	                                static_cast<float>(FMath::Clamp(ActiveProfile.Tuning.SfxVolume, 0.0, 1.0)));
}

void UCupSledSubsystem::ResetTuningToDefaults()
{
	ActiveProfile.Tuning = CupSled::Core::FSledTuningConfig{};
	NotifyTuningModified();
}

void UCupSledSubsystem::ResetTricksToDefaults()
{
	ActiveProfile.Tricks = CupSled::Core::MakeDefaultTrickCatalog();
	NotifyProfileModified();
}

void UCupSledSubsystem::ResetKeybindsToDefaults()
{
	ActiveProfile.Keybinds = CupSled::Core::FSledKeybindConfig{};
	NotifyKeybindsModified();
}

void UCupSledSubsystem::ResetUserSettingsToDefaults()
{
	ActiveProfile.HudStyle = CupSled::Core::FSledHudStyleConfig{};
	ActiveProfile.Keybinds = CupSled::Core::FSledKeybindConfig{};
	const CupSled::Core::FSledTuningConfig DefaultAudio{};
	ActiveProfile.Tuning.SfxVolume = DefaultAudio.SfxVolume;
	ActiveProfile.Tuning.bEnableTrickAudio = DefaultAudio.bEnableTrickAudio;
	ActiveProfile.Tuning.bEnableLandingSfx = DefaultAudio.bEnableLandingSfx;
	ActiveProfile.Tuning.bEnableWipeoutSfx = DefaultAudio.bEnableWipeoutSfx;
	ActiveProfile.Tuning.bEnableGrindSfx = DefaultAudio.bEnableGrindSfx;
	NotifyHudStyleModified();
	NotifyKeybindsModified();
	NotifyAudioSettingsModified();
}

void UCupSledSubsystem::ResetAllToDefaults()
{
	ActiveProfile = CupSled::Core::FSledFullProfile{};
	NotifyProfileModified();
}

bool UCupSledSubsystem::TryUnlockDevMenu(const FString& Passcode)
{
	const FTCHARToUTF8 Utf8(*Passcode);
	if (!CupSled::Core::VerifyDevPasscode(std::string_view(Utf8.Get(), static_cast<size_t>(Utf8.Length()))))
	{
		return false;
	}
	bDevMenuUnlocked = true;
	return true;
}

void UCupSledSubsystem::LockDevMenu()
{
	bDevMenuUnlocked = false;
	bDebugDraw = false;
	bRevealHiddenSpots = false;
	bLivePreviewPose = false;
	LivePreviewTrickId = 0;
	bLivePreviewBank = false;
	LivePreviewBankDeg = 0.0f;
	LivePreviewCamYawDeg = 0.0f;
	CloseTricksitEditor();
	CloseRespawnEditor();
}

void UCupSledSubsystem::SetGrindTestMode(bool bEnabled)
{
	ActiveProfile.Tuning.bEnableGrindTestMode = bEnabled;
	NotifyTuningModified();
	UE_LOG(LogFactoryCartSledding, Log, TEXT("CupSled GrindMode set to %s."), bEnabled ? TEXT("ON") : TEXT("OFF"));
}

bool UCupSledSubsystem::ApplyConfigPreset(const FString& PresetName, FString& OutMessage)
{
	const FTCHARToUTF8 Utf8(*PresetName);
	if (!CupSled::Core::ApplyPreset(std::string(Utf8.Get(), Utf8.Length()), ActiveProfile.Tuning))
	{
		OutMessage = FString::Printf(TEXT("Unknown preset '%s'. Valid: default, chill, hyper"), *PresetName);
		return false;
	}
	NotifyTuningModified();
	OutMessage = FString::Printf(TEXT("Applied preset '%s' (MaxSpeed=%.0f km/h, GrindMode=%s)."), *PresetName,
	                             ActiveProfile.Tuning.MaxSpeedCmPerSec * 0.036,
	                             ActiveProfile.Tuning.bEnableGrindTestMode ? TEXT("ON") : TEXT("OFF"));
	return true;
}

bool UCupSledSubsystem::SetTuningParam(const FString& ParamName, double Value, FString& OutMessage)
{
	const FTCHARToUTF8 Utf8(*ParamName);
	std::string Err;
	if (!CupSled::Core::SetConfigParam(ActiveProfile.Tuning, std::string(Utf8.Get(), Utf8.Length()), Value, Err))
	{
		OutMessage = UTF8_TO_TCHAR(Err.c_str());
		return false;
	}
	NotifyTuningModified();
	OutMessage = FString::Printf(TEXT("Set %s = %.6g"), *ParamName, Value);
	return true;
}

FString UCupSledSubsystem::GetConfigFilePath()
{
	return FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("FactoryCartSledding"), TEXT("config.json"));
}

FString UCupSledSubsystem::GetUserSettingsFilePath()
{
	return FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("FactoryCartSledding"), TEXT("user_settings.json"));
}

FString UCupSledSubsystem::GetEditorProfileFilePath()
{
	return FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("FactoryCartSledding"), TEXT("editor_profile.json"));
}

FString UCupSledSubsystem::GetFinalExportFilePath()
{
	return FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("FactoryCartSledding"), TEXT("cupsled_final_export.json"));
}

FString UCupSledSubsystem::GetPlaytestNotesFilePath()
{
	return FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("FactoryCartSledding"), TEXT("playtest_notes.txt"));
}

void UCupSledSubsystem::SetPlaytestNotesText(const FString& NewText)
{
	if (PlaytestNotesText == NewText)
	{
		return;
	}
	PlaytestNotesText = NewText;
	bPlaytestNotesDirty = true;
	PlaytestNotesAutoSaveTimerSec = 0.6f;
	PlaytestNotesSaveStatus = TEXT("Unsaved (auto-saving...)");
}

bool UCupSledSubsystem::LoadPlaytestNotesFromDisk()
{
	const FString FilePath = ResolveSavedFileForRead(GetPlaytestNotesFilePath());
	if (!FPaths::FileExists(FilePath))
	{
		PlaytestNotesText.Empty();
		bPlaytestNotesDirty = false;
		PlaytestNotesAutoSaveTimerSec = 0.0f;
		PlaytestNotesSaveStatus = TEXT("New notepad (auto-saves on edit)");
		return false;
	}

	FString LoadedText;
	if (!FFileHelper::LoadFileToString(LoadedText, *FilePath))
	{
		PlaytestNotesSaveStatus = FString::Printf(TEXT("Read error: %s"), *FilePath);
		return false;
	}

	PlaytestNotesText = MoveTemp(LoadedText);
	bPlaytestNotesDirty = false;
	PlaytestNotesAutoSaveTimerSec = 0.0f;
	PlaytestNotesSaveStatus = TEXT("Loaded from disk");
	return true;
}

bool UCupSledSubsystem::SavePlaytestNotesToDisk(FString& OutPathOrError)
{
	const FString FilePath = GetPlaytestNotesFilePath();
	const FString Dir = FPaths::GetPath(FilePath);
	IFileManager::Get().MakeDirectory(*Dir, true);

	if (!FFileHelper::SaveStringToFile(PlaytestNotesText, *FilePath,
	                                   FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		OutPathOrError = FString::Printf(TEXT("Failed to write %s"), *FilePath);
		PlaytestNotesSaveStatus = OutPathOrError;
		return false;
	}

	bPlaytestNotesDirty = false;
	PlaytestNotesAutoSaveTimerSec = 0.0f;
	PlaytestNotesSaveStatus = FString::Printf(TEXT("Saved %s"), *FDateTime::Now().ToString(TEXT("%H:%M:%S")));
	OutPathOrError = FilePath;
	return true;
}

bool UCupSledSubsystem::SavePlaytestNotesIfDirty()
{
	if (!bPlaytestNotesDirty || IsRunningDedicatedServer())
	{
		return false;
	}
	FString IgnoredErr;
	return SavePlaytestNotesToDisk(IgnoredErr);
}

FString UCupSledSubsystem::BuildPlaytestNoteStamp() const
{
	const FString TimeStr = FDateTime::Now().ToString(TEXT("%H:%M:%S"));
	FVector Pos = FVector::ZeroVector;
	double SpeedKmh = 0.0;
	FString StateStr = TEXT("ON FOOT");

	const UWorld* World = GetWorld();
	if (IsValid(World))
	{
		for (const auto& Pair : TrackedSleds)
		{
			const FTrackedSled& Entry = Pair.Value;
			const AFGWheeledVehicle* Cart = Entry.Cart.Get();
			if (IsValid(Cart) && Cart->HasActiveDriver() && Cart->IsLocallyControlled())
			{
				Pos = Cart->GetActorLocation();
				SpeedKmh = Cart->GetVelocity().Size() * 0.036;
				const auto& S = Entry.LatestSimState;
				StateStr =
				    S.bIsWipedOut
				        ? TEXT("WIPEOUT")
				        : (S.bIsGrinding
				               ? TEXT("GRIND")
				               : (S.bInVertAir
				                      ? TEXT("VERT_AIR")
				                      : (S.bOnVertRamp ? TEXT("VERT_RAMP")
				                                       : (S.bEffectivelyAirborne
				                                              ? TEXT("AIR")
				                                              : (S.bRidingSwitch ? TEXT("SWITCH") : TEXT("CARVE"))))));
				break;
			}
		}

		if (StateStr == TEXT("ON FOOT"))
		{
			if (const APlayerController* PC = World->GetFirstPlayerController(); IsValid(PC))
			{
				if (const APawn* P = PC->GetPawn(); IsValid(P))
				{
					Pos = P->GetActorLocation();
					SpeedKmh = P->GetVelocity().Size() * 0.036;
				}
			}
		}
	}

	return FString::Printf(TEXT("[%s | %.0f km/h | X=%.0f Y=%.0f Z=%.0f | %s] "), *TimeStr, SpeedKmh, Pos.X, Pos.Y,
	                       Pos.Z, *StateStr);
}

bool UCupSledSubsystem::SaveConfigToDisk(FString& OutPathOrError) const
{
	const FString FilePath = GetConfigFilePath();
	const FString Dir = FPaths::GetPath(FilePath);
	IFileManager::Get().MakeDirectory(*Dir, true);

	const std::string Json = CupSled::Core::SerializeConfigToJson(ActiveProfile.Tuning);
	if (!FFileHelper::SaveStringToFile(UTF8_TO_TCHAR(Json.c_str()), *FilePath,
	                                   FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		OutPathOrError = FString::Printf(TEXT("Failed to write config file: %s"), *FilePath);
		return false;
	}
	OutPathOrError = FilePath;
	return true;
}

bool UCupSledSubsystem::LoadConfigFromDisk(FString& OutMessage)
{
	const FString FilePath = ResolveSavedFileForRead(GetConfigFilePath());
	if (!FPaths::FileExists(FilePath))
	{
		OutMessage = TEXT("Using default sled config (no saved config.json).");
		return false;
	}

	FString FileText;
	if (!FFileHelper::LoadFileToString(FileText, *FilePath))
	{
		OutMessage = FString::Printf(TEXT("Failed to read %s"), *FilePath);
		return false;
	}

	const FTCHARToUTF8 Utf8(*FileText);
	const CupSled::Core::FSledConfigParseResult Res =
	    CupSled::Core::DeserializeConfigFromJson(std::string(Utf8.Get(), Utf8.Length()));
	if (!Res.bOk)
	{
		OutMessage = FString::Printf(TEXT("Config parse error: %s"), UTF8_TO_TCHAR(Res.Error.c_str()));
		return false;
	}

	ActiveProfile.Tuning = Res.Config;
	NotifyTuningModified();
	OutMessage = FString::Printf(TEXT("Loaded config from %s"), *FilePath);
	return true;
}

bool UCupSledSubsystem::SaveUserSettingsToDisk(FString& OutPathOrError) const
{
	const FString FilePath = GetUserSettingsFilePath();
	const FString Dir = FPaths::GetPath(FilePath);
	IFileManager::Get().MakeDirectory(*Dir, true);

	const std::string Json = CupSled::Core::SerializeUserSettingsToJson(ActiveProfile.HudStyle, ActiveProfile.Keybinds,
	                                                                    ActiveProfile.Tuning);
	if (!FFileHelper::SaveStringToFile(UTF8_TO_TCHAR(Json.c_str()), *FilePath,
	                                   FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		OutPathOrError = FString::Printf(TEXT("Failed to write %s"), *FilePath);
		return false;
	}
	OutPathOrError = FilePath;
	return true;
}

bool UCupSledSubsystem::LoadUserSettingsFromDisk(FString& OutMessage)
{
	const FString FilePath = ResolveSavedFileForRead(GetUserSettingsFilePath());
	if (!FPaths::FileExists(FilePath))
	{
		OutMessage = TEXT("No saved user_settings.json found.");
		return false;
	}

	FString FileText;
	if (!FFileHelper::LoadFileToString(FileText, *FilePath))
	{
		OutMessage = FString::Printf(TEXT("Failed to read %s"), *FilePath);
		return false;
	}

	const FTCHARToUTF8 Utf8(*FileText);
	std::string Err;
	if (!CupSled::Core::DeserializeUserSettingsFromJson(std::string(Utf8.Get(), Utf8.Length()), ActiveProfile.HudStyle,
	                                                    ActiveProfile.Keybinds, ActiveProfile.Tuning, Err))
	{
		OutMessage = FString::Printf(TEXT("User settings parse error: %s"), UTF8_TO_TCHAR(Err.c_str()));
		return false;
	}

	NotifyHudStyleModified();
	NotifyKeybindsModified();
	NotifyAudioSettingsModified();
	OutMessage = FString::Printf(TEXT("Loaded user settings from %s"), *FilePath);
	return true;
}

bool UCupSledSubsystem::SaveEditorProfileToDisk(FString& OutPathOrError)
{
	const FString FilePath = GetEditorProfileFilePath();
	const FString Dir = FPaths::GetPath(FilePath);
	IFileManager::Get().MakeDirectory(*Dir, true);

	const std::string Json = CupSled::Core::SerializeFullProfileToJson(ActiveProfile, nullptr);
	if (!FFileHelper::SaveStringToFile(UTF8_TO_TCHAR(Json.c_str()), *FilePath,
	                                   FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		OutPathOrError = FString::Printf(TEXT("Failed to write %s"), *FilePath);
		return false;
	}
	if (!IsRunningDedicatedServer() && (bPlaytestNotesDirty || !PlaytestNotesText.IsEmpty()))
	{
		FString IgnoredNotesPath;
		SavePlaytestNotesToDisk(IgnoredNotesPath);
	}
	OutPathOrError = FilePath;
	return true;
}

bool UCupSledSubsystem::LoadEditorProfileFromDisk(FString& OutMessage)
{
	const FString FilePath = ResolveSavedFileForRead(GetEditorProfileFilePath());
	if (!FPaths::FileExists(FilePath))
	{
		OutMessage = TEXT("No saved editor_profile.json found.");
		return false;
	}

	FString FileText;
	if (!FFileHelper::LoadFileToString(FileText, *FilePath))
	{
		OutMessage = FString::Printf(TEXT("Failed to read %s"), *FilePath);
		return false;
	}

	const FTCHARToUTF8 Utf8(*FileText);
	const CupSled::Core::FSledProfileParseResult Res =
	    CupSled::Core::DeserializeFullProfileFromJson(std::string(Utf8.Get(), Utf8.Length()), &ActiveProfile);
	if (!Res.bOk)
	{
		OutMessage = FString::Printf(TEXT("Profile parse error: %s"), UTF8_TO_TCHAR(Res.Error.c_str()));
		return false;
	}

	ActiveProfile = Res.Profile;
	NotifyProfileModified();
	OutMessage = FString::Printf(TEXT("Loaded profile from %s"), *FilePath);
	return true;
}

FString UCupSledSubsystem::BuildFinalExportJsonString() const
{
	std::vector<CupSled::Core::FTricksitLandmarkDef> WorldLandmarks;
	GatherWorldLandmarks(WorldLandmarks);
	const std::string Json = CupSled::Core::SerializeFullProfileToJson(ActiveProfile, &WorldLandmarks);
	return FString(UTF8_TO_TCHAR(Json.c_str()));
}

bool UCupSledSubsystem::ExportFinalProfileToDisk(FString& OutPathOrError) const
{
	const FString FilePath = GetFinalExportFilePath();
	const FString Dir = FPaths::GetPath(FilePath);
	IFileManager::Get().MakeDirectory(*Dir, true);

	const FString Json = BuildFinalExportJsonString();
	if (!FFileHelper::SaveStringToFile(Json, *FilePath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		OutPathOrError = FString::Printf(TEXT("Failed to export %s"), *FilePath);
		return false;
	}
	OutPathOrError = FilePath;
	return true;
}

bool UCupSledSubsystem::ExportFinalProfileToClipboard(FString& OutMessage) const
{
#if !UE_SERVER
	const FString Json = BuildFinalExportJsonString();
	FPlatformApplicationMisc::ClipboardCopy(*Json);
	OutMessage = FString::Printf(TEXT("Copied final export JSON (%d chars) to clipboard."), Json.Len());
	return true;
#else
	OutMessage = TEXT("Clipboard unavailable on dedicated server.");
	return false;
#endif
}

bool UCupSledSubsystem::ImportProfileFromJsonString(const FString& JsonText, FString& OutMessage)
{
	const FTCHARToUTF8 Utf8(*JsonText);
	const CupSled::Core::FSledProfileParseResult Res =
	    CupSled::Core::DeserializeFullProfileFromJson(std::string(Utf8.Get(), Utf8.Length()), &ActiveProfile);
	if (!Res.bOk)
	{
		OutMessage = FString::Printf(TEXT("Import error: %s"), UTF8_TO_TCHAR(Res.Error.c_str()));
		return false;
	}
	ActiveProfile = Res.Profile;
	NotifyProfileModified();
	OutMessage = TEXT("Imported JSON profile cleanly and applied live.");
	return true;
}

bool UCupSledSubsystem::ImportProfileFromClipboard(FString& OutMessage)
{
#if !UE_SERVER
	FString PasteText;
	FPlatformApplicationMisc::ClipboardPaste(PasteText);
	if (PasteText.IsEmpty())
	{
		OutMessage = TEXT("Clipboard is empty.");
		return false;
	}
	return ImportProfileFromJsonString(PasteText, OutMessage);
#else
	OutMessage = TEXT("Clipboard unavailable on dedicated server.");
	return false;
#endif
}

void UCupSledSubsystem::ApplyReplicatedConfig(const CupSled::Core::FSledTuningConfig& NewConfig)
{
	ActiveProfile.Tuning = NewConfig;
	ActiveProfile.Tuning.ClampAndSanitize();
	LocalComboState.GraceMaxSec = ActiveProfile.Tuning.ComboGraceSec;
	UE_LOG(LogFactoryCartSledding, Log, TEXT("Applied replicated host config (MaxSpeed=%.0f km/h, GrindMode=%s)."),
	       ActiveProfile.Tuning.MaxSpeedCmPerSec * 0.036,
	       ActiveProfile.Tuning.bEnableGrindTestMode ? TEXT("ON") : TEXT("OFF"));
}

bool UCupSledSubsystem::ShouldShowTrickHUD() const
{
	if (IsRunningDedicatedServer() || !CameraAdapter)
	{
		return false;
	}
	const bool bInEditorHudPreview = IsLiveEditorOpen() && (bHudPreviewSample || bHudDragEditMode);
	if (!ActiveProfile.HudStyle.bShowTrickHud && !bInEditorHudPreview)
	{
		return false;
	}
	if (bInEditorHudPreview)
	{
		return true;
	}
	if (LocalComboState.bLastBannerWipeout && LocalComboState.BannerTimerSec > 0.0)
	{
		return true;
	}
	if (LocalComboState.LandmarkBannerTimerSec > 0.0 && !LocalComboState.LandmarkBannerText.empty())
	{
		return true;
	}
	if (ShouldShowRespawnHoldIndicator())
	{
		return true;
	}
	const AFGWheeledVehicle* Cart = LocalComboCart.Get();
	if (!IsValid(Cart) || !Cart->HasActiveDriver() || !CameraAdapter->ShouldOverrideCameraForCart(Cart))
	{
		return false;
	}
	return LocalComboState.bComboActive || LocalComboState.BannerTimerSec > 0.0 ||
	       (ActiveProfile.HudStyle.bShowLandmarkBanner && LocalComboState.LandmarkBannerTimerSec > 0.0) ||
	       (ActiveProfile.HudStyle.bShowSessionScoreWhenIdle && LocalComboState.SessionScore > 0) ||
	       ActiveProfile.HudStyle.bShowSpeedometer || ShouldShowSwitchBadge() || ShouldShowRespawnHoldIndicator() ||
	       ShouldShowBalanceMeter();
}

FText UCupSledSubsystem::GetHUDLandmarkBannerText() const
{
	if ((GrindTagFlashTimerSec > 0.0f || VertTagFlashTimerSec > 0.0f) && !LocalComboState.LandmarkBannerText.empty())
	{
		return FText::FromString(UTF8_TO_TCHAR(LocalComboState.LandmarkBannerText.c_str()));
	}
	if (LocalComboState.LandmarkBannerTimerSec > 0.0 && !LocalComboState.LandmarkBannerText.empty() &&
	    (ActiveProfile.HudStyle.bShowLandmarkBanner || !IsValid(LocalComboCart.Get())))
	{
		return FText::FromString(UTF8_TO_TCHAR(LocalComboState.LandmarkBannerText.c_str()));
	}
	if (IsLiveEditorOpen() && (bHudPreviewSample || bHudDragEditMode))
	{
		return INVTEXT("FICSIT GAP +1000");
	}
	return FText::GetEmpty();
}

FText UCupSledSubsystem::GetHUDPrimaryText() const
{
	if (LocalComboState.bComboActive)
	{
		return FText::Format(INVTEXT("{0} x {1}"), FText::AsNumber(LocalComboState.BasePoints),
		                     FText::AsNumber(FMath::Max(1, LocalComboState.Multiplier)));
	}
	if (LocalComboState.BannerTimerSec > 0.0)
	{
		if (LocalComboState.bLastBannerWipeout)
		{
			return INVTEXT("WIPEOUT");
		}
		if (LocalComboState.LastBankedPoints > 0)
		{
			return FText::Format(INVTEXT("+{0}"), FText::AsNumber(LocalComboState.LastBankedPoints));
		}
	}
	if (ActiveProfile.HudStyle.bShowSessionScoreWhenIdle && LocalComboState.SessionScore > 0)
	{
		return FText::Format(INVTEXT("SCORE: {0}"), FText::AsNumber(LocalComboState.SessionScore));
	}
	if (IsLiveEditorOpen() && (bHudPreviewSample || bHudDragEditMode))
	{
		return INVTEXT("1,450 x 4");
	}
	return FText::GetEmpty();
}

FSlateColor UCupSledSubsystem::GetHUDPrimaryColor() const
{
#if !UE_SERVER
	const auto& H = ActiveProfile.HudStyle;
	if (!LocalComboState.bComboActive && LocalComboState.BannerTimerSec > 0.0 && LocalComboState.bLastBannerWipeout)
	{
		return FSlateColor(CupSled::UI::Srgb01ToLinear(H.WipeoutColorRgb));
	}
	return FSlateColor(CupSled::UI::Srgb01ToLinear(H.ScoreColorRgb));
#else
	return FSlateColor(FLinearColor::White);
#endif
}

FText UCupSledSubsystem::GetHUDChainText() const
{
	if (!ActiveProfile.HudStyle.bShowTrickChain)
	{
		return FText::GetEmpty();
	}
	if (LocalComboState.bComboActive && !LocalComboState.ActiveTrickLine.empty())
	{
		return FText::FromString(UTF8_TO_TCHAR(LocalComboState.ActiveTrickLine.c_str()));
	}
	if (IsLiveEditorOpen() && (bHudPreviewSample || bHudDragEditMode))
	{
		return INVTEXT("Kickflip + Jimmy NoHands + Gursoy Pana Slide");
	}
	return FText::GetEmpty();
}

FText UCupSledSubsystem::GetHUDSpeedText() const
{
	if (!ActiveProfile.HudStyle.bShowSpeedometer)
	{
		return FText::GetEmpty();
	}
	const AFGWheeledVehicle* Cart = LocalComboCart.Get();
	if (IsValid(Cart) && Cart->HasActiveDriver())
	{
		const double SpeedKmh = Cart->GetVelocity().Size() * 0.036;
		return FText::FromString(FString::Printf(TEXT("%.0f km/h"), SpeedKmh));
	}
	if (IsLiveEditorOpen() && (bHudPreviewSample || bHudDragEditMode))
	{
		return INVTEXT("142 km/h");
	}
	return FText::GetEmpty();
}

float UCupSledSubsystem::GetHUDGraceFraction() const
{
	if (LocalComboState.bComboActive && LocalComboState.GraceMaxSec > 1e-4)
	{
		return static_cast<float>(FMath::Clamp(LocalComboState.GraceTimerSec / LocalComboState.GraceMaxSec, 0.0, 1.0));
	}
	if (IsLiveEditorOpen() && (bHudPreviewSample || bHudDragEditMode))
	{
		return 0.65f;
	}
	return 0.0f;
}

bool UCupSledSubsystem::ShouldShowGraceBar() const
{
	if (!ActiveProfile.HudStyle.bShowGraceBar)
	{
		return false;
	}
	if (LocalComboState.bComboActive && LocalComboState.GraceTimerSec > 0.0)
	{
		return true;
	}
	return IsLiveEditorOpen() && (bHudPreviewSample || bHudDragEditMode);
}

bool UCupSledSubsystem::IsLocalRidingSwitch() const
{
	if (IsLiveEditorOpen() && (bHudPreviewSample || bHudDragEditMode))
	{
		return true;
	}
	const AFGWheeledVehicle* Cart = LocalComboCart.Get();
	if (!IsValid(Cart) || !Cart->HasActiveDriver())
	{
		return false;
	}
	const uint32* FoundId = CartToIdMap.Find(Cart);
	const FTrackedSled* Entry = FoundId ? TrackedSleds.Find(*FoundId) : nullptr;
	return Entry != nullptr && Entry->LatestSimState.bRidingSwitch && !Entry->LatestSimState.bIsWipedOut;
}

bool UCupSledSubsystem::ShouldShowSwitchBadge() const
{
	return ActiveProfile.HudStyle.bShowSwitchIndicator && (IsLocalRidingSwitch() || StanceFlashTimerSec > 0.0f);
}

bool UCupSledSubsystem::IsLocalRidingSwitchForBadge() const
{
	return IsLocalRidingSwitch();
}

FText UCupSledSubsystem::GetHUDSwitchText() const
{
	if (!ShouldShowSwitchBadge())
	{
		return FText::GetEmpty();
	}
	if (!IsLocalRidingSwitch())
	{
		return INVTEXT("[ REGULAR ]");
	}
	const int32 BonusPct =
	    FMath::Max(0, FMath::RoundToInt((ActiveProfile.Tuning.SwitchTrickBonusMultiplier - 1.0) * 100.0));
	if (BonusPct > 0)
	{
		return FText::FromString(FString::Printf(TEXT("[ SWITCH | +%d%% ]"), BonusPct));
	}
	return INVTEXT("[ SWITCH ]");
}

bool UCupSledSubsystem::ShouldShowControlsOverlay() const
{
	if (IsRunningDedicatedServer() || !ActiveProfile.HudStyle.bShowControlsOverlay || !CameraAdapter)
	{
		return false;
	}
	if (IsLiveEditorOpen() && (bHudPreviewSample || bHudDragEditMode))
	{
		return true;
	}
	AFGWheeledVehicle* Cart = LocalComboCart.Get();
	if (!IsValid(Cart) || !Cart->HasActiveDriver() || !CameraAdapter->ShouldOverrideCameraForCart(Cart))
	{
		return false;
	}
#if !UE_SERVER
	if (AFGPlayerController* FGPC = Cast<AFGPlayerController>(Cart->GetController()); IsValid(FGPC))
	{
		UFGGameUI* GameUI = FGPC->GetGameUI();
		if (FGPC->IsPauseMenuOpen() || IsTricksitEditorOpen() || IsRespawnEditorOpen() ||
		    (IsValid(GameUI) && GameUI->HasActiveInteractWidget()))
		{
			return false;
		}
	}
#endif
	return true;
}

FText UCupSledSubsystem::GetControlsOverlayHeaderText() const
{
	const FString KHints = FormatShortKeyLabel(ResolvedKeys.ToggleControlsHints, TEXT("F6"));
	const FString KEditor = FormatShortKeyLabel(ResolvedKeys.ToggleEditor, TEXT("F7"));
	return FText::FromString(FString::Printf(TEXT("CONTROLS  ([%s] Hide | [%s] Settings)"), *KHints, *KEditor));
}

FText UCupSledSubsystem::GetControlsOverlayBodyText() const
{
	if (!ShouldShowControlsOverlay())
	{
		return FText::GetEmpty();
	}

	const FString KFwd = FormatShortKeyLabel(ResolvedKeys.ThrottleFwd, TEXT("W"));
	const FString KBack = FormatShortKeyLabel(ResolvedKeys.BrakeBack, TEXT("S"));
	const FString KLeft = FormatShortKeyLabel(ResolvedKeys.SteerLeft, TEXT("A"));
	const FString KRight = FormatShortKeyLabel(ResolvedKeys.SteerRight, TEXT("D"));
	const FString KYawL = FormatShortKeyLabel(ResolvedKeys.AirYawLeft, TEXT("A"));
	const FString KYawR = FormatShortKeyLabel(ResolvedKeys.AirYawRight, TEXT("D"));
	const FString KOllie = FormatShortKeyLabel(ResolvedKeys.Ollie, TEXT("Space"));
	const FString KRoll = FormatShortKeyLabel(ResolvedKeys.BarrelRoll, TEXT("F"));
	const FString KFlip = FormatShortKeyLabel(ResolvedKeys.FlipTrickModifier, TEXT("LMB"));
	const FString KGrab = FormatShortKeyLabel(ResolvedKeys.GrabModifier, TEXT("RMB"));
	const FString KGrind = FormatShortKeyLabel(ResolvedKeys.GrindReady, TEXT("Ctrl"));
	const FString KLean = FormatShortKeyLabel(ResolvedKeys.LeanForward, TEXT("Shift"));
	const FString KOrbit = FormatShortKeyLabel(ResolvedKeys.CameraOrbit, TEXT("MMB"));
	const FString KMount = FormatShortKeyLabel(ResolvedKeys.QuickMountSled, TEXT("E"));
	const FString KRespawn = FormatShortKeyLabel(ResolvedKeys.QuickRespawn, TEXT("R"));

	const FString CatchHint = ActiveProfile.Tuning.bEnableFlipCatchMechanic ? TEXT(" (Rel Catch)") : TEXT(" (Auto)");
	const int32 SwitchPct =
	    FMath::Max(0, FMath::RoundToInt((ActiveProfile.Tuning.SwitchTrickBonusMultiplier - 1.0) * 100.0));
	const FString SwitchHint = (SwitchPct > 0) ? FString::Printf(TEXT(" (+%d%% Switch)"), SwitchPct) : FString();
	const FString GrindPart = ActiveProfile.Tuning.bEnableGrindTestMode
	                              ? FString::Printf(TEXT("[%s]+Mouse/WASD Grind"), *KGrind)
	                              : TEXT("Grinds OFF");
	const FString RespawnPart = HasAnyRespawnPoint()
	                                ? FString::Printf(TEXT(" | [Tap %s] CP / [Hold %s] Summit"), *KRespawn, *KRespawn)
	                                : FString();

	FString StatusLine =
	    FString::Printf(TEXT("NOW: [%s/%s] Carve | [%s/%s] Push/Brake | [%s] Pump | [%s]+Circle Revert"), *KLeft,
	                    *KRight, *KFwd, *KBack, *KLean, *KFlip);

	const AFGWheeledVehicle* Cart = LocalComboCart.Get();
	if (IsValid(Cart) && Cart->HasActiveDriver())
	{
		if (const uint32* FoundId = CartToIdMap.Find(Cart))
		{
			if (const FTrackedSled* Entry = TrackedSleds.Find(*FoundId))
			{
				const auto& S = Entry->LatestSimState;
				if (S.bIsWipedOut)
				{
					StatusLine = FString::Printf(TEXT("NOW: Wiped out - [%s] Dismount%s"), *KMount, *RespawnPart);
				}
				else if (S.bIsGrinding)
				{
					StatusLine = FString::Printf(TEXT("NOW: Grinding - Mouse/WASD Stance | [%s] Ollie | Rel [%s] Hop"),
					                             *KOllie, *KGrind);
				}
				else if (S.bInVertAir)
				{
					StatusLine =
					    FString::Printf(TEXT("NOW: Vert Air - [%s]+WASD Flip/Spin | [%s] Deck Exit"), *KOllie, *KLean);
				}
				else if (S.bEffectivelyAirborne)
				{
					StatusLine =
					    FString::Printf(TEXT("NOW: Air - [%s]+Mouse Flip%s | [%s]+Mouse Grab | [%s]+[%s/%s] Spin"),
					                    *KFlip, *CatchHint, *KGrab, *KOllie, *KYawL, *KYawR);
				}
			}
		}
	}

	const FString LineAir =
	    FString::Printf(TEXT("Air: [%s] Ollie / +WASD Flip | [%s] Body Roll | [%s]+Dir Cart Flip%s | [%s]+Dir Grab"),
	                    *KOllie, *KRoll, *KFlip, *CatchHint, *KGrab);
	const FString LineGrind =
	    FString::Printf(TEXT("Stance & Rail: %s | [%s]+Circle Revert%s"), *GrindPart, *KFlip, *SwitchHint);
	const FString LineUtil =
	    FString::Printf(TEXT("Cam & Course: [%s]+Move Orbit | Scroll Zoom | V Reset%s | [%s] Exit to Inv"), *KOrbit,
	                    *RespawnPart, *KMount);

	return FText::FromString(FString::Printf(TEXT("%s\n%s\n%s\n%s"), *StatusLine, *LineAir, *LineGrind, *LineUtil));
}

float UCupSledSubsystem::GetRespawnHoldFraction() const
{
	if (!bRespawnKeyHeld || bRespawnHoldFired)
	{
		return 0.0f;
	}
	return FMath::Clamp(RespawnHoldSec / kRespawnHoldSummitThresholdSec, 0.0f, 1.0f);
}

bool UCupSledSubsystem::ShouldShowRespawnHoldIndicator() const
{
	return bRespawnKeyHeld && !bRespawnHoldFired && RespawnHoldSec > 0.05f;
}

FText UCupSledSubsystem::GetRespawnHoldText() const
{
	if (!ShouldShowRespawnHoldIndicator())
	{
		return FText::GetEmpty();
	}
	const FString KeyLabel = ResolvedKeys.QuickRespawn.IsValid()
	                             ? ResolvedKeys.QuickRespawn.GetDisplayName().ToString().ToUpper()
	                             : TEXT("R");
	const int32 Pct = FMath::Clamp(FMath::RoundToInt(GetRespawnHoldFraction() * 100.0f), 0, 100);
	return FText::FromString(FString::Printf(TEXT("HOLD [%s] -> SUMMIT (%d%%)"), *KeyLabel, Pct));
}

bool UCupSledSubsystem::ShouldShowBalanceMeter() const
{
	if (!ActiveProfile.Tuning.bEnableGrindBalanceMeter)
	{
		return false;
	}
	if (IsLiveEditorOpen() && (bHudPreviewSample || bHudDragEditMode))
	{
		return true;
	}
	const AFGWheeledVehicle* Cart = LocalComboCart.Get();
	if (!IsValid(Cart) || !Cart->HasActiveDriver())
	{
		return false;
	}
	if (const uint32* FoundId = CartToIdMap.Find(Cart))
	{
		if (const FTrackedSled* Entry = TrackedSleds.Find(*FoundId))
		{
			return Entry->LatestSimState.bIsGrinding && !Entry->LatestSimState.bIsWipedOut;
		}
	}
	return false;
}

float UCupSledSubsystem::GetBalanceMeterNorm() const
{
	const AFGWheeledVehicle* Cart = LocalComboCart.Get();
	if (IsValid(Cart))
	{
		if (const uint32* FoundId = CartToIdMap.Find(Cart))
		{
			if (const FTrackedSled* Entry = TrackedSleds.Find(*FoundId))
			{
				if (Entry->LatestSimState.bIsGrinding)
				{
					return FMath::Clamp(static_cast<float>(Entry->LatestSimState.GrindBalancePos), -1.0f, 1.0f);
				}
			}
		}
	}
	return (IsLiveEditorOpen() && (bHudPreviewSample || bHudDragEditMode)) ? 0.25f : 0.0f;
}

bool UCupSledSubsystem::IsBalanceMeterWarning() const
{
	return FMath::Abs(GetBalanceMeterNorm()) > 0.72f;
}

FString UCupSledSubsystem::GetStatusSummary() const
{
	FString LocalInfo = TEXT("No local driver");
	for (const auto& Pair : TrackedSleds)
	{
		const FTrackedSled& Entry = Pair.Value;
		const AFGWheeledVehicle* Cart = Entry.Cart.Get();
		if (IsValid(Cart) && Cart->HasActiveDriver() && Cart->IsLocallyControlled())
		{
			const double SpeedKmh = Cart->GetVelocity().Size() * 0.036;
			const bool bVanillaOff =
			    FCupSledVisualAdapter::IsVanillaVehicleSimDisabled(const_cast<AFGWheeledVehicle*>(Cart));
			LocalInfo = FString::Printf(
			    TEXT("Speed=%.1f km/h VanillaSim=%s Grounded=%s Air=%s Grind=%s Blade=%s Edge=%.2f Slip=%.1f deg"),
			    SpeedKmh, bVanillaOff ? TEXT("OFF") : TEXT("ON"),
			    Entry.LatestSimState.bGrounded ? TEXT("Y") : TEXT("N"),
			    Entry.LatestSimState.bEffectivelyAirborne ? TEXT("Y") : TEXT("N"),
			    Entry.LatestSimState.bIsGrinding ? TEXT("Y") : TEXT("N"),
			    Entry.LatestSimState.bBladeCarveActive ? TEXT("ON") : TEXT("OFF"), Entry.LatestSimState.EdgeAngle,
			    Entry.LatestSimState.SmoothedSlipAngleDeg);
			break;
		}
	}

	return FString::Printf(TEXT("Carts=%d MaxSpeed=%.0f km/h GrindMode=%s Debug=%s | %s"), TrackedSleds.Num(),
	                       ActiveProfile.Tuning.MaxSpeedCmPerSec * 0.036,
	                       ActiveProfile.Tuning.bEnableGrindTestMode ? TEXT("ON") : TEXT("OFF"),
	                       bDebugDraw ? TEXT("ON") : TEXT("OFF"), *LocalInfo);
}

FCupSledLiveTelemetry UCupSledSubsystem::GetLiveTelemetry() const
{
	FCupSledLiveTelemetry Out;
	Out.ComboBase = LocalComboState.BasePoints;
	Out.ComboMult = LocalComboState.Multiplier;
	Out.SessionScore = LocalComboState.SessionScore;
	if (!LocalComboState.ActiveTrickLine.empty())
	{
		Out.ActiveTrickLabel = UTF8_TO_TCHAR(LocalComboState.ActiveTrickLine.c_str());
	}

	for (const auto& Pair : TrackedSleds)
	{
		const FTrackedSled& Entry = Pair.Value;
		const AFGWheeledVehicle* Cart = Entry.Cart.Get();
		if (IsValid(Cart) && Cart->HasActiveDriver() && Cart->IsLocallyControlled())
		{
			Out.bHasLocalDriver = true;
			Out.SpeedKmh = Cart->GetVelocity().Size() * 0.036;
			Out.EdgeAngle = Entry.LatestSimState.EdgeAngle;
			Out.SlipDeg = Entry.LatestSimState.SmoothedSlipAngleDeg;
			Out.BankDeg = Entry.LatestVisualBankDeg;
			Out.bGrounded = Entry.LatestSimState.bGrounded;
			Out.bAirborne = Entry.LatestSimState.bEffectivelyAirborne;
			Out.bGrinding = Entry.LatestSimState.bIsGrinding;
			Out.bBladeActive = Entry.LatestSimState.bBladeCarveActive;
			Out.bWipedOut = Entry.LatestSimState.bIsWipedOut;
			Out.GrindSurfaceLabel =
			    UTF8_TO_TCHAR(CupSled::Core::GetSurfaceKindName(Entry.LatestSimState.Trick.GrindSurface));

			if (Out.ActiveTrickLabel.IsEmpty())
			{
				if (Out.bAirborne && Entry.LatestSimState.ActiveCartFlipId != 0)
				{
					if (const auto* F = CupSled::Core::FindCartFlipTrickById(ActiveProfile.Tricks,
					                                                         Entry.LatestSimState.ActiveCartFlipId))
					{
						Out.ActiveTrickLabel = UTF8_TO_TCHAR(F->Name.c_str());
					}
				}
				else if (Out.bAirborne && Entry.LatestSimState.ActiveGrabTrickId != 0)
				{
					if (const auto* G = CupSled::Core::FindGrabTrickById(ActiveProfile.Tricks,
					                                                     Entry.LatestSimState.ActiveGrabTrickId))
					{
						Out.ActiveTrickLabel = UTF8_TO_TCHAR(G->Name.c_str());
					}
				}
				else if (Out.bGrinding && Entry.LatestSimState.ActiveGrindTrickId != 0)
				{
					if (const auto* G = CupSled::Core::FindGrindTrickById(ActiveProfile.Tricks,
					                                                      Entry.LatestSimState.ActiveGrindTrickId))
					{
						Out.ActiveTrickLabel = UTF8_TO_TCHAR(G->Name.c_str());
					}
				}
			}
			break;
		}
	}
	return Out;
}

void UCupSledSubsystem::OpenLiveEditor()
{
#if !UE_SERVER && CUPSLED_ENABLE_LIVE_EDITOR
	if (IsRunningDedicatedServer() || LiveEditorWidget.IsValid())
	{
		return;
	}
	const UWorld* World = GetWorld();
	if (!IsValid(World) || !World->HasBegunPlay() ||
	    World->GetMapName().Contains(TEXT("Menu"), ESearchCase::IgnoreCase))
	{
		return;
	}
	if (AFGGameMode* GM = Cast<AFGGameMode>(World->GetAuthGameMode()); IsValid(GM) && GM->IsMainMenuGameMode())
	{
		return;
	}

	if (GEngine && GEngine->GameViewport)
	{
		LiveEditorWidget = SNew(SCupSledLiveEditor).Subsystem(this);
		GEngine->GameViewport->AddViewportWidgetContent(LiveEditorWidget.ToSharedRef(), 55);

		if (APlayerController* PC = World->GetFirstPlayerController(); IsValid(PC))
		{
			FInputModeGameAndUI Mode;
			Mode.SetHideCursorDuringCapture(false);
			Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
			PC->SetInputMode(Mode);
			PC->SetShowMouseCursor(true);
		}
	}
#endif
}

void UCupSledSubsystem::CloseLiveEditor()
{
	SavePlaytestNotesIfDirty();

	bLivePreviewPose = false;
	LivePreviewTrickId = 0;
	bLivePreviewBank = false;
	LivePreviewBankDeg = 0.0f;
	LivePreviewCamYawDeg = 0.0f;
	bHudDragEditMode = false;
	bHudPreviewSample = false;
	bPreviewVanillaHideInEditor = false;
	++HudStyleRevision;

#if !UE_SERVER && CUPSLED_ENABLE_LIVE_EDITOR
	const bool bWasOpen = LiveEditorWidget.IsValid();
	if (LiveEditorWidget.IsValid())
	{
		if (GEngine && GEngine->GameViewport)
		{
			GEngine->GameViewport->RemoveViewportWidgetContent(LiveEditorWidget.ToSharedRef());
		}
		LiveEditorWidget.Reset();
	}

	if (bWasOpen)
	{
		RestoreGameInputModeIfClear();
	}
#endif
}

void UCupSledSubsystem::ToggleLiveEditor()
{
#if !UE_SERVER && CUPSLED_ENABLE_LIVE_EDITOR
	if (IsLiveEditorOpen())
	{
		CloseLiveEditor();
	}
	else
	{
		OpenLiveEditor();
	}
#endif
}

bool UCupSledSubsystem::IsLiveEditorOpen() const
{
#if !UE_SERVER && CUPSLED_ENABLE_LIVE_EDITOR
	return LiveEditorWidget.IsValid();
#else
	return false;
#endif
}

bool UCupSledSubsystem::IsLiveEditorHovered() const
{
#if !UE_SERVER && CUPSLED_ENABLE_LIVE_EDITOR
	return LiveEditorWidget.IsValid() && LiveEditorWidget->IsDrawerHovered();
#else
	return false;
#endif
}

bool UCupSledSubsystem::IsLiveEditorTakingKeyboardInput() const
{
#if !UE_SERVER && CUPSLED_ENABLE_LIVE_EDITOR
	if (!LiveEditorWidget.IsValid() || !FSlateApplication::IsInitialized())
	{
		return false;
	}
	if (LiveEditorWidget->IsCapturingKeybind())
	{
		return true;
	}
	const TSharedPtr<SWidget> Focused = FSlateApplication::Get().GetKeyboardFocusedWidget();
	if (!Focused.IsValid())
	{
		return false;
	}
	const FString TypeStr = Focused->GetTypeAsString();
	// Exclude outer SMultiLineEditableTextBox container: UE clears focus onto it on Escape, whereas active typing focuses inner EditableText leaves.
	return TypeStr.Contains(TEXT("EditableText")) && !TypeStr.Equals(TEXT("SMultiLineEditableTextBox"));
#else
	return false;
#endif
}

bool UCupSledSubsystem::IsLiveEditorCapturingKeybind() const
{
#if !UE_SERVER && CUPSLED_ENABLE_LIVE_EDITOR
	return LiveEditorWidget.IsValid() && LiveEditorWidget->IsCapturingKeybind();
#else
	return false;
#endif
}

void UCupSledSubsystem::SetLivePreviewTrick(bool bEnabled, uint8 TrickId, bool bIsGrab, bool bIsCartFlip)
{
	bLivePreviewPose = bEnabled && (TrickId != 0);
	LivePreviewTrickId = TrickId;
	bLivePreviewIsGrab = bIsGrab;
	bLivePreviewIsCartFlip = bIsCartFlip;
	LivePreviewCartFlipAnglesDeg = FVector::ZeroVector;
}

void UCupSledSubsystem::SetLivePreviewBank(bool bEnabled, float BankDeg)
{
	bLivePreviewBank = bEnabled;
	LivePreviewBankDeg = FMath::Clamp(BankDeg, -75.0f, 75.0f);
}

void UCupSledSubsystem::SetLivePreviewCamYaw(float YawDeg)
{
	LivePreviewCamYawDeg = FMath::Clamp(YawDeg, -180.0f, 180.0f);
}

void UCupSledSubsystem::OpenTricksitEditor(ACupSledTricksitCamBuildable* Target)
{
#if !UE_SERVER
	if (!IsDevMenuUnlocked() || IsRunningDedicatedServer() || !IsValid(Target) || Target->IsActorBeingDestroyed())
	{
		return;
	}

	CloseLiveEditor();
	CloseTricksitEditor();
	CloseRespawnEditor();

	if (GEngine && GEngine->GameViewport)
	{
		TricksitEditorTarget = Target;
		TricksitEditorWidget = SNew(SCupSledTricksitEditor).Subsystem(this).Target(Target);
		GEngine->GameViewport->AddViewportWidgetContent(TricksitEditorWidget.ToSharedRef(), 60);

		if (UWorld* World = GetWorld(); IsValid(World))
		{
			if (APlayerController* PC = World->GetFirstPlayerController(); IsValid(PC))
			{
				FInputModeUIOnly Mode;
				Mode.SetWidgetToFocus(TricksitEditorWidget);
				Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
				PC->SetInputMode(Mode);
				PC->SetShowMouseCursor(true);
			}
		}
	}
#else
	(void)Target;
#endif
}

void UCupSledSubsystem::CloseTricksitEditor()
{
#if !UE_SERVER
	const bool bWasOpen = TricksitEditorWidget.IsValid() || TricksitEditorTarget.IsValid();
	if (TricksitEditorWidget.IsValid())
	{
		if (GEngine && GEngine->GameViewport)
		{
			GEngine->GameViewport->RemoveViewportWidgetContent(TricksitEditorWidget.ToSharedRef());
		}
		TricksitEditorWidget.Reset();
	}
	TricksitEditorTarget.Reset();

	if (bWasOpen)
	{
		RestoreGameInputModeIfClear();
	}
#endif
}

bool UCupSledSubsystem::IsTricksitEditorOpen() const
{
#if !UE_SERVER
	return TricksitEditorWidget.IsValid();
#else
	return false;
#endif
}

void UCupSledSubsystem::CloseTricksitEditorIfTarget(const ACupSledTricksitCamBuildable* Target)
{
	if (Target != nullptr && TricksitEditorTarget.Get() == Target)
	{
		CloseTricksitEditor();
	}
}

void UCupSledSubsystem::SubmitTricksitCamEdit(ACupSledTricksitCamBuildable* Target, const FString& Name,
                                              int32 BonusPoints, uint8 ConditionType, float RadiusCm, float CooldownSec,
                                              const FString& GapPairTag, uint8 GapRole, float VisibleDistanceCm,
                                              bool bHiddenUntilDiscovered)
{
	if (!IsValid(Target) || Target->IsActorBeingDestroyed())
	{
		return;
	}

	if (Target->HasAuthority())
	{
		Target->ApplyLandmarkConfigOnAuthority(Name, BonusPoints, ConditionType, RadiusCm, CooldownSec, GapPairTag,
		                                       GapRole, VisibleDistanceCm, bHiddenUntilDiscovered);
		return;
	}

	UWorld* World = GetWorld();
	APlayerController* LocalPC = IsValid(World) ? World->GetFirstPlayerController() : nullptr;
	if (ACupSledPlayerBridgeActor* Bridge = FindPlayerBridgeForController(World, LocalPC))
	{
		Bridge->Server_UpdateTricksitCam(Target, Name, BonusPoints, ConditionType, RadiusCm, CooldownSec, GapPairTag,
		                                 GapRole, VisibleDistanceCm, bHiddenUntilDiscovered);
	}
}

ACupSledTricksitCamBuildable* UCupSledSubsystem::SpawnTricksitCamForLocalPlayer(const FString& InName,
                                                                                int32 InBonusPoints,
                                                                                uint8 InConditionType)
{
	UWorld* World = GetWorld();
	if (!IsValid(World) || World->GetNetMode() == NM_Client)
	{
		return nullptr;
	}

	APlayerController* PC = World->GetFirstPlayerController();
	const APawn* Pawn = IsValid(PC) ? PC->GetPawn() : nullptr;
	const FVector SpawnLoc =
	    IsValid(Pawn) ? (Pawn->GetActorLocation() + Pawn->GetActorForwardVector() * 450.0 + FVector(0.0, 0.0, 140.0))
	                  : FVector(0.0, 0.0, 200.0);

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ACupSledTricksitCamBuildable* Cam = World->SpawnActor<ACupSledTricksitCamBuildable>(
	    ACupSledTricksitCamBuildable::StaticClass(), SpawnLoc, FRotator::ZeroRotator, Params);
	if (IsValid(Cam))
	{
		Cam->SetBuiltWithRecipe(UCupSledTricksitCamRecipe::StaticClass());
		Cam->ApplyLandmarkConfigOnAuthority(InName, InBonusPoints, InConditionType, 800.0f, 6.0f, FString(), 0, 6500.0f,
		                                    false);
	}
	return Cam;
}

void UCupSledSubsystem::DismantleTricksitCam(ACupSledTricksitCamBuildable* Target)
{
	if (!IsValid(Target) || Target->IsActorBeingDestroyed())
	{
		return;
	}
	if (TricksitEditorTarget.Get() == Target)
	{
		CloseTricksitEditor();
	}

	if (Target->HasAuthority())
	{
		Target->DismantleOnAuthority();
		return;
	}

	UWorld* World = GetWorld();
	APlayerController* LocalPC = IsValid(World) ? World->GetFirstPlayerController() : nullptr;
	if (ACupSledPlayerBridgeActor* Bridge = FindPlayerBridgeForController(World, LocalPC))
	{
		Bridge->Server_DismantleTricksitCam(Target);
	}
}

void UCupSledSubsystem::GetWorldTricksitCams(TArray<ACupSledTricksitCamBuildable*>& OutCams) const
{
	OutCams.Reset();
	const UWorld* World = GetWorld();
	if (!IsValid(World))
	{
		return;
	}
	for (TActorIterator<ACupSledTricksitCamBuildable> CamIt(World); CamIt; ++CamIt)
	{
		ACupSledTricksitCamBuildable* Cam = *CamIt;
		if (IsValid(Cam) && !Cam->IsActorBeingDestroyed() && !Cam->GetIsDismantled())
		{
			OutCams.Add(Cam);
		}
	}
}

void UCupSledSubsystem::OpenRespawnEditor(ACupSledRespawnPointBuildable* Target)
{
#if !UE_SERVER
	if (!IsDevMenuUnlocked() || IsRunningDedicatedServer() || !IsValid(Target) || Target->IsActorBeingDestroyed())
	{
		return;
	}

	CloseLiveEditor();
	CloseTricksitEditor();
	CloseRespawnEditor();

	if (GEngine && GEngine->GameViewport)
	{
		RespawnEditorTarget = Target;
		RespawnEditorWidget = SNew(SCupSledRespawnEditor).Subsystem(this).Target(Target);
		GEngine->GameViewport->AddViewportWidgetContent(RespawnEditorWidget.ToSharedRef(), 60);

		if (UWorld* World = GetWorld(); IsValid(World))
		{
			if (APlayerController* PC = World->GetFirstPlayerController(); IsValid(PC))
			{
				FInputModeUIOnly Mode;
				Mode.SetWidgetToFocus(RespawnEditorWidget);
				Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
				PC->SetInputMode(Mode);
				PC->SetShowMouseCursor(true);
			}
		}
	}
#else
	(void)Target;
#endif
}

void UCupSledSubsystem::CloseRespawnEditor()
{
#if !UE_SERVER
	const bool bWasOpen = RespawnEditorWidget.IsValid() || RespawnEditorTarget.IsValid();
	if (RespawnEditorWidget.IsValid())
	{
		if (GEngine && GEngine->GameViewport)
		{
			GEngine->GameViewport->RemoveViewportWidgetContent(RespawnEditorWidget.ToSharedRef());
		}
		RespawnEditorWidget.Reset();
	}
	RespawnEditorTarget.Reset();

	if (bWasOpen)
	{
		RestoreGameInputModeIfClear();
	}
#endif
}

void UCupSledSubsystem::CloseRespawnEditorIfTarget(const ACupSledRespawnPointBuildable* Target)
{
	if (Target != nullptr && RespawnEditorTarget.Get() == Target)
	{
		CloseRespawnEditor();
	}
}

bool UCupSledSubsystem::IsRespawnEditorOpen() const
{
#if !UE_SERVER
	return RespawnEditorWidget.IsValid();
#else
	return false;
#endif
}

void UCupSledSubsystem::SubmitRespawnPointEdit(ACupSledRespawnPointBuildable* Target, const FString& PointName,
                                               int32 OrderIndex, bool bIsSummitStart, float VisibleDistanceCm)
{
	if (!IsValid(Target) || Target->IsActorBeingDestroyed())
	{
		return;
	}
	if (Target->HasAuthority())
	{
		Target->ApplyRespawnConfigOnAuthority(PointName, OrderIndex, bIsSummitStart, VisibleDistanceCm);
		return;
	}
	UWorld* World = GetWorld();
	APlayerController* LocalPC = IsValid(World) ? World->GetFirstPlayerController() : nullptr;
	if (ACupSledPlayerBridgeActor* Bridge = FindPlayerBridgeForController(World, LocalPC))
	{
		Bridge->Server_UpdateRespawnPoint(Target, PointName, OrderIndex, bIsSummitStart, VisibleDistanceCm);
	}
}

ACupSledRespawnPointBuildable* UCupSledSubsystem::SpawnRespawnPointForLocalPlayer(const FString& InName,
                                                                                  int32 InOrderIndex,
                                                                                  bool bInIsSummitStart)
{
	UWorld* World = GetWorld();
	if (!IsValid(World) || World->GetNetMode() == NM_Client)
	{
		return nullptr;
	}

	APlayerController* PC = World->GetFirstPlayerController();
	const APawn* Pawn = IsValid(PC) ? PC->GetPawn() : nullptr;
	const FVector SpawnLoc =
	    IsValid(Pawn) ? (Pawn->GetActorLocation() + Pawn->GetActorForwardVector() * 320.0 + FVector(0.0, 0.0, 35.0))
	                  : FVector(0.0, 0.0, 100.0);
	const FRotator SpawnRot = IsValid(Pawn) ? FRotator(0.0, Pawn->GetActorRotation().Yaw, 0.0) : FRotator::ZeroRotator;

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ACupSledRespawnPointBuildable* Pt = World->SpawnActor<ACupSledRespawnPointBuildable>(
	    ACupSledRespawnPointBuildable::StaticClass(), SpawnLoc, SpawnRot, Params);
	if (IsValid(Pt))
	{
		Pt->SetBuiltWithRecipe(UCupSledRespawnPointRecipe::StaticClass());
		Pt->ApplyRespawnConfigOnAuthority(InName, InOrderIndex, bInIsSummitStart, 9000.0f);
	}
	return Pt;
}

void UCupSledSubsystem::DismantleRespawnPoint(ACupSledRespawnPointBuildable* Target)
{
	if (!IsValid(Target) || Target->IsActorBeingDestroyed())
	{
		return;
	}
	if (RespawnEditorTarget.Get() == Target)
	{
		CloseRespawnEditor();
	}
	if (Target->HasAuthority())
	{
		Target->DismantleOnAuthority();
		return;
	}
	UWorld* World = GetWorld();
	APlayerController* LocalPC = IsValid(World) ? World->GetFirstPlayerController() : nullptr;
	if (ACupSledPlayerBridgeActor* Bridge = FindPlayerBridgeForController(World, LocalPC))
	{
		Bridge->Server_DismantleRespawnPoint(Target);
	}
}

void UCupSledSubsystem::GetWorldRespawnPoints(TArray<ACupSledRespawnPointBuildable*>& OutPoints) const
{
	OutPoints.Reset();
	const UWorld* World = GetWorld();
	if (!IsValid(World))
	{
		return;
	}
	for (TActorIterator<ACupSledRespawnPointBuildable> RpIt(World); RpIt; ++RpIt)
	{
		ACupSledRespawnPointBuildable* Pt = *RpIt;
		if (IsValid(Pt) && !Pt->IsActorBeingDestroyed() && !Pt->GetIsDismantled())
		{
			OutPoints.Add(Pt);
		}
	}
	OutPoints.Sort(
	    [](const ACupSledRespawnPointBuildable& A, const ACupSledRespawnPointBuildable& B)
	    {
		    if (A.GetIsSummitStart() != B.GetIsSummitStart())
		    {
			    return A.GetIsSummitStart();
		    }
		    if (A.GetOrderIndex() != B.GetOrderIndex())
		    {
			    return A.GetOrderIndex() < B.GetOrderIndex();
		    }
		    return A.GetActorLocation().Z > B.GetActorLocation().Z;
	    });
}

bool UCupSledSubsystem::HasAnyRespawnPoint() const
{
	const UWorld* World = GetWorld();
	if (!IsValid(World))
	{
		return false;
	}
	for (TActorIterator<ACupSledRespawnPointBuildable> RpIt(World); RpIt; ++RpIt)
	{
		const ACupSledRespawnPointBuildable* Pt = *RpIt;
		if (IsValid(Pt) && !Pt->IsActorBeingDestroyed() && !Pt->GetIsDismantled())
		{
			return true;
		}
	}
	return false;
}

bool UCupSledSubsystem::IsCartInActiveRagdollWipeout(const AFGWheeledVehicle* Cart) const
{
	if (!IsValid(Cart))
	{
		return false;
	}
	for (const FActiveRagdollWipeout& Wipe : ActiveRagdollWipeouts)
	{
		if (Wipe.Cart.Get() == Cart)
		{
			return true;
		}
	}
	return false;
}

void UCupSledSubsystem::UpdatePlayerCheckpointsOnAuthority()
{
	UWorld* World = GetWorld();
	if (!IsValid(World) || World->bIsTearingDown || World->GetNetMode() == NM_Client)
	{
		return;
	}

	for (auto It = PlayerLastCheckpoints.CreateIterator(); It; ++It)
	{
		const AFGCharacterPlayer* Player = It.Key().Get();
		const ACupSledRespawnPointBuildable* Pt = It.Value().Get();
		if (!IsValid(Player) || Player->IsActorBeingDestroyed() || !IsValid(Pt) || Pt->IsActorBeingDestroyed() ||
		    Pt->GetIsDismantled())
		{
			It.RemoveCurrent();
		}
	}

	TArray<ACupSledRespawnPointBuildable*> Points;
	GetWorldRespawnPoints(Points);
	if (Points.IsEmpty())
	{
		return;
	}

	const double TouchRadiusSq = kCheckpointTouchRadiusCm * kCheckpointTouchRadiusCm;
	for (TActorIterator<AFGCharacterPlayer> CharIt(World); CharIt; ++CharIt)
	{
		AFGCharacterPlayer* Player = *CharIt;
		if (!IsValid(Player) || Player->IsActorBeingDestroyed() || !Player->IsAliveAndWell())
		{
			continue;
		}
		const FVector PlayerLoc = Player->GetActorLocation();
		ACupSledRespawnPointBuildable* BestTouch = nullptr;
		double BestDistSq = TouchRadiusSq;
		for (ACupSledRespawnPointBuildable* Pt : Points)
		{
			const double DistSq = FVector::DistSquared(PlayerLoc, Pt->GetActorLocation());
			if (DistSq <= BestDistSq)
			{
				BestDistSq = DistSq;
				BestTouch = Pt;
			}
		}
		if (IsValid(BestTouch))
		{
			PlayerLastCheckpoints.FindOrAdd(Player) = BestTouch;
		}
	}
}

void UCupSledSubsystem::EnsureGolfCartClassesLoaded()
{
	if (!CachedGolfCartClass)
	{
		CachedGolfCartClass = LoadClass<AFGWheeledVehicle>(
		    nullptr, TEXT("/Game/FactoryGame/Buildable/Vehicle/GolfCart/BP_Golfcart.BP_Golfcart_C"));
	}
	if (!CachedGolfCartGoldClass)
	{
		CachedGolfCartGoldClass = LoadClass<AFGWheeledVehicle>(
		    nullptr, TEXT("/Game/FactoryGame/Buildable/Vehicle/GolfCart/BP_GolfcartGold.BP_GolfcartGold_C"));
	}
	if (!CachedGolfCartDescClass)
	{
		CachedGolfCartDescClass = LoadClass<UFGItemDescriptor>(
		    nullptr, TEXT("/Game/FactoryGame/Resource/Equipment/GolfCart/Desc_GolfCart.Desc_GolfCart_C"));
	}
	if (!CachedGolfCartGoldDescClass)
	{
		CachedGolfCartGoldDescClass = LoadClass<UFGItemDescriptor>(
		    nullptr, TEXT("/Game/FactoryGame/Resource/Equipment/GolfCart/Desc_GolfCartGold.Desc_GolfCartGold_C"));
	}
}

bool UCupSledSubsystem::TryConsumeGolfCartFromPlayer(AFGCharacterPlayer* Player, bool& bOutIsGold, bool& bOutFromArms)
{
	bOutIsGold = false;
	bOutFromArms = false;
	if (!IsValid(Player))
	{
		return false;
	}
	EnsureGolfCartClassesLoaded();
	if (!CachedGolfCartDescClass && !CachedGolfCartGoldDescClass)
	{
		return false;
	}

	auto MatchesCartDesc = [&](const TSubclassOf<UFGItemDescriptor>& ItemCls, bool& bIsGold) -> bool
	{
		if (!ItemCls)
		{
			return false;
		}
		if (CachedGolfCartGoldDescClass && ItemCls == CachedGolfCartGoldDescClass)
		{
			bIsGold = true;
			return true;
		}
		if (CachedGolfCartDescClass && ItemCls == CachedGolfCartDescClass)
		{
			bIsGold = false;
			return true;
		}
		return false;
	};

	if (UFGInventoryComponentEquipment* ArmsInv = Player->GetEquipmentSlot(EEquipmentSlot::ES_ARMS); IsValid(ArmsInv))
	{
		const int32 ActiveIdx = ArmsInv->GetActiveIndex();
		if (ActiveIdx >= 0 && ActiveIdx < ArmsInv->GetSizeLinear())
		{
			FInventoryStack Stack;
			if (ArmsInv->GetStackFromIndex(ActiveIdx, Stack) && Stack.HasItems() &&
			    MatchesCartDesc(Stack.Item.GetItemClass(), bOutIsGold))
			{
				ArmsInv->RemoveFromIndex(ActiveIdx, 1);
				bOutFromArms = true;
				return true;
			}
		}
		for (int32 Idx = 0; Idx < ArmsInv->GetSizeLinear(); ++Idx)
		{
			FInventoryStack Stack;
			if (ArmsInv->GetStackFromIndex(Idx, Stack) && Stack.HasItems() &&
			    MatchesCartDesc(Stack.Item.GetItemClass(), bOutIsGold))
			{
				ArmsInv->RemoveFromIndex(Idx, 1);
				bOutFromArms = true;
				return true;
			}
		}
	}

	if (UFGInventoryComponent* MainInv = Player->GetInventory(); IsValid(MainInv))
	{
		for (int32 Idx = 0; Idx < MainInv->GetSizeLinear(); ++Idx)
		{
			FInventoryStack Stack;
			if (MainInv->GetStackFromIndex(Idx, Stack) && Stack.HasItems() &&
			    MatchesCartDesc(Stack.Item.GetItemClass(), bOutIsGold))
			{
				MainInv->RemoveFromIndex(Idx, 1);
				bOutFromArms = false;
				return true;
			}
		}
	}

	return false;
}

bool UCupSledSubsystem::ReturnGolfCartToPlayerInventory(AFGCharacterPlayer* Player, bool bIsGold, bool bPreferArms)
{
	if (!IsValid(Player))
	{
		return false;
	}
	EnsureGolfCartClassesLoaded();
	TSubclassOf<UFGItemDescriptor> DescClass = bIsGold ? CachedGolfCartGoldDescClass : CachedGolfCartDescClass;
	if (!DescClass)
	{
		DescClass = bIsGold ? CachedGolfCartDescClass : CachedGolfCartGoldDescClass;
	}
	if (!DescClass)
	{
		return false;
	}

	const FInventoryStack ReturnStack(1, DescClass);
	UFGInventoryComponentEquipment* ArmsInv = Player->GetEquipmentSlot(EEquipmentSlot::ES_ARMS);
	UFGInventoryComponent* MainInv = Player->GetInventory();

	if (bPreferArms && IsValid(ArmsInv) && ArmsInv->AddStack(ReturnStack, false) >= 1)
	{
		return true;
	}
	if (IsValid(MainInv) && MainInv->AddStack(ReturnStack, false) >= 1)
	{
		return true;
	}
	if (!bPreferArms && IsValid(ArmsInv) && ArmsInv->AddStack(ReturnStack, false) >= 1)
	{
		return true;
	}
	return false;
}

bool UCupSledSubsystem::HasAnyGolfCartInInventory(const AFGCharacterPlayer* Player)
{
	if (!IsValid(Player))
	{
		return false;
	}
	EnsureGolfCartClassesLoaded();
	const auto CheckInv = [&](const UFGInventoryComponent* Inv) -> bool
	{
		if (!IsValid(Inv))
		{
			return false;
		}
		if (CachedGolfCartDescClass && Inv->HasItems(CachedGolfCartDescClass, 1))
		{
			return true;
		}
		if (CachedGolfCartGoldDescClass && Inv->HasItems(CachedGolfCartGoldDescClass, 1))
		{
			return true;
		}
		return false;
	};
	return CheckInv(Player->GetInventory()) || CheckInv(Player->GetEquipmentSlot(EEquipmentSlot::ES_ARMS));
}

bool UCupSledSubsystem::HasCachedRespawnPoints(float DeltaTime)
{
	RespawnPointCacheTimerSec -= FMath::Max(DeltaTime, 0.0f);
	if (RespawnPointCacheTimerSec <= 0.0f)
	{
		bCachedHasAnyRespawnPoint = HasAnyRespawnPoint();
		RespawnPointCacheTimerSec = 0.25f;
	}
	return bCachedHasAnyRespawnPoint;
}

void UCupSledSubsystem::ClearRagdollWipeoutsForPlayer(AFGCharacterPlayer* Player, AFGWheeledVehicle*& OutWipeoutCart)
{
	OutWipeoutCart = nullptr;
	if (!IsValid(Player))
	{
		return;
	}
	for (int32 i = ActiveRagdollWipeouts.Num() - 1; i >= 0; --i)
	{
		if (ActiveRagdollWipeouts[i].Driver.Get() == Player)
		{
			if (!IsValid(OutWipeoutCart) && IsValid(ActiveRagdollWipeouts[i].Cart.Get()))
			{
				OutWipeoutCart = ActiveRagdollWipeouts[i].Cart.Get();
			}
			if (USkeletalMeshComponent* Mesh3P = Player->GetMesh3P(); IsValid(Mesh3P))
			{
				Mesh3P->SetAllUseCCD(false);
				if (ActiveRagdollWipeouts[i].bSavedCollisionResponses)
				{
					Mesh3P->SetCollisionResponseToChannel(ECC_WorldStatic,
					                                      ActiveRagdollWipeouts[i].SavedStaticResponse);
					Mesh3P->SetCollisionResponseToChannel(ECC_WorldDynamic,
					                                      ActiveRagdollWipeouts[i].SavedDynamicResponse);
				}
			}
			ActiveRagdollWipeouts.RemoveAtSwap(i);
		}
	}
}

void UCupSledSubsystem::TickPersonalSledsOnAuthority()
{
	UWorld* World = GetWorld();
	if (!IsValid(World) || World->bIsTearingDown || World->GetNetMode() == NM_Client || PersonalSleds.IsEmpty())
	{
		return;
	}

	TSet<const AFGCharacterPlayer*> ActiveOnlineChars;
	TSet<const APlayerState*> ActivePlayerStates;
	int32 TotalPCs = 0;
	int32 PossessedPCs = 0;
	GatherActiveOnlineCharacters(World, ActiveOnlineChars, ActivePlayerStates, TotalPCs, PossessedPCs);

	TArray<AFGWheeledVehicle*> SledsToDestroy;
	for (auto It = PersonalSleds.CreateIterator(); It; ++It)
	{
		AFGCharacterPlayer* OwnerPlayer = It.Key().Get();
		FPersonalSledRecord& Record = It.Value();
		AFGWheeledVehicle* Sled = Record.Cart.Get();
		if (!IsValid(Sled) || Sled->IsActorBeingDestroyed())
		{
			It.RemoveCurrent();
			continue;
		}

		const AFGCharacterPlayer* CurDriver = Sled->GetDriver();
		const bool bSledControlled = Sled->HasActiveDriver() || Sled->GetController() != nullptr;
		const bool bSledHasOnlineDriver =
		    IsValid(CurDriver) && (ActiveOnlineChars.Contains(CurDriver) || bSledControlled);
		const bool bInWipeout = IsCartInActiveRagdollWipeout(Sled);

		CupSled::Core::FPersonalSledOwnerState OwnerState;
		OwnerState.bOwnerValid = IsValid(OwnerPlayer);
		OwnerState.bOwnerBeingDestroyed = OwnerState.bOwnerValid && OwnerPlayer->IsActorBeingDestroyed();
		OwnerState.bOwnerInActiveOnlineSet = OwnerState.bOwnerValid && ActiveOnlineChars.Contains(OwnerPlayer);
		OwnerState.bOwnerHasController = OwnerState.bOwnerValid && (OwnerPlayer->GetController() != nullptr);
		OwnerState.bOwnerIsPossessed = OwnerState.bOwnerValid && OwnerPlayer->IsPossessed();
		const APlayerState* OwnerPS = OwnerState.bOwnerValid ? OwnerPlayer->GetPlayerState() : nullptr;
		OwnerState.bOwnerHasActivePlayerState = (OwnerPS != nullptr && ActivePlayerStates.Contains(OwnerPS));
		OwnerState.bOwnerDrivingThisSled = OwnerState.bOwnerValid && (CurDriver == OwnerPlayer) && bSledControlled;
		OwnerState.bSledHasAnyOnlineDriver = bSledHasOnlineDriver;
		OwnerState.bSledInActiveRagdollWipeout = bInWipeout;

		if (CupSled::Core::ShouldDestroyPersonalSledForOfflineOwner(OwnerState))
		{
			It.RemoveCurrent();
			SledsToDestroy.Add(Sled);
			continue;
		}
		if (!OwnerState.bOwnerValid || OwnerState.bOwnerBeingDestroyed)
		{
			if (!bInWipeout)
			{
				Sled->ClearFlags(RF_Transient);
				It.RemoveCurrent();
			}
			continue;
		}
		if (!OwnerPlayer->IsAliveAndWell())
		{
			// Online owner died in-game: clear RF_Transient so the sled persists safely in-world.
			Sled->ClearFlags(RF_Transient);
			It.RemoveCurrent();
			continue;
		}
		if (!Sled->HasActiveDriver() && Sled->GetGameTimeSinceCreation() > 0.35f && !bInWipeout)
		{
			const bool bIsGold = Record.bIsGold;
			const bool bFromArms = Record.bCameFromArmsSlot;
			It.RemoveCurrent();
			if (ReturnGolfCartToPlayerInventory(OwnerPlayer, bIsGold, bFromArms))
			{
				if (const uint32* FoundId = CartToIdMap.Find(Sled))
				{
					UntrackCart(*FoundId, Sled, false);
				}
				if (IsValid(Sled))
				{
					Sled->Destroy();
				}
			}
			else
			{
				// Inventory full: leave sled cleanly in-world and persist it on save.
				Sled->ClearFlags(RF_Transient);
			}
		}
	}

	for (AFGWheeledVehicle* DeadSled : SledsToDestroy)
	{
		DestroyFactoryCartCleanlyOnAuthority(DeadSled);
	}
}

void UCupSledSubsystem::RequestQuickMountOrStowSled()
{
	UWorld* World = GetWorld();
	if (!IsValid(World) || World->bIsTearingDown)
	{
		return;
	}
	APlayerController* LocalPC = World->GetFirstPlayerController();
	if (!IsValid(LocalPC))
	{
		return;
	}
	bWasQuickMountKeyDown = true;
	QuickMountCooldownSec = 0.25f;
	if (LocalPC->HasAuthority())
	{
		APawn* Pawn = LocalPC->GetPawn();
		AFGCharacterPlayer* Char = Cast<AFGCharacterPlayer>(Pawn);
		if (!IsValid(Char))
		{
			if (AFGDriveablePawn* Driveable = Cast<AFGDriveablePawn>(Pawn))
			{
				Char = Driveable->GetDriver();
			}
		}
		if (IsValid(Char))
		{
			QuickMountOrStowSledOnAuthority(Char);
		}
		return;
	}
	if (ACupSledPlayerBridgeActor* Bridge = FindPlayerBridgeForController(World, LocalPC))
	{
		Bridge->Server_QuickMountOrStowSled();
	}
}

void UCupSledSubsystem::RequestRespawn(bool bSummitStart)
{
	UWorld* World = GetWorld();
	if (!IsValid(World) || World->bIsTearingDown)
	{
		return;
	}
	APlayerController* LocalPC = World->GetFirstPlayerController();
	if (!IsValid(LocalPC))
	{
		return;
	}
	if (LocalPC->HasAuthority())
	{
		APawn* Pawn = LocalPC->GetPawn();
		AFGCharacterPlayer* Char = Cast<AFGCharacterPlayer>(Pawn);
		if (!IsValid(Char))
		{
			if (AFGDriveablePawn* Driveable = Cast<AFGDriveablePawn>(Pawn))
			{
				Char = Driveable->GetDriver();
			}
		}
		if (IsValid(Char))
		{
			FString IgnoredMsg;
			RespawnPlayerToPointOnAuthority(Char, bSummitStart, IgnoredMsg);
		}
		return;
	}
	if (ACupSledPlayerBridgeActor* Bridge = FindPlayerBridgeForController(World, LocalPC))
	{
		Bridge->Server_RequestRespawn(bSummitStart);
	}
}

void UCupSledSubsystem::QuickMountOrStowSledOnAuthority(AFGCharacterPlayer* Player)
{
	UWorld* World = GetWorld();
	if (!IsValid(World) || World->bIsTearingDown || World->GetNetMode() == NM_Client || !IsValid(Player) ||
	    Player->IsActorBeingDestroyed() || !Player->IsAliveAndWell())
	{
		return;
	}

	auto SendPlayerToast = [&](const FString& Msg)
	{
		if (AController* Ctrl = Player->GetController(); IsValid(Ctrl))
		{
			if (Ctrl->IsLocalController())
			{
				OnClientHudToast(Msg);
			}
			else if (ACupSledPlayerBridgeActor* Bridge = FindPlayerBridgeForController(World, Ctrl))
			{
				Bridge->Client_ShowHudToast(Msg);
			}
		}
	};

	// Check if currently in an active ragdoll wipeout for a sled, and capture its cart before standing up.
	AFGWheeledVehicle* WipeoutCart = nullptr;
	ClearRagdollWipeoutsForPlayer(Player, WipeoutCart);
	if (Player->IsRagdolled())
	{
		Player->RagdollCharacter(false);
	}

	AFGWheeledVehicle* CurrentCart = WipeoutCart;
	if (!IsValid(CurrentCart))
	{
		for (const auto& Pair : TrackedSleds)
		{
			AFGWheeledVehicle* Candidate = Pair.Value.Cart.Get();
			if (IsValid(Candidate) && !Candidate->IsActorBeingDestroyed() && Candidate->GetDriver() == Player)
			{
				CurrentCart = Candidate;
				break;
			}
		}
	}

	if (IsValid(CurrentCart))
	{
		const FPersonalSledRecord* RecordPtr = PersonalSleds.Find(Player);
		const bool bIsGold = (RecordPtr != nullptr && RecordPtr->Cart.Get() == CurrentCart)
		                         ? RecordPtr->bIsGold
		                         : CurrentCart->GetClass()->GetName().Contains(TEXT("Gold"), ESearchCase::IgnoreCase);
		const bool bPreferArms =
		    (RecordPtr != nullptr && RecordPtr->Cart.Get() == CurrentCart) ? RecordPtr->bCameFromArmsSlot : false;

		if (CurrentCart->GetDriver() == Player)
		{
			if (VisualAdapter && !IsRunningDedicatedServer())
			{
				VisualAdapter->RestoreDriverPoseForCart(CurrentCart);
			}
			if (CameraAdapter && !IsRunningDedicatedServer() && CurrentCart->IsLocallyControlled())
			{
				CameraAdapter->SyncControllerToLastCamera(CurrentCart);
			}
			CurrentCart->DriverLeave(false);
		}

		PersonalSleds.Remove(Player);
		if (ReturnGolfCartToPlayerInventory(Player, bIsGold, bPreferArms))
		{
			if (const uint32* FoundId = CartToIdMap.Find(CurrentCart))
			{
				UntrackCart(*FoundId, CurrentCart, false);
			}
			CurrentCart->Destroy();
		}
		else
		{
			CurrentCart->ClearFlags(RF_Transient);
			SendPlayerToast(TEXT("Inventory full - sled left on ground"));
		}
		return;
	}

	if (Player->IsDrivingVehicle())
	{
		return;
	}

	// Single-sled enforcement: stow any leftover personal sled back into inventory before mounting.
	if (FPersonalSledRecord* OldRec = PersonalSleds.Find(Player))
	{
		AFGWheeledVehicle* OldCart = OldRec->Cart.Get();
		const bool bOldGold = OldRec->bIsGold;
		const bool bOldArms = OldRec->bCameFromArmsSlot;
		PersonalSleds.Remove(Player);
		if (IsValid(OldCart) && !OldCart->IsActorBeingDestroyed() && !OldCart->HasActiveDriver())
		{
			if (ReturnGolfCartToPlayerInventory(Player, bOldGold, bOldArms))
			{
				if (const uint32* FoundId = CartToIdMap.Find(OldCart))
				{
					UntrackCart(*FoundId, OldCart, false);
				}
				OldCart->Destroy();
			}
			else
			{
				// Inventory full: remount existing personal sled only if nearby so we never teleport across the map.
				const bool bOldCartNearby = FVector::DistSquared(OldCart->GetActorLocation(),
				                                                 Player->GetActorLocation()) <= FMath::Square(600.0);
				if (bOldCartNearby && OldCart->DriverEnter(Player))
				{
					FPersonalSledRecord ReusedRec;
					ReusedRec.Cart = OldCart;
					ReusedRec.bIsGold = bOldGold;
					ReusedRec.bCameFromArmsSlot = bOldArms;
					PersonalSleds.FindOrAdd(Player) = ReusedRec;
				}
				else
				{
					OldCart->ClearFlags(RF_Transient);
					SendPlayerToast(TEXT("Inventory full - existing sled left on ground"));
				}
				return;
			}
		}
	}

	bool bIsGold = false;
	bool bFromArms = false;
	if (!TryConsumeGolfCartFromPlayer(Player, bIsGold, bFromArms))
	{
		SendPlayerToast(TEXT("Need a Factory Cart in inventory to sled!"));
		return;
	}

	EnsureGolfCartClassesLoaded();
	TSubclassOf<AFGWheeledVehicle> CartClass = bIsGold ? CachedGolfCartGoldClass : CachedGolfCartClass;
	if (!CartClass)
	{
		CartClass = CachedGolfCartClass;
	}
	if (!CartClass)
	{
		ReturnGolfCartToPlayerInventory(Player, bIsGold, bFromArms);
		UE_LOG(LogFactoryCartSledding, Warning, TEXT("QuickMount: failed to load BP_Golfcart_C"));
		return;
	}

	const FVector SpawnLoc = Player->GetActorLocation() + FVector(0.0, 0.0, 32.0);
	const FRotator SpawnRot(0.0, Player->GetActorRotation().Yaw, 0.0);
	FActorSpawnParameters Params;
	Params.ObjectFlags |= RF_Transient;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
	AFGWheeledVehicle* NewCart = World->SpawnActor<AFGWheeledVehicle>(CartClass, SpawnLoc, SpawnRot, Params);
	if (!IsValid(NewCart))
	{
		ReturnGolfCartToPlayerInventory(Player, bIsGold, bFromArms);
		return;
	}

	const FVector ActualSpawnLoc = NewCart->GetActorLocation();
	if (FVector::DistSquared(ActualSpawnLoc, SpawnLoc) > FMath::Square(250.0) ||
	    ActualSpawnLoc.Z < Player->GetActorLocation().Z - 60.0)
	{
		NewCart->SetActorLocationAndRotation(SpawnLoc, SpawnRot, false, nullptr, ETeleportType::TeleportPhysics);
	}

	TryRegisterCart(NewCart);
	FCupSledVisualAdapter::SkipCartFoldAnimation(NewCart);

	if (NewCart->DriverEnter(Player))
	{
		FPersonalSledRecord NewRec;
		NewRec.Cart = NewCart;
		NewRec.bIsGold = bIsGold;
		NewRec.bCameFromArmsSlot = bFromArms;
		PersonalSleds.FindOrAdd(Player) = NewRec;
	}
	else
	{
		if (const uint32* FoundId = CartToIdMap.Find(NewCart))
		{
			UntrackCart(*FoundId, NewCart, false);
		}
		NewCart->Destroy();
		ReturnGolfCartToPlayerInventory(Player, bIsGold, bFromArms);
	}
}

bool UCupSledSubsystem::RespawnPlayerToPointOnAuthority(AFGCharacterPlayer* Player, bool bSummitStart,
                                                        FString& OutMessage)
{
	UWorld* World = GetWorld();
	if (!IsValid(World) || World->bIsTearingDown || World->GetNetMode() == NM_Client || !IsValid(Player) ||
	    Player->IsActorBeingDestroyed() || !Player->IsAliveAndWell())
	{
		OutMessage = TEXT("Unable to respawn player right now.");
		return false;
	}

	TArray<ACupSledRespawnPointBuildable*> Points;
	GetWorldRespawnPoints(Points);
	if (Points.IsEmpty())
	{
		OutMessage = TEXT("No Respawn Points placed in world.");
		return false;
	}

	ACupSledRespawnPointBuildable* TargetPt = nullptr;
	if (bSummitStart)
	{
		TargetPt = Points[0];
	}
	else
	{
		if (const TWeakObjectPtr<ACupSledRespawnPointBuildable>* SavedPtr = PlayerLastCheckpoints.Find(Player))
		{
			ACupSledRespawnPointBuildable* SavedPt = SavedPtr->Get();
			if (IsValid(SavedPt) && !SavedPt->IsActorBeingDestroyed() && !SavedPt->GetIsDismantled())
			{
				TargetPt = SavedPt;
			}
		}
		if (!IsValid(TargetPt))
		{
			const FVector RefLoc = Player->GetActorLocation();
			double BestDistSq = TNumericLimits<double>::Max();
			for (ACupSledRespawnPointBuildable* Pt : Points)
			{
				const double DistSq = FVector::DistSquared(RefLoc, Pt->GetActorLocation());
				if (DistSq < BestDistSq)
				{
					BestDistSq = DistSq;
					TargetPt = Pt;
				}
			}
		}
	}

	if (!IsValid(TargetPt))
	{
		OutMessage = TEXT("No valid Respawn Point available.");
		return false;
	}

	AFGWheeledVehicle* WipeoutCart = nullptr;
	ClearRagdollWipeoutsForPlayer(Player, WipeoutCart);
	if (Player->IsRagdolled())
	{
		Player->RagdollCharacter(false);
	}

	AFGWheeledVehicle* CurrentCart = nullptr;
	for (const auto& Pair : TrackedSleds)
	{
		AFGWheeledVehicle* Candidate = Pair.Value.Cart.Get();
		if (IsValid(Candidate) && !Candidate->IsActorBeingDestroyed() && Candidate->GetDriver() == Player)
		{
			CurrentCart = Candidate;
			break;
		}
	}

	if (!IsValid(CurrentCart) && Player->IsDrivingVehicle())
	{
		OutMessage = TEXT("Exit your non-sled vehicle first.");
		return false;
	}

	const FVector DestLoc = TargetPt->GetRespawnSpawnLocation();
	const FRotator DestRot = TargetPt->GetRespawnSpawnRotation();
	if (!IsValid(CurrentCart) && IsValid(WipeoutCart) && !WipeoutCart->IsActorBeingDestroyed() &&
	    !WipeoutCart->HasActiveDriver())
	{
		if (USkeletalMeshComponent* WipeMesh = WipeoutCart->GetMesh(); IsValid(WipeMesh))
		{
			WipeMesh->SetAllPhysicsLinearVelocity(FVector::ZeroVector);
			WipeMesh->SetAllPhysicsAngularVelocityInDegrees(FVector::ZeroVector);
		}
		WipeoutCart->SetActorLocationAndRotation(DestLoc, DestRot, false, nullptr, ETeleportType::TeleportPhysics);
		Player->SetActorLocationAndRotation(DestLoc, DestRot, false, nullptr, ETeleportType::TeleportPhysics);
		if (WipeoutCart->DriverEnter(Player))
		{
			CurrentCart = WipeoutCart;
		}
		else
		{
			WipeoutCart->ClearFlags(RF_Transient);
		}
	}
	if (!IsValid(CurrentCart))
	{
		Player->SetActorLocationAndRotation(DestLoc, DestRot, false, nullptr, ETeleportType::TeleportPhysics);
		QuickMountOrStowSledOnAuthority(Player);
		for (const auto& Pair : TrackedSleds)
		{
			AFGWheeledVehicle* Candidate = Pair.Value.Cart.Get();
			if (IsValid(Candidate) && !Candidate->IsActorBeingDestroyed() && Candidate->GetDriver() == Player)
			{
				CurrentCart = Candidate;
				break;
			}
		}
	}

	if (IsValid(CurrentCart))
	{
		if (USkeletalMeshComponent* CartMesh = CurrentCart->GetMesh(); IsValid(CartMesh))
		{
			CartMesh->SetAllPhysicsLinearVelocity(FVector::ZeroVector);
			CartMesh->SetAllPhysicsAngularVelocityInDegrees(FVector::ZeroVector);
		}
		CurrentCart->SetActorLocationAndRotation(DestLoc, DestRot, false, nullptr, ETeleportType::TeleportPhysics);
		if (USkeletalMeshComponent* CartMesh = CurrentCart->GetMesh(); IsValid(CartMesh))
		{
			CartMesh->SetAllPhysicsLinearVelocity(FVector::ZeroVector);
			CartMesh->SetAllPhysicsAngularVelocityInDegrees(FVector::ZeroVector);
		}
		FCupSledVehicleAccess::ClearHonkStatus(CurrentCart);
		if (const uint32* FoundId = CartToIdMap.Find(CurrentCart))
		{
			if (FTrackedSled* Entry = TrackedSleds.Find(*FoundId))
			{
				Entry->bPendingResetSimState = true;
				Entry->LatestSimState = CupSled::Core::FSledSimState{};
				Entry->GrindTrack.Reset();
				Entry->LastInput = CupSled::Core::FSledInputState{};
			}
		}
	}

	PlayerLastCheckpoints.FindOrAdd(Player) = TargetPt;

	AController* PlayerCtrl = IsValid(CurrentCart) ? CurrentCart->GetController() : Player->GetController();
	if (ACupSledPlayerBridgeActor* Bridge = FindPlayerBridgeForController(World, PlayerCtrl))
	{
		Bridge->Client_OnRespawned(CurrentCart, static_cast<float>(DestRot.Yaw), TargetPt->GetPointName());
	}
	else if (IsValid(PlayerCtrl) && PlayerCtrl->IsLocalController())
	{
		OnClientRespawned(CurrentCart, static_cast<float>(DestRot.Yaw), TargetPt->GetPointName());
	}

	OutMessage = FString::Printf(TEXT("Warped to %s: %s"), bSummitStart ? TEXT("Summit") : TEXT("Checkpoint"),
	                             *TargetPt->GetPointName());
	return true;
}

void UCupSledSubsystem::OnClientRespawned(AFGWheeledVehicle* RespawnedCart, float TargetYawDeg,
                                          const FString& PointLabel)
{
#if !UE_SERVER
	if (IsRunningDedicatedServer())
	{
		return;
	}
	if (AFGWheeledVehicle* TargetCart = IsValid(RespawnedCart) ? RespawnedCart : LocalComboCart.Get();
	    IsValid(TargetCart))
	{
		if (USkeletalMeshComponent* CartMesh = TargetCart->GetMesh(); IsValid(CartMesh))
		{
			CartMesh->SetAllPhysicsLinearVelocity(FVector::ZeroVector);
			CartMesh->SetAllPhysicsAngularVelocityInDegrees(FVector::ZeroVector);
		}
		if (const uint32* FoundId = CartToIdMap.Find(TargetCart))
		{
			if (FTrackedSled* Entry = TrackedSleds.Find(*FoundId))
			{
				Entry->bPendingResetSimState = true;
				Entry->LatestSimState = CupSled::Core::FSledSimState{};
				Entry->GrindTrack.Reset();
				Entry->LastInput = CupSled::Core::FSledInputState{};
			}
		}
	}
	if (CameraAdapter)
	{
		CameraAdapter->SnapCameraBehindYaw(static_cast<double>(TargetYawDeg));
	}
	bRespawnKeyHeld = false;
	bRespawnHoldFired = false;
	RespawnHoldSec = 0.0f;

	const int32 PreservedScore = LocalComboState.SessionScore;
	LocalComboState = CupSled::Core::FSledComboState{};
	LocalComboState.SessionScore = PreservedScore;
	LocalComboState.SwitchBonusMultiplier = ActiveProfile.Tuning.SwitchTrickBonusMultiplier;
	LocalTricksitTracker.Reset();

	const FString Toast = PointLabel.IsEmpty() ? TEXT("RESPAWNED") : FString::Printf(TEXT("RESPAWN: %s"), *PointLabel);
	const FTCHARToUTF8 ToastUtf8(*Toast);
	LocalComboState.LandmarkBannerText.assign(ToastUtf8.Get(), ToastUtf8.Length());
	LocalComboState.LandmarkBannerTimerSec = 2.0;
#else
	(void)RespawnedCart;
	(void)TargetYawDeg;
	(void)PointLabel;
#endif
}

bool UCupSledSubsystem::IsDriverInActiveRagdollWipeout(const AFGCharacterPlayer* Driver) const
{
	if (!IsValid(Driver))
	{
		return false;
	}
	for (const FActiveRagdollWipeout& Entry : ActiveRagdollWipeouts)
	{
		if (Entry.Driver.Get() == Driver)
		{
			return true;
		}
	}
	return false;
}

void UCupSledSubsystem::TriggerRagdollWipeoutOnAuthority(AFGWheeledVehicle* Cart, const FVector& LaunchVelocity,
                                                         float DurationSec)
{
	UWorld* World = GetWorld();
	if (!IsValid(World) || World->GetNetMode() == NM_Client || !IsValid(Cart) || Cart->IsActorBeingDestroyed())
	{
		return;
	}

	if (!Cart->HasActiveDriver())
	{
		return;
	}

	AFGCharacterPlayer* Driver = Cart->GetDriver();
	if (!IsValid(Driver) || Driver->IsActorBeingDestroyed() || !Driver->IsAliveAndWell())
	{
		return;
	}

	for (const FActiveRagdollWipeout& Existing : ActiveRagdollWipeouts)
	{
		if (Existing.Cart.Get() == Cart || Existing.Driver.Get() == Driver)
		{
			return;
		}
	}

	if (VisualAdapter && !IsRunningDedicatedServer())
	{
		VisualAdapter->RestoreDriverPoseForCart(Cart);
	}
	if (CameraAdapter && !IsRunningDedicatedServer() && Cart->IsLocallyControlled())
	{
		CameraAdapter->SyncControllerToLastCamera(Cart);
	}

	const FVector SafeLaunch = LaunchVelocity.ContainsNaN() ? FVector::ZeroVector : LaunchVelocity;
	const float SafeDur = FMath::IsFinite(DurationSec) ? DurationSec : 1.6f;
	const FVector ClampedLaunch = SafeLaunch.GetClampedToMaxSize(1600.0) + FVector(0.0, 0.0, 220.0);
	if (!Cart->DriverLeave(false))
	{
		return;
	}

	FCupSledVehicleAccess::ClearHonkStatus(Cart);

	FCollisionQueryParams EjectQuery(SCENE_QUERY_STAT(CupSledRagdollEject), false);
	EjectQuery.AddIgnoredActor(Cart);
	EjectQuery.AddIgnoredActor(Driver);
	const FCollisionResponseParams EjectRespParams = FCupSledSplineFinder::MakeSolidWorldResponseParams();
	const FVector EjectStart = Driver->GetActorLocation() + FVector(0.0, 0.0, 35.0);
	const FVector EjectTarget = Driver->GetActorLocation() + FVector(0.0, 0.0, 95.0);
	FHitResult EjectHit;
	const FVector SafeEjectPos =
	    World->SweepSingleByChannel(EjectHit, EjectStart, EjectTarget, FQuat::Identity, ECC_Vehicle,
	                                FCollisionShape::MakeSphere(28.0f), EjectQuery, EjectRespParams)
	        ? EjectHit.Location
	        : EjectTarget;

	Driver->SetActorLocation(SafeEjectPos, false, nullptr, ETeleportType::TeleportPhysics);
	Driver->RagdollCharacter(true);

	FVector InitialSafePos = SafeEjectPos;
	FActiveRagdollWipeout Wipe;
	Wipe.Cart = Cart;
	Wipe.Driver = Driver;
	if (USkeletalMeshComponent* Mesh3P = Driver->GetMesh3P(); IsValid(Mesh3P) && Mesh3P->IsSimulatingPhysics())
	{
		Wipe.SavedStaticResponse = Mesh3P->GetCollisionResponseToChannel(ECC_WorldStatic);
		Wipe.SavedDynamicResponse = Mesh3P->GetCollisionResponseToChannel(ECC_WorldDynamic);
		Wipe.bSavedCollisionResponses = true;
		Mesh3P->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Block);
		Mesh3P->SetCollisionResponseToChannel(ECC_WorldDynamic, ECR_Block);
		Mesh3P->SetAllUseCCD(true);
		Mesh3P->SetAllPhysicsLinearVelocity(ClampedLaunch);
		Mesh3P->SetAllPhysicsAngularVelocityInDegrees(FVector(FMath::FRandRange(-200.0f, 200.0f),
		                                                      FMath::FRandRange(-200.0f, 200.0f),
		                                                      FMath::FRandRange(-160.0f, 160.0f)));
		InitialSafePos = Mesh3P->GetComponentLocation();
	}

	Wipe.LastSafePos = InitialSafePos;
	Wipe.RemainingSec = FMath::Clamp(SafeDur, 0.5f, 8.0f);
	Wipe.bStandingUp = false;
	Wipe.RemountRetrySec = 0.0f;
	Wipe.RemountElapsedSec = 0.0f;
	ActiveRagdollWipeouts.Add(MoveTemp(Wipe));
}

void UCupSledSubsystem::CancelWipeoutAndRemountOnAuthority(AFGCharacterPlayer* Player)
{
	UWorld* World = GetWorld();
	if (!IsValid(World) || World->GetNetMode() == NM_Client || !IsValid(Player) || Player->IsActorBeingDestroyed())
	{
		return;
	}

	for (FActiveRagdollWipeout& Entry : ActiveRagdollWipeouts)
	{
		if (Entry.Driver.Get() == Player)
		{
			Entry.RemainingSec = 0.0f;
			if (!Entry.bStandingUp)
			{
				Entry.bStandingUp = true;
				Entry.RemountRetrySec = 0.0f;
				Entry.RemountElapsedSec = 0.0f;
				Player->RagdollCharacter(false);
				if (USkeletalMeshComponent* Mesh3P = Player->GetMesh3P(); IsValid(Mesh3P))
				{
					Mesh3P->SetAllUseCCD(false);
					if (Entry.bSavedCollisionResponses)
					{
						Mesh3P->SetCollisionResponseToChannel(ECC_WorldStatic, Entry.SavedStaticResponse);
						Mesh3P->SetCollisionResponseToChannel(ECC_WorldDynamic, Entry.SavedDynamicResponse);
						Entry.bSavedCollisionResponses = false;
					}
				}
			}
		}
	}

	if (Player->IsDrivingVehicle())
	{
		if (AFGWheeledVehicle* Cart = Cast<AFGWheeledVehicle>(Player->GetDrivenVehicle()); IsValid(Cart))
		{
			if (const uint32* FoundId = CartToIdMap.Find(Cart))
			{
				if (FTrackedSled* Entry = TrackedSleds.Find(*FoundId))
				{
					Entry->bPendingResetSimState = true;
					Entry->LatestSimState.bIsWipedOut = false;
				}
			}
		}
	}
}

static bool ResolveSafeTagTraceRay(const UWorld* World, const AFGCharacterPlayer* Player, const FVector& TraceStart,
                                   const FVector& TraceEnd, FVector& OutSafeStart, FVector& OutSafeEnd)
{
	if (!IsValid(World) || World->bIsTearingDown || World->GetNetMode() == NM_Client || !IsValid(Player) ||
	    Player->IsActorBeingDestroyed())
	{
		return false;
	}
	if (TraceStart.ContainsNaN() || TraceEnd.ContainsNaN())
	{
		return false;
	}

	OutSafeStart = TraceStart;
	if (FVector::DistSquared(OutSafeStart, Player->GetActorLocation()) > 600.0 * 600.0)
	{
		OutSafeStart = Player->GetActorLocation() + FVector(0.0, 0.0, 64.0);
	}
	const FVector SafeDir = (TraceEnd - TraceStart).GetSafeNormal();
	if (SafeDir.IsNearlyZero())
	{
		return false;
	}
	OutSafeEnd = OutSafeStart + SafeDir * FMath::Min(3500.0, (TraceEnd - TraceStart).Size());
	return true;
}

void UCupSledSubsystem::ToggleGrindTagOnAuthority(AFGCharacterPlayer* Player, const FVector& TraceStart,
                                                  const FVector& TraceEnd)
{
	UWorld* World = GetWorld();
	FVector SafeStart = FVector::ZeroVector;
	FVector SafeEnd = FVector::ZeroVector;
	if (!ResolveSafeTagTraceRay(World, Player, TraceStart, TraceEnd, SafeStart, SafeEnd))
	{
		return;
	}

	FCupSledGrindTagResult TagResult;
	if (!FCupSledSplineFinder::TryToggleGrindTagAlongRay(World, Player, SafeStart, SafeEnd, TagResult) ||
	    !TagResult.bSuccess)
	{
		return;
	}

	if (APlayerController* PC = Cast<APlayerController>(Player->GetController()); IsValid(PC))
	{
		if (PC->IsLocalController())
		{
			OnClientGrindTagToggled(TagResult.ToastMessage, TagResult.BoxCenter, TagResult.BoxExtent, TagResult.BoxRot,
			                        TagResult.bGrindEnabled);
		}
		else if (ACupSledPlayerBridgeActor* Bridge = FindPlayerBridgeForController(World, PC))
		{
			Bridge->Client_OnGrindTagToggled(TagResult.ToastMessage, TagResult.BoxCenter, TagResult.BoxExtent,
			                                 TagResult.BoxRot, TagResult.bGrindEnabled);
		}
	}
}

void UCupSledSubsystem::OnClientGrindTagToggled(const FString& ToastMessage, const FVector& BoxCenter,
                                                const FVector& BoxExtent, const FQuat& BoxRot, bool bGrindEnabled)
{
#if !UE_SERVER
	if (IsRunningDedicatedServer())
	{
		return;
	}
	GrindTagFlashTimerSec = 2.2f;
	bGrindTagFlashEnabled = bGrindEnabled;
	GrindTagFlashCenter = BoxCenter;
	GrindTagFlashExtent = BoxExtent;
	GrindTagFlashRot = BoxRot;

	OnClientHudToast(ToastMessage);
#else
	(void)ToastMessage;
	(void)BoxCenter;
	(void)BoxExtent;
	(void)BoxRot;
	(void)bGrindEnabled;
#endif
}

void UCupSledSubsystem::ToggleVertTagOnAuthority(AFGCharacterPlayer* Player, const FVector& TraceStart,
                                                 const FVector& TraceEnd)
{
	UWorld* World = GetWorld();
	FVector SafeStart = FVector::ZeroVector;
	FVector SafeEnd = FVector::ZeroVector;
	if (!ResolveSafeTagTraceRay(World, Player, TraceStart, TraceEnd, SafeStart, SafeEnd))
	{
		return;
	}

	FCupSledVertTagResult TagResult;
	if (!FCupSledSplineFinder::TryToggleVertTagAlongRay(World, Player, SafeStart, SafeEnd, TagResult) ||
	    !TagResult.bSuccess)
	{
		return;
	}

	if (APlayerController* PC = Cast<APlayerController>(Player->GetController()); IsValid(PC))
	{
		if (PC->IsLocalController())
		{
			OnClientVertTagToggled(TagResult.ToastMessage, TagResult.BoxCenter, TagResult.BoxExtent, TagResult.BoxRot,
			                       TagResult.TagMode);
		}
		else if (ACupSledPlayerBridgeActor* Bridge = FindPlayerBridgeForController(World, PC))
		{
			Bridge->Client_OnVertTagToggled(TagResult.ToastMessage, TagResult.BoxCenter, TagResult.BoxExtent,
			                                TagResult.BoxRot, TagResult.TagMode);
		}
	}
}

void UCupSledSubsystem::OnClientVertTagToggled(const FString& ToastMessage, const FVector& BoxCenter,
                                               const FVector& BoxExtent, const FQuat& BoxRot, uint8 TagMode)
{
#if !UE_SERVER
	if (IsRunningDedicatedServer())
	{
		return;
	}
	VertTagFlashTimerSec = 2.2f;
	VertTagFlashMode = TagMode;
	VertTagFlashCenter = BoxCenter;
	VertTagFlashExtent = BoxExtent;
	VertTagFlashRot = BoxRot;

	OnClientHudToast(ToastMessage);
#else
	(void)ToastMessage;
	(void)BoxCenter;
	(void)BoxExtent;
	(void)BoxRot;
	(void)TagMode;
#endif
}

void UCupSledSubsystem::OnClientHudToast(const FString& ToastMessage)
{
#if !UE_SERVER
	if (IsRunningDedicatedServer() || ToastMessage.IsEmpty())
	{
		return;
	}
	const FTCHARToUTF8 ToastUtf8(*ToastMessage);
	LocalComboState.LandmarkBannerText.assign(ToastUtf8.Get(), ToastUtf8.Length());
	LocalComboState.LandmarkBannerTimerSec = 2.2;
#else
	(void)ToastMessage;
#endif
}

void UCupSledSubsystem::TickRagdollWipeouts(float DeltaTime)
{
	if (ActiveRagdollWipeouts.IsEmpty())
	{
		return;
	}

	UWorld* World = GetWorld();
	if (!IsValid(World) || World->bIsTearingDown || World->GetNetMode() == NM_Client)
	{
		ActiveRagdollWipeouts.Empty();
		return;
	}

	const FCollisionResponseParams GroundRespParams = FCupSledSplineFinder::MakeSolidWorldResponseParams();

	for (int32 i = ActiveRagdollWipeouts.Num() - 1; i >= 0; --i)
	{
		FActiveRagdollWipeout& Entry = ActiveRagdollWipeouts[i];
		AFGWheeledVehicle* Cart = Entry.Cart.Get();
		AFGCharacterPlayer* Driver = Entry.Driver.Get();

		auto RestoreRagdollMesh = [](FActiveRagdollWipeout& WipeItem, AFGCharacterPlayer* Char)
		{
			if (IsValid(Char))
			{
				if (USkeletalMeshComponent* Mesh3P = Char->GetMesh3P(); IsValid(Mesh3P))
				{
					Mesh3P->SetAllUseCCD(false);
					if (WipeItem.bSavedCollisionResponses)
					{
						Mesh3P->SetCollisionResponseToChannel(ECC_WorldStatic, WipeItem.SavedStaticResponse);
						Mesh3P->SetCollisionResponseToChannel(ECC_WorldDynamic, WipeItem.SavedDynamicResponse);
						WipeItem.bSavedCollisionResponses = false;
					}
				}
			}
		};

		if (!IsValid(Cart) || Cart->IsActorBeingDestroyed() || !IsValid(Driver) || Driver->IsActorBeingDestroyed() ||
		    !Driver->IsAliveAndWell() || Driver->IsDrivingVehicle() || (Cart->HasActiveDriver() && !Entry.bStandingUp))
		{
			RestoreRagdollMesh(Entry, Driver);
			ActiveRagdollWipeouts.RemoveAtSwap(i);
			continue;
		}

		if (!Entry.bStandingUp)
		{
			Entry.RemainingSec -= DeltaTime;
			if (Entry.RemainingSec > 0.0f)
			{
				// Prevent vanilla stand-up timer from ending a long custom wipeout early.
				if (!Driver->IsRagdolled())
				{
					Driver->RagdollCharacter(true);
				}

				if (USkeletalMeshComponent* Mesh3P = Driver->GetMesh3P();
				    IsValid(Mesh3P) && Mesh3P->IsSimulatingPhysics())
				{
					Mesh3P->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Block);
					Mesh3P->SetCollisionResponseToChannel(ECC_WorldDynamic, ECR_Block);
					Mesh3P->SetAllUseCCD(true);

					const FVector CurPos = Mesh3P->GetComponentLocation();
					FCollisionQueryParams TunnelQuery(SCENE_QUERY_STAT(CupSledRagdollFloorClamp), false);
					TunnelQuery.AddIgnoredActor(Driver);
					TunnelQuery.AddIgnoredActor(Cart);
					FHitResult TunnelHit;
					if (!Entry.LastSafePos.IsNearlyZero() &&
					    FVector::DistSquared(Entry.LastSafePos, CurPos) > (12.0 * 12.0) &&
					    World->LineTraceSingleByChannel(TunnelHit, Entry.LastSafePos, CurPos, ECC_Vehicle, TunnelQuery,
					                                    GroundRespParams) &&
					    !TunnelHit.bStartPenetrating)
					{
						const FVector SafePos = TunnelHit.ImpactPoint + TunnelHit.ImpactNormal * 38.0;
						const FVector CurVel = Mesh3P->GetPhysicsLinearVelocity();
						Mesh3P->SetWorldLocation(SafePos, false, nullptr, ETeleportType::TeleportPhysics);
						Mesh3P->SetAllPhysicsLinearVelocity(CurVel * 0.25f);
						Entry.LastSafePos = SafePos;
					}
					else if (CurPos.Z < Entry.LastSafePos.Z - 180.0)
					{
						FHitResult FloorHit;
						if (World->LineTraceSingleByChannel(FloorHit, Entry.LastSafePos + FVector(0.0, 0.0, 60.0),
						                                    Entry.LastSafePos - FVector(0.0, 0.0, 320.0), ECC_Vehicle,
						                                    TunnelQuery, GroundRespParams))
						{
							const FVector SafePos = FloorHit.ImpactPoint + FVector(0.0, 0.0, 48.0);
							Mesh3P->SetWorldLocation(SafePos, false, nullptr, ETeleportType::TeleportPhysics);
							Mesh3P->SetAllPhysicsLinearVelocity(FVector::ZeroVector);
							Entry.LastSafePos = SafePos;
						}
						else
						{
							Entry.LastSafePos = CurPos;
						}
					}
					else
					{
						Entry.LastSafePos = CurPos;
					}
				}
			}
			else
			{
				Entry.bStandingUp = true;
				Entry.RemountRetrySec = 0.08f;
				Entry.RemountElapsedSec = 0.0f;
				Driver->RagdollCharacter(false);
				RestoreRagdollMesh(Entry, Driver);
			}
		}
		else
		{
			Entry.RemountRetrySec -= DeltaTime;
			Entry.RemountElapsedSec += DeltaTime;
			if (Entry.RemountElapsedSec > 1.2f)
			{
				RestoreRagdollMesh(Entry, Driver);
				ActiveRagdollWipeouts.RemoveAtSwap(i);
				continue;
			}

			if (Entry.RemountRetrySec <= 0.0f)
			{
				if (Driver->IsRagdolled())
				{
					Driver->RagdollCharacter(false);
					Entry.RemountRetrySec = 0.08f;
					continue;
				}

				if (USkeletalMeshComponent* CartMesh = Cart->GetMesh(); IsValid(CartMesh))
				{
					CartMesh->SetAllPhysicsLinearVelocity(FVector::ZeroVector);
					CartMesh->SetAllPhysicsAngularVelocityInDegrees(FVector::ZeroVector);
				}

				const FVector DriverLoc = Driver->GetActorLocation();
				FCollisionQueryParams RemountQuery(SCENE_QUERY_STAT(CupSledRagdollRemount), false);
				RemountQuery.AddIgnoredActor(Cart);
				RemountQuery.AddIgnoredActor(Driver);
				FHitResult RemountFloorHit;
				const bool bHitRemountFloor =
				    World->LineTraceSingleByChannel(RemountFloorHit, DriverLoc + FVector(0.0, 0.0, 65.0),
				                                    DriverLoc - FVector(0.0, 0.0, 300.0), ECC_Vehicle, RemountQuery,
				                                    GroundRespParams) &&
				    RemountFloorHit.ImpactPoint.Z <= (DriverLoc.Z + 55.0);
				const FVector SpawnLoc = bHitRemountFloor ? (RemountFloorHit.ImpactPoint + FVector(0.0, 0.0, 45.0))
				                                          : (DriverLoc + FVector(0.0, 0.0, 45.0));
				const FRotator FlatYaw(0.0f, Driver->GetActorRotation().Yaw, 0.0f);
				Cart->SetActorLocationAndRotation(SpawnLoc, FlatYaw, false, nullptr, ETeleportType::TeleportPhysics);

				if (USkeletalMeshComponent* CartMesh = Cart->GetMesh(); IsValid(CartMesh))
				{
					CartMesh->SetAllPhysicsLinearVelocity(FVector::ZeroVector);
					CartMesh->SetAllPhysicsAngularVelocityInDegrees(FVector::ZeroVector);
				}

				FCupSledVehicleAccess::ClearHonkStatus(Cart);

				if (Cart->CanDriverEnter(Driver) && Cart->DriverEnter(Driver))
				{
					if (const uint32* FoundId = CartToIdMap.Find(Cart))
					{
						if (FTrackedSled* Tracked = TrackedSleds.Find(*FoundId))
						{
							Tracked->bPendingResetSimState = true;
							Tracked->LatestSimState.bIsWipedOut = false;
						}
					}
					ActiveRagdollWipeouts.RemoveAtSwap(i);
				}
				else
				{
					Entry.RemountRetrySec = 0.08f;
				}
			}
		}
	}
}

void UCupSledSubsystem::HandleGameModeLogout(AGameModeBase* GameMode, AController* Exiting)
{
	UWorld* World = GetWorld();
	if (!IsValid(World) || World->bIsTearingDown || GExitPurge || World->GetNetMode() == NM_Client ||
	    !IsValid(Exiting) || GameMode != World->GetAuthGameMode())
	{
		return;
	}

	// Never clean up the local host controller when exiting/tearing down a standalone or listen-server session.
	if (Exiting->IsLocalController())
	{
		return;
	}

	AFGCharacterPlayer* OfflineChar = nullptr;
	if (TWeakObjectPtr<AFGCharacterPlayer>* TrackedPtr = ActiveControllerCharacters.Find(Exiting))
	{
		OfflineChar = TrackedPtr->Get();
		ActiveControllerCharacters.Remove(Exiting);
	}
	if (!IsValid(OfflineChar))
	{
		APawn* ExitingPawn = Exiting->GetPawn();
		OfflineChar = Cast<AFGCharacterPlayer>(ExitingPawn);
		if (!IsValid(OfflineChar))
		{
			if (AFGDriveablePawn* Driveable = Cast<AFGDriveablePawn>(ExitingPawn))
			{
				OfflineChar = Driveable->GetDriver();
			}
		}
	}
	if (!IsValid(OfflineChar))
	{
		if (AFGPlayerState* FGPS = Cast<AFGPlayerState>(Exiting->PlayerState); IsValid(FGPS))
		{
			APawn* OwnedPawn = FGPS->GetOwnedPawn();
			OfflineChar = Cast<AFGCharacterPlayer>(OwnedPawn);
			if (!IsValid(OfflineChar))
			{
				if (AFGDriveablePawn* Driveable = Cast<AFGDriveablePawn>(OwnedPawn))
				{
					OfflineChar = Driveable->GetDriver();
				}
			}
		}
	}

	AFGWheeledVehicle* OfflineCart = nullptr;
	if (IsValid(OfflineChar))
	{
		if (const FPersonalSledRecord* Rec = PersonalSleds.Find(OfflineChar))
		{
			OfflineCart = Rec->Cart.Get();
		}
		if (!IsValid(OfflineCart))
		{
			for (const FActiveRagdollWipeout& Wipe : ActiveRagdollWipeouts)
			{
				if (Wipe.Driver.Get() == OfflineChar)
				{
					OfflineCart = Wipe.Cart.Get();
					break;
				}
			}
		}
		if (!IsValid(OfflineCart))
		{
			if (AFGWheeledVehicle* DrivenCart = Cast<AFGWheeledVehicle>(OfflineChar->GetDrivenVehicle());
			    IsValid(DrivenCart) && IsFactoryCartActor(DrivenCart))
			{
				OfflineCart = DrivenCart;
			}
		}
	}

	if (IsValid(OfflineChar) || IsValid(OfflineCart))
	{
		FPendingLogoutCleanup Item;
		Item.Character = OfflineChar;
		Item.Cart = OfflineCart;
		Item.DelaySec = 0.25f;
		PendingLogoutCleanups.Add(Item);
	}
}

void UCupSledSubsystem::GatherActiveOnlineCharacters(const UWorld* World,
                                                     TSet<const AFGCharacterPlayer*>& OutActiveChars,
                                                     TSet<const APlayerState*>& OutActivePlayerStates,
                                                     int32& OutTotalPCs, int32& OutPossessedPCs) const
{
	OutActiveChars.Reset();
	OutActivePlayerStates.Reset();
	OutTotalPCs = 0;
	OutPossessedPCs = 0;
	if (!IsValid(World))
	{
		return;
	}

	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		const APlayerController* PC = It->Get();
		if (!IsValid(PC) || PC->IsActorBeingDestroyed())
		{
			continue;
		}
		++OutTotalPCs;

		if (const APlayerState* PS = PC->PlayerState; IsValid(PS))
		{
			OutActivePlayerStates.Add(PS);
			if (const AFGPlayerState* FGPS = Cast<AFGPlayerState>(PS))
			{
				const APawn* OwnedPawn = FGPS->GetOwnedPawn();
				if (const AFGCharacterPlayer* OwnedChar = Cast<AFGCharacterPlayer>(OwnedPawn); IsValid(OwnedChar))
				{
					OutActiveChars.Add(OwnedChar);
				}
				else if (const AFGDriveablePawn* OwnedDriveable = Cast<AFGDriveablePawn>(OwnedPawn);
				         IsValid(OwnedDriveable))
				{
					if (const AFGCharacterPlayer* Driver = OwnedDriveable->GetDriver(); IsValid(Driver))
					{
						OutActiveChars.Add(Driver);
					}
				}
			}
		}

		const APawn* Pawn = PC->GetPawn();
		if (const AFGCharacterPlayer* DirectChar = Cast<AFGCharacterPlayer>(Pawn); IsValid(DirectChar))
		{
			++OutPossessedPCs;
			OutActiveChars.Add(DirectChar);
		}
		else if (const AFGDriveablePawn* Driveable = Cast<AFGDriveablePawn>(Pawn); IsValid(Driveable))
		{
			++OutPossessedPCs;
			if (const AFGCharacterPlayer* Driver = Driveable->GetDriver(); IsValid(Driver))
			{
				OutActiveChars.Add(Driver);
			}
		}
	}
}

bool UCupSledSubsystem::DestroyFactoryCartCleanlyOnAuthority(AFGWheeledVehicle* Cart)
{
	UWorld* World = GetWorld();
	if (!IsValid(World) || World->bIsTearingDown || World->GetNetMode() == NM_Client)
	{
		return false;
	}
	if (!IsValid(Cart) || Cart->IsActorBeingDestroyed() || !IsFactoryCartActor(Cart))
	{
		return false;
	}

	if (Cart->HasActiveDriver())
	{
		if (VisualAdapter && !IsRunningDedicatedServer())
		{
			VisualAdapter->RestoreDriverPoseForCart(Cart);
		}
		Cart->DriverLeave(false);
	}

	for (int32 i = ActiveRagdollWipeouts.Num() - 1; i >= 0; --i)
	{
		if (ActiveRagdollWipeouts[i].Cart.Get() == Cart)
		{
			ActiveRagdollWipeouts.RemoveAtSwap(i);
		}
	}

	for (auto It = PersonalSleds.CreateIterator(); It; ++It)
	{
		if (It.Value().Cart.Get() == Cart)
		{
			It.RemoveCurrent();
		}
	}

	if (const uint32* FoundId = CartToIdMap.Find(Cart))
	{
		UntrackCart(*FoundId, Cart, false);
	}
	Cart->Destroy();
	return true;
}

bool UCupSledSubsystem::CleanupOfflineCharacterOnAuthority(AFGCharacterPlayer* OfflineChar,
                                                           const TSet<const AFGCharacterPlayer*>& ActiveOnlineChars,
                                                           const TSet<const APlayerState*>& ActivePlayerStates)
{
	UWorld* World = GetWorld();
	if (!IsValid(World) || World->bIsTearingDown || World->GetNetMode() == NM_Client || !IsValid(OfflineChar) ||
	    OfflineChar->IsActorBeingDestroyed())
	{
		return false;
	}

	CupSled::Core::FOfflinePioneerCandidate Cand;
	Cand.bIsValid = IsValid(OfflineChar);
	Cand.bBeingDestroyed = OfflineChar->IsActorBeingDestroyed();
	Cand.bInActiveOnlineSet = ActiveOnlineChars.Contains(OfflineChar);
	Cand.bHasController = (OfflineChar->GetController() != nullptr);
	Cand.bIsPossessed = OfflineChar->IsPossessed();
	Cand.bIsLocallyControlled = OfflineChar->IsLocallyControlled();
	const APlayerState* CharPS = OfflineChar->GetPlayerState();
	Cand.bHasActivePlayerState = (CharPS != nullptr && ActivePlayerStates.Contains(CharPS));
	Cand.bInActiveRagdollWipeout = IsDriverInActiveRagdollWipeout(OfflineChar);
	const AFGDriveablePawn* DrivenVeh = OfflineChar->GetDrivenVehicle();
	Cand.bDrivingActiveVehicle = IsValid(DrivenVeh) && !DrivenVeh->IsActorBeingDestroyed() &&
	                             (DrivenVeh->HasActiveDriver() || DrivenVeh->GetController() != nullptr);

	if (!CupSled::Core::ShouldCleanupOfflinePioneer(Cand))
	{
		return false;
	}

	AFGWheeledVehicle* WipeoutCart = nullptr;
	ClearRagdollWipeoutsForPlayer(OfflineChar, WipeoutCart);
	if (IsValid(WipeoutCart))
	{
		DestroyFactoryCartCleanlyOnAuthority(WipeoutCart);
	}

	if (FPersonalSledRecord* PersonalRec = PersonalSleds.Find(OfflineChar))
	{
		AFGWheeledVehicle* PersonalCart = PersonalRec->Cart.Get();
		PersonalSleds.Remove(OfflineChar);
		if (IsValid(PersonalCart))
		{
			DestroyFactoryCartCleanlyOnAuthority(PersonalCart);
		}
	}

	PlayerLastCheckpoints.Remove(OfflineChar);

	if (AFGDriveablePawn* Driven = OfflineChar->GetDrivenVehicle(); IsValid(Driven) && !Driven->IsActorBeingDestroyed())
	{
		if (AFGWheeledVehicle* DrivenWheeled = Cast<AFGWheeledVehicle>(Driven);
		    IsValid(DrivenWheeled) && IsFactoryCartActor(DrivenWheeled))
		{
			DestroyFactoryCartCleanlyOnAuthority(DrivenWheeled);
		}
		else if (Driven->GetDriver() == OfflineChar)
		{
			Driven->DriverLeave(false);
		}
	}

	TArray<AFGDriveablePawn*> DriveablesToCheck;
	for (TActorIterator<AFGDriveablePawn> DriveIt(World); DriveIt; ++DriveIt)
	{
		AFGDriveablePawn* Driveable = *DriveIt;
		if (IsValid(Driveable) && !Driveable->IsActorBeingDestroyed() && Driveable->GetDriver() == OfflineChar)
		{
			DriveablesToCheck.Add(Driveable);
		}
	}
	for (AFGDriveablePawn* Driveable : DriveablesToCheck)
	{
		if (AFGWheeledVehicle* Wheeled = Cast<AFGWheeledVehicle>(Driveable);
		    IsValid(Wheeled) && IsFactoryCartActor(Wheeled))
		{
			DestroyFactoryCartCleanlyOnAuthority(Wheeled);
		}
		else
		{
			Driveable->DriverLeave(false);
		}
	}

	if (AGameMode* GM = Cast<AGameMode>(World->GetAuthGameMode()); IsValid(GM))
	{
		for (APlayerState* InactivePS : GM->InactivePlayerArray)
		{
			if (AFGPlayerState* FGPS = Cast<AFGPlayerState>(InactivePS);
			    IsValid(FGPS) && FGPS->GetOwnedPawn() == OfflineChar)
			{
				FGPS->SetOwnedPawn(nullptr);
			}
		}
	}

	const TArray<AFGEquipment*> ActiveEquips = OfflineChar->GetActiveEquipments();
	for (AFGEquipment* Equip : ActiveEquips)
	{
		if (IsValid(Equip) && !Equip->IsActorBeingDestroyed())
		{
			OfflineChar->UnequipEquipment(Equip);
			Equip->Destroy();
		}
	}

	if (UFGInventoryComponent* Inv = OfflineChar->GetInventory(); IsValid(Inv))
	{
		Inv->Empty();
	}

	if (OfflineChar->IsRagdolled())
	{
		OfflineChar->RagdollCharacter(false);
	}

	OfflineChar->Destroy();
	return true;
}

void UCupSledSubsystem::RunOfflineAndAbandonedCleanupOnAuthority(bool bIncludeAbandonedCarts, double MinCartAgeSec,
                                                                 int32* OutCleanedPlayers, int32* OutCleanedCarts)
{
	int32 CleanedPlayers = 0;
	int32 CleanedCarts = 0;

	UWorld* World = GetWorld();
	if (!IsValid(World) || World->bIsTearingDown || World->GetNetMode() == NM_Client)
	{
		if (OutCleanedPlayers)
			*OutCleanedPlayers = 0;
		if (OutCleanedCarts)
			*OutCleanedCarts = 0;
		return;
	}

	TSet<const AFGCharacterPlayer*> ActiveOnlineChars;
	TSet<const APlayerState*> ActivePlayerStates;
	int32 TotalPCs = 0;
	int32 PossessedPCs = 0;
	GatherActiveOnlineCharacters(World, ActiveOnlineChars, ActivePlayerStates, TotalPCs, PossessedPCs);

	// 1. Sweep offline pioneer bodies first (also cleans their personal/driven carts).
	TArray<AFGCharacterPlayer*> OfflineCandidates;
	for (TActorIterator<AFGCharacterPlayer> CharIt(World); CharIt; ++CharIt)
	{
		AFGCharacterPlayer* Player = *CharIt;
		if (!IsValid(Player) || Player->IsActorBeingDestroyed())
		{
			continue;
		}
		if (!ActiveOnlineChars.Contains(Player))
		{
			OfflineCandidates.Add(Player);
		}
	}
	for (AFGCharacterPlayer* Candidate : OfflineCandidates)
	{
		if (CleanupOfflineCharacterOnAuthority(Candidate, ActiveOnlineChars, ActivePlayerStates))
		{
			++CleanedPlayers;
		}
	}

	// 2. Retroactively or manually sweep any remaining abandoned Factory Carts.
	if (bIncludeAbandonedCarts)
	{
		TArray<AFGWheeledVehicle*> AbandonedCarts;
		for (TActorIterator<AFGWheeledVehicle> CartIt(World); CartIt; ++CartIt)
		{
			AFGWheeledVehicle* Cart = *CartIt;
			if (!IsValid(Cart) || Cart->IsActorBeingDestroyed() || !IsFactoryCartActor(Cart))
			{
				continue;
			}
			const AFGCharacterPlayer* Driver = Cart->GetDriver();
			const bool bHasOnlineDriver = (IsValid(Driver) && ActiveOnlineChars.Contains(Driver)) ||
			                              Cart->HasActiveDriver() || (Cart->GetController() != nullptr);

			CupSled::Core::FAbandonedCartCandidate CartCand;
			CartCand.bIsValid = true;
			CartCand.bBeingDestroyed = Cart->IsActorBeingDestroyed();
			CartCand.bIsFactoryCart = true;
			CartCand.bHasOnlineDriver = bHasOnlineDriver;
			CartCand.bInActiveRagdollWipeout = IsCartInActiveRagdollWipeout(Cart);
			CartCand.AgeSec = static_cast<double>(Cart->GetGameTimeSinceCreation());
			CartCand.MinAgeSec = MinCartAgeSec;

			if (CupSled::Core::ShouldCleanupAbandonedCart(CartCand))
			{
				AbandonedCarts.Add(Cart);
			}
		}
		for (AFGWheeledVehicle* Cart : AbandonedCarts)
		{
			if (DestroyFactoryCartCleanlyOnAuthority(Cart))
			{
				++CleanedCarts;
			}
		}
	}

	if (OutCleanedPlayers)
		*OutCleanedPlayers = CleanedPlayers;
	if (OutCleanedCarts)
		*OutCleanedCarts = CleanedCarts;
}

void UCupSledSubsystem::TickOfflineCleanupOnAuthority(float DeltaTime)
{
	UWorld* World = GetWorld();
	if (!IsValid(World) || World->bIsTearingDown || GExitPurge || World->GetNetMode() == NM_Client ||
	    !World->HasBegunPlay())
	{
		return;
	}

	const float ClampedDt = FMath::Max(DeltaTime, 0.0f);

	TSet<const AFGCharacterPlayer*> ActiveOnlineChars;
	TSet<const APlayerState*> ActivePlayerStates;
	int32 TotalPCs = 0;
	int32 PossessedPCs = 0;
	GatherActiveOnlineCharacters(World, ActiveOnlineChars, ActivePlayerStates, TotalPCs, PossessedPCs);

	// 1. Drain delayed logout cleanups (gives Unreal/FG logout teardown a short beat to finish unpossessing).
	bool bRanPendingCleanup = false;
	if (!PendingLogoutCleanups.IsEmpty())
	{
		for (int32 i = PendingLogoutCleanups.Num() - 1; i >= 0; --i)
		{
			PendingLogoutCleanups[i].DelaySec -= ClampedDt;
			if (PendingLogoutCleanups[i].DelaySec > 0.0f)
			{
				continue;
			}
			bRanPendingCleanup = true;
			AFGCharacterPlayer* OfflineChar = PendingLogoutCleanups[i].Character.Get();
			AFGWheeledVehicle* OfflineCart = PendingLogoutCleanups[i].Cart.Get();
			PendingLogoutCleanups.RemoveAtSwap(i);

			if (IsValid(OfflineChar))
			{
				CleanupOfflineCharacterOnAuthority(OfflineChar, ActiveOnlineChars, ActivePlayerStates);
			}
			if (IsValid(OfflineCart) && !OfflineCart->IsActorBeingDestroyed())
			{
				const AFGCharacterPlayer* CurDriver = OfflineCart->GetDriver();
				const bool bOnlineDriver = IsValid(CurDriver) && ActiveOnlineChars.Contains(CurDriver);
				if (!bOnlineDriver && !IsCartInActiveRagdollWipeout(OfflineCart))
				{
					DestroyFactoryCartCleanlyOnAuthority(OfflineCart);
				}
			}
		}
		if (bRanPendingCleanup)
		{
			GatherActiveOnlineCharacters(World, ActiveOnlineChars, ActivePlayerStates, TotalPCs, PossessedPCs);
		}
	}

	// 2. Readiness tracking for single-player retroactive save-load sweep + periodic offline-body safety sweep.

	const bool bIsDedicated = IsRunningDedicatedServer();
	if (PossessedPCs != TotalPCs || (!bIsDedicated && TotalPCs < 1))
	{
		OfflineSweepReadyElapsedSec = 0.0;
	}
	else
	{
		OfflineSweepReadyElapsedSec += static_cast<double>(ClampedDt);
	}

	if (!bInitialRetroactiveCleanupDone)
	{
		CupSled::Core::FOfflineSweepReadinessInput ReadyIn;
		ReadyIn.bIsAuthority = true;
		ReadyIn.bWorldTearingDown = World->bIsTearingDown;
		ReadyIn.bIsDedicatedServer = bIsDedicated;
		ReadyIn.TotalPlayerControllers = TotalPCs;
		ReadyIn.PossessedPlayerControllers = PossessedPCs;
		ReadyIn.ReadyElapsedSec = OfflineSweepReadyElapsedSec;
		ReadyIn.MinDelayStandaloneSec = 3.0;
		ReadyIn.MinDelayDedicatedSec = 5.0;

		if (CupSled::Core::ShouldRunRetroactiveOfflineSweep(ReadyIn))
		{
			int32 CleanedPlayers = 0;
			int32 CleanedCarts = 0;
			RunOfflineAndAbandonedCleanupOnAuthority(true, 3.0, &CleanedPlayers, &CleanedCarts);
			bInitialRetroactiveCleanupDone = true;
			PeriodicOfflineSweepAccumSec = 0.0f;
			if (CleanedPlayers > 0 || CleanedCarts > 0)
			{
				UE_LOG(
				    LogFactoryCartSledding, Log,
				    TEXT(
				        "FactoryCartSledding: Retroactive cleanup removed %d offline pioneer(s) and %d abandoned cart(s)."),
				    CleanedPlayers, CleanedCarts);
			}
		}
	}
	else
	{
		PeriodicOfflineSweepAccumSec += ClampedDt;
		if (PeriodicOfflineSweepAccumSec >= 5.0f && PossessedPCs == TotalPCs && OfflineSweepReadyElapsedSec >= 2.0)
		{
			PeriodicOfflineSweepAccumSec = 0.0f;
			RunOfflineAndAbandonedCleanupOnAuthority(false, 3.0);
		}
	}
}
