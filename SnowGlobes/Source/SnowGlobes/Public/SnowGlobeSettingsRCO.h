#pragma once

#include "FGRemoteCallObject.h"
#include "SnowGlobeSettings.h"
#include "SnowGlobeSettingsRCO.generated.h"

class ASnowGlobeDisplay;

UCLASS()
class USnowGlobeSettingsRCO : public UFGRemoteCallObject
{
	GENERATED_BODY()

public:
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UFUNCTION(Server, Reliable)
	void ServerSetCameraField(ASnowGlobeDisplay* display, ESnowGlobeCameraField field, float value);

	UFUNCTION(Server, Reliable)
	void ServerSetEffectEnabled(ASnowGlobeDisplay* display, ESnowGlobeEffect effect, bool enabled);

	UFUNCTION(Server, Reliable)
	void ServerResetCameraSettings(ASnowGlobeDisplay* display);

	UPROPERTY(Replicated)
	bool bReplicated = false;
};
