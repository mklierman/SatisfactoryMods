// Handle globe interaction and connect the buildable to its miniature renderer and snowfall

#include "SnowGlobeDisplay.h"

#include "FGCharacterPlayer.h"
#include "Hologram/FGBuildableHologram.h"
#include "NiagaraComponent.h"
#include "SnowGlobeSceneSubsystem.h"
#include "SnowGlobeMiniatureComponent.h"

ASnowGlobeDisplay::ASnowGlobeDisplay()
{
	bReplicates = true;
	mCanContainLightweightInstances = false;
	mSkipBuildEffect = false;
	mHologramClass = AFGBuildableHologram::StaticClass();
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot")));
}

bool ASnowGlobeDisplay::IsUseable_Implementation() const
{
	return !GetIsDismantled() && !IsActorBeingDestroyed();
}

void ASnowGlobeDisplay::UpdateUseState_Implementation(AFGCharacterPlayer*, const FVector&, UPrimitiveComponent*, FUseState& outUseState)
{
	if (IsUseable_Implementation())
	{
		outUseState.SetUseState(UFGUseState_Valid::StaticClass());
	}
}

void ASnowGlobeDisplay::OnUse_Implementation(AFGCharacterPlayer* byCharacter, const FUseState& state)
{
	if (!miniatureComponent || !IsUseable_Implementation())
	{
		return;
	}
	if (!IsValid(byCharacter) || !byCharacter->IsLocallyControlled())
	{
		return;
	}

	Super::OnUse_Implementation(byCharacter, state);
}

// Don't highlight
void ASnowGlobeDisplay::StartIsLookedAt_Implementation(AFGCharacterPlayer*, const FUseState&)
{
}

void ASnowGlobeDisplay::StopIsLookedAt_Implementation(AFGCharacterPlayer*, const FUseState&)
{
}

void ASnowGlobeDisplay::BeginPlay()
{
	Super::BeginPlay();

	USnowGlobeMiniatureComponent* component = FindComponentByClass<USnowGlobeMiniatureComponent>();
	if (component)
	{
		source = component->GetSource();
	}

	if (HasAuthority() && !hasCameraSettings)
	{
		ResetCameraSettings();
		hasCameraSettings = true;
	}

	if (GetNetMode() == NM_DedicatedServer || !component || !component->InitializeRenderer())
	{
		return;
	}

	miniatureComponent = component;
	snowfall = Cast<UNiagaraComponent>(snowfallComponent.GetComponent(this));
	OnRep_CameraSettings();

	if (ASnowGlobeSceneSubsystem* feeds = ASnowGlobeSceneSubsystem::Get(GetWorld()))
	{
		feeds->AddDisplay(this, source);
	}
}

void ASnowGlobeDisplay::EndPlay(const EEndPlayReason::Type endPlayReason)
{
	StopMiniatureScene();
	Super::EndPlay(endPlayReason);
}

void ASnowGlobeDisplay::NetMulticast_Dismantle_Implementation()
{
	StopMiniatureScene();
	Super::NetMulticast_Dismantle_Implementation();
}

void ASnowGlobeDisplay::StopMiniatureScene()
{
	if (!miniatureComponent)
	{
		return;
	}

	if (ASnowGlobeSceneSubsystem* feeds = ASnowGlobeSceneSubsystem::Get(GetWorld()))
	{
		feeds->RemoveDisplay(this);
	}
	miniatureComponent->ClearScene();
	miniatureComponent = nullptr;
}

void ASnowGlobeDisplay::UpdateMiniatureScene(const AActor& landmark, bool landscapeReady)
{
	constexpr float centimetersPerMeter = 100.0f;
	const FVector aim = landmark.GetActorLocation() + FVector(0.0, 0.0, cameraSettings.AimHeight * centimetersPerMeter);
	const float heading = landmark.GetActorRotation().Yaw + cameraSettings.Heading - 180.0f;
	miniatureComponent->UpdateScene(aim, heading, cameraSettings.Width * centimetersPerMeter,
		cameraSettings.AimHeight, landscapeReady);
}

void ASnowGlobeDisplay::ClearMiniatureScene()
{
	miniatureComponent->ClearScene();
}
