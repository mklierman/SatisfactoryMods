// Read and edit each globes saved settings and apply the changes locally and in multiplayer.

#include "SnowGlobeDisplay.h"

#include "FGPlayerController.h"
#include "Net/UnrealNetwork.h"
#include "NiagaraComponent.h"
#include "SnowGlobeMiniatureComponent.h"
#include "SnowGlobeSettingsRCO.h"
#include "UI/FGInteractWidget.h"

void ASnowGlobeDisplay::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ASnowGlobeDisplay, cameraSettings);
}

const FSnowGlobeSettings& ASnowGlobeDisplay::GetCameraSettings() const
{
	return cameraSettings;
}

FSnowGlobeSettings ASnowGlobeDisplay::ReadGlobeSettings() const
{
	return cameraSettings;
}

bool ASnowGlobeDisplay::CanEditFromWidget(UFGInteractWidget* widget, USnowGlobeSettingsRCO*& outRemoteCallObject) const
{
	outRemoteCallObject = nullptr;
	if (!IsValid(widget) || widget->mInteractObject != this)
	{
		return false;
	}

	AFGPlayerController* controller = Cast<AFGPlayerController>(widget->GetOwningPlayer());
	if (!controller || !controller->IsLocalController())
	{
		return false;
	}

	if (HasAuthority())
	{
		return true;
	}

	outRemoteCallObject = controller->GetRemoteCallObjectOfClass<USnowGlobeSettingsRCO>();
	return outRemoteCallObject != nullptr;
}

void ASnowGlobeDisplay::SetGlobeCameraField(ESnowGlobeCameraField field, float value, UFGInteractWidget* widget)
{
	USnowGlobeSettingsRCO* remoteCallObject;
	if (!CanEditFromWidget(widget, remoteCallObject))
	{
		return;
	}

	SetCameraField(field, value);
	if (remoteCallObject)
	{
		remoteCallObject->ServerSetCameraField(this, field, value);
	}
}

void ASnowGlobeDisplay::SetGlobeEffectEnabled(ESnowGlobeEffect effect, bool enabled, UFGInteractWidget* widget)
{
	USnowGlobeSettingsRCO* remoteCallObject;
	if (!CanEditFromWidget(widget, remoteCallObject))
	{
		return;
	}

	SetEffectEnabled(effect, enabled);
	if (remoteCallObject)
	{
		remoteCallObject->ServerSetEffectEnabled(this, effect, enabled);
	}
}

void ASnowGlobeDisplay::ResetGlobeSettings(UFGInteractWidget* widget)
{
	USnowGlobeSettingsRCO* remoteCallObject;
	if (!CanEditFromWidget(widget, remoteCallObject))
	{
		return;
	}

	ResetCameraSettings();
	if (remoteCallObject)
	{
		remoteCallObject->ServerResetCameraSettings(this);
	}
}

void ASnowGlobeDisplay::SetCameraField(ESnowGlobeCameraField field, float value)
{
	if (!FMath::IsFinite(value))
	{
		return;
	}

	FSnowGlobeSettings settings = cameraSettings;
	switch (field)
	{
	case ESnowGlobeCameraField::Heading:
		settings.Heading = FMath::Clamp(value, 0.0f, 360.0f);
		break;
	case ESnowGlobeCameraField::Tilt:
		settings.Tilt = FMath::Clamp(value, 5.0f, 89.0f);
		break;
	case ESnowGlobeCameraField::Width:
		settings.Width = FMath::Clamp(value, 10.0f, 500.0f);
		break;
	case ESnowGlobeCameraField::AimHeight:
		settings.AimHeight = FMath::Clamp(value, -20.0f, 300.0f);
		break;
	case ESnowGlobeCameraField::SnowFillHeight:
		settings.SnowFillHeight = value;
		break;
	default:
		return;
	}
	ApplyCameraSettings(settings);
}

void ASnowGlobeDisplay::SetEffectEnabled(ESnowGlobeEffect effect, bool enabled)
{
	FSnowGlobeSettings settings = cameraSettings;
	switch (effect)
	{
	case ESnowGlobeEffect::Snowfall:
		settings.SnowfallEnabled = enabled;
		break;
	case ESnowGlobeEffect::SnowCover:
		settings.SnowCoverEnabled = enabled;
		break;
	default:
		return;
	}
	ApplyCameraSettings(settings);
}

void ASnowGlobeDisplay::ResetCameraSettings()
{
	FSnowGlobeSettings settings;
	if (source == ESnowGlobeFeed::SpaceElevator)
	{
		settings.Width = 210.0f;
	}
	ApplyCameraSettings(settings);
}

void ASnowGlobeDisplay::ApplyCameraSettings(const FSnowGlobeSettings& settings)
{
	if (cameraSettings == settings)
	{
		return;
	}

	if (HasAuthority() && hasCameraSettings && GetNetMode() != NM_Standalone)
	{
		FlushNetDormancy();
	}

	cameraSettings = settings;
	OnRep_CameraSettings();
}

void ASnowGlobeDisplay::OnRep_CameraSettings()
{
	if (!miniatureComponent)
	{
		return;
	}

	miniatureComponent->SetTilt(cameraSettings.Tilt);
	miniatureComponent->SetSnowFillHeight(cameraSettings.SnowFillHeight);
	miniatureComponent->SetSnowCoverEnabled(cameraSettings.SnowCoverEnabled);

	const bool snowfallEnabled = cameraSettings.SnowfallEnabled;
	if (!snowfall || appliedSnowfall == snowfallEnabled)
	{
		return;
	}
	appliedSnowfall = snowfallEnabled;

	snowfall->SetVisibility(snowfallEnabled);
	if (!snowfallEnabled)
	{
		snowfall->DeactivateImmediate();
	}
	else if (!snowfall->IsActive())
	{
		snowfall->Activate();
	}
}
