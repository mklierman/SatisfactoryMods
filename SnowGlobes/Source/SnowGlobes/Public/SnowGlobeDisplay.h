#pragma once

#include "Buildables/FGBuildable.h"
#include "Engine/EngineTypes.h"
#include "SnowGlobeSettings.h"
#include "SnowGlobeFeed.h"
#include "SnowGlobeDisplay.generated.h"

class UFGInteractWidget;
class UNiagaraComponent;
class USnowGlobeMiniatureComponent;
class USnowGlobeSettingsRCO;

UCLASS(Abstract, Blueprintable)
class ASnowGlobeDisplay : public AFGBuildable
{
	GENERATED_BODY()

public:
	ASnowGlobeDisplay();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	const FSnowGlobeSettings& GetCameraSettings() const;

	UFUNCTION(BlueprintCallable, BlueprintPure = false)
	FSnowGlobeSettings ReadGlobeSettings() const;

	UFUNCTION(BlueprintCallable, meta = (DefaultToSelf = "widget", HidePin = "widget"))
	void SetGlobeCameraField(ESnowGlobeCameraField field, float value, UFGInteractWidget* widget);

	UFUNCTION(BlueprintCallable, meta = (DefaultToSelf = "widget", HidePin = "widget"))
	void SetGlobeEffectEnabled(ESnowGlobeEffect effect, bool enabled, UFGInteractWidget* widget);

	UFUNCTION(BlueprintCallable, meta = (DefaultToSelf = "widget", HidePin = "widget"))
	void ResetGlobeSettings(UFGInteractWidget* widget);

	void SetCameraField(ESnowGlobeCameraField field, float value);
	void SetEffectEnabled(ESnowGlobeEffect effect, bool enabled);
	void ResetCameraSettings();

	void UpdateMiniatureScene(const AActor& landmark, bool landscapeReady);
	void ClearMiniatureScene();

	virtual bool IsUseable_Implementation() const override;
	virtual void UpdateUseState_Implementation(AFGCharacterPlayer* byCharacter, const FVector& atLocation, UPrimitiveComponent* componentHit, FUseState& outUseState) override;
	virtual void OnUse_Implementation(AFGCharacterPlayer* byCharacter, const FUseState& state) override;
	virtual void StartIsLookedAt_Implementation(AFGCharacterPlayer* byCharacter, const FUseState& state) override;
	virtual void StopIsLookedAt_Implementation(AFGCharacterPlayer* byCharacter, const FUseState& state) override;

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type endPlayReason) override;
	virtual void NetMulticast_Dismantle_Implementation() override;

	void StopMiniatureScene();

	bool CanEditFromWidget(UFGInteractWidget* widget, USnowGlobeSettingsRCO*& outRemoteCallObject) const;
	void ApplyCameraSettings(const FSnowGlobeSettings& settings);

	UFUNCTION()
	void OnRep_CameraSettings();

	UPROPERTY(SaveGame, ReplicatedUsing = OnRep_CameraSettings)
	FSnowGlobeSettings cameraSettings;

	UPROPERTY(SaveGame)
	bool hasCameraSettings = false;

	ESnowGlobeFeed source = ESnowGlobeFeed::Hub;
	TOptional<bool> appliedSnowfall;

	UPROPERTY(EditDefaultsOnly, meta = (UseComponentPicker, AllowedClasses = "/Script/Niagara.NiagaraComponent"))
	FComponentReference snowfallComponent;

	UPROPERTY(Transient)
	TObjectPtr<UNiagaraComponent> snowfall;

	UPROPERTY(Transient)
	TObjectPtr<USnowGlobeMiniatureComponent> miniatureComponent;
};
