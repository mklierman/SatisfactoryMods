#pragma once

#include "Camera/CameraComponent.h"
#include "FGPlayerController.h"
#include "GameFramework/SpringArmComponent.h"
#include "WheeledVehicles/FGWheeledVehicle.h"
#include "WheeledVehicles/FGWheeledVehicleMovementComponent.h"

/**
 * Exposes protected FGVehicle/FGDriveablePawn/FGWheeledVehicle camera & input hooks cleanly
 * without modifying FactoryGame headers or adding fragile raw memory offsets.
 */
class FCupSledVehicleAccess final : public AFGWheeledVehicle
{
  public:
	static constexpr auto Ptr_Input_LookAxis = &FCupSledVehicleAccess::Input_LookAxis;
	static constexpr auto Ptr_Input_ToggleCamera = &FCupSledVehicleAccess::Input_ToggleCamera;
	static constexpr auto Ptr_Input_LeaveVehicle = &FCupSledVehicleAccess::Input_LeaveVehicle;
	static constexpr auto Ptr_Input_Honk = &FCupSledVehicleAccess::Input_Honk;
	static constexpr auto Ptr_UpdateCamera = &FCupSledVehicleAccess::UpdateCamera;

	static USpringArmComponent* GetSpringArm(AFGWheeledVehicle* Vehicle)
	{
		if (!IsValid(Vehicle))
		{
			return nullptr;
		}
		constexpr auto Field = &FCupSledVehicleAccess::mSpringArmComponent;
		return (Vehicle->*Field).Get();
	}

	static UCameraComponent* GetCamera(AFGWheeledVehicle* Vehicle)
	{
		if (!IsValid(Vehicle))
		{
			return nullptr;
		}
		constexpr auto Field = &FCupSledVehicleAccess::mCameraComponent;
		return (Vehicle->*Field).Get();
	}

	static bool IsCameraLocked(const AFGWheeledVehicle* Vehicle)
	{
		if (!IsValid(Vehicle))
		{
			return false;
		}
		constexpr auto Field = &FCupSledVehicleAccess::mCameraLocked;
		return Vehicle->*Field;
	}

	static void SetCameraLocked(AFGWheeledVehicle* Vehicle, bool bLocked)
	{
		if (IsValid(Vehicle))
		{
			constexpr auto Field = &FCupSledVehicleAccess::mCameraLocked;
			Vehicle->*Field = bLocked;
		}
	}

	static void ClearHonkStatus(AFGWheeledVehicle* Vehicle)
	{
		if (!IsValid(Vehicle))
		{
			return;
		}
		constexpr auto Field = &FCupSledVehicleAccess::mVehicleHonkOn;
		if (Vehicle->*Field)
		{
			Vehicle->*Field = false;
			if (Vehicle->HasAuthority())
			{
				constexpr auto SetHonkFn = &FCupSledVehicleAccess::Server_SetHonkStatus;
				(Vehicle->*SetHonkFn)(false);
			}
			if (UFunction* StopFn = Vehicle->FindFunction(TEXT("StopSirenSFX")))
			{
				Vehicle->ProcessEvent(StopFn, nullptr);
			}
		}
	}
};

/** Exposes protected AFGPlayerController::GetIsPhotoMode() without AccessTransformers edits. */
class FCupSledPlayerControllerAccess final : public AFGPlayerController
{
  public:
	static bool IsInPhotoMode(const AFGPlayerController* PC)
	{
		if (!IsValid(PC))
		{
			return false;
		}
		constexpr auto Fn = &FCupSledPlayerControllerAccess::GetIsPhotoMode;
		return (PC->*Fn)();
	}
};

/** Exposes protected UChaosVehicleMovementComponent::VehicleSimulationPT so we can disable PT wheel/suspension sim cleanly. */
class FCupSledMovementAccess final : public UFGWheeledVehicleMovementComponent
{
  public:
	static UChaosWheeledVehicleSimulation* GetWheeledSimulationPT(UFGWheeledVehicleMovementComponent* Move)
	{
		if (!IsValid(Move))
		{
			return nullptr;
		}
		constexpr auto Field = &FCupSledMovementAccess::VehicleSimulationPT;
		return static_cast<UChaosWheeledVehicleSimulation*>((Move->*Field).Get());
	}
};
