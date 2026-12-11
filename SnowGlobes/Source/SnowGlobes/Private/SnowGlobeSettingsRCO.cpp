// Apply widget edits from multiplayer clients to the correct globe on the server

#include "SnowGlobeSettingsRCO.h"

#include "Net/UnrealNetwork.h"
#include "SnowGlobeDisplay.h"

void USnowGlobeSettingsRCO::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(USnowGlobeSettingsRCO, bReplicated);
}

void USnowGlobeSettingsRCO::ServerSetCameraField_Implementation(ASnowGlobeDisplay* display, ESnowGlobeCameraField field, float value)
{
	if (IsValid(display))
	{
		display->SetCameraField(field, value);
	}
}

void USnowGlobeSettingsRCO::ServerResetCameraSettings_Implementation(ASnowGlobeDisplay* display)
{
	if (IsValid(display))
	{
		display->ResetCameraSettings();
	}
}

void USnowGlobeSettingsRCO::ServerSetEffectEnabled_Implementation(ASnowGlobeDisplay* display, ESnowGlobeEffect effect, bool enabled)
{
	if (IsValid(display))
	{
		display->SetEffectEnabled(effect, enabled);
	}
}
