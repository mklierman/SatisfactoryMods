#include "Engine/CupSledVisualAdapter.h"

#include "Animation/AnimSequence.h"
#include "Chaos/ChaosEngineInterface.h"
#include "Chaos/PBDSuspensionConstraintData.h"
#include "Components/PostProcessComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "CupSledLog.h"
#include "Engine/CollisionProfile.h"
#include "Engine/CupSledAccess.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "FGCharacterAnimInstance.h"
#include "FGCharacterPlayer.h"
#include "FGInventoryComponent.h"
#include "FGInventoryComponentEquipment.h"
#include "PBDRigidsSolver.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "PhysicsEngine/BodyInstance.h"
#include "Resources/FGItemDescriptor.h"
#include "WheeledVehicles/FGWheeledVehicle.h"
#include "WheeledVehicles/FGWheeledVehicleMovementComponent.h"

namespace
{
const TCHAR* kFoldedCartMeshPath =
    TEXT("/Game/FactoryGame/Equipment/GolfCart/Mesh/SM_GolfcartEquipment_01.SM_GolfcartEquipment_01");
const FVector kSledRelativeLocation(-50.0, 0.0, 20.0);

void ConfigureNoCollisionSledMesh(UStaticMeshComponent* Comp, UStaticMesh* Mesh, bool bCastShadow)
{
	if (!IsValid(Comp))
	{
		return;
	}
	Comp->SetStaticMesh(Mesh);
	Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Comp->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
	Comp->SetGenerateOverlapEvents(false);
	Comp->SetCastShadow(bCastShadow);
	Comp->bAffectDistanceFieldLighting = false;
}

FName ResolveRightHandSocket(const USkeletalMeshComponent* SkelMesh)
{
	if (!IsValid(SkelMesh))
	{
		return NAME_None;
	}
	if (SkelMesh->DoesSocketExist(TEXT("hand_rSocket")))
	{
		return TEXT("hand_rSocket");
	}
	if (SkelMesh->DoesSocketExist(TEXT("hand_r")))
	{
		return TEXT("hand_r");
	}
	return NAME_None;
}

void DestroyCompIfValid(TWeakObjectPtr<UStaticMeshComponent>& CompPtr)
{
	if (!GExitPurge && CompPtr.IsValid())
	{
		UStaticMeshComponent* Comp = CompPtr.Get();
		if (IsValid(Comp) && !Comp->IsBeingDestroyed())
		{
			Comp->DestroyComponent();
		}
	}
	CompPtr.Reset();
}

const TCHAR* GetThirdPersonAnimObjectPath(CupSled::Core::EPioneerPoseId Pose)
{
	switch (Pose)
	{
	case CupSled::Core::EPioneerPoseId::SwimmingFwd:
		return TEXT("/Game/FactoryGame/Character/Player/Animation/ThirdPerson/SwimmingFwd.SwimmingFwd");
	case CupSled::Core::EPioneerPoseId::IdleSwimming:
		return TEXT("/Game/FactoryGame/Character/Player/Animation/ThirdPerson/IdleSwimming.IdleSwimming");
	case CupSled::Core::EPioneerPoseId::JumpIdle:
		return TEXT("/Game/FactoryGame/Character/Player/Animation/ThirdPerson/JumpIdle.JumpIdle");
	case CupSled::Core::EPioneerPoseId::JumpIdleFwd:
		return TEXT("/Game/FactoryGame/Character/Player/Animation/ThirdPerson/JumpIdleFwd.JumpIdleFwd");
	case CupSled::Core::EPioneerPoseId::JumpIdleBwd:
		return TEXT("/Game/FactoryGame/Character/Player/Animation/ThirdPerson/JumpIdleBwd.JumpIdleBwd");
	case CupSled::Core::EPioneerPoseId::LeanFwd:
		return TEXT("/Game/FactoryGame/Character/Player/Animation/ThirdPerson/LeanFwd.LeanFwd");
	case CupSled::Core::EPioneerPoseId::LeanBwd:
		return TEXT("/Game/FactoryGame/Character/Player/Animation/ThirdPerson/LeanBwd.LeanBwd");
	case CupSled::Core::EPioneerPoseId::LeanLeft:
		return TEXT("/Game/FactoryGame/Character/Player/Animation/ThirdPerson/LeanLeft.LeanLeft");
	case CupSled::Core::EPioneerPoseId::LeanRight:
		return TEXT("/Game/FactoryGame/Character/Player/Animation/ThirdPerson/LeanRight.LeanRight");
	case CupSled::Core::EPioneerPoseId::EmoteFingerguns:
		return TEXT("/Game/FactoryGame/Character/Player/Animation/ThirdPerson/Emote_Fingerguns.Emote_Fingerguns");
	case CupSled::Core::EPioneerPoseId::EmoteHeart:
		return TEXT("/Game/FactoryGame/Character/Player/Animation/ThirdPerson/Emote_Heart.Emote_Heart");
	case CupSled::Core::EPioneerPoseId::EmoteWave:
		return TEXT("/Game/FactoryGame/Character/Player/Animation/ThirdPerson/Emote_Wave.Emote_Wave");
	case CupSled::Core::EPioneerPoseId::EmoteThumbsUp:
		return TEXT("/Game/FactoryGame/Character/Player/Animation/ThirdPerson/Emote_ThumbsUp.Emote_ThumbsUp");
	case CupSled::Core::EPioneerPoseId::EmoteThumbsDown:
		return TEXT("/Game/FactoryGame/Character/Player/Animation/ThirdPerson/Emote_ThumbsDown.Emote_ThumbsDown");
	case CupSled::Core::EPioneerPoseId::EmoteFacePalm:
		return TEXT("/Game/FactoryGame/Character/Player/Animation/ThirdPerson/Emote_FacePalm.Emote_FacePalm");
	case CupSled::Core::EPioneerPoseId::EmotePoint:
		return TEXT("/Game/FactoryGame/Character/Player/Animation/ThirdPerson/Emote_Point.Emote_Point");
	case CupSled::Core::EPioneerPoseId::EmoteClap:
		return TEXT("/Game/FactoryGame/Character/Player/Animation/ThirdPerson/Clap_01.Clap_01");
	case CupSled::Core::EPioneerPoseId::SelfieIdle:
		return TEXT(
		    "/Game/FactoryGame/Character/Player/Animation/ThirdPerson/Idle_Photomode_Selfie_01.Idle_Photomode_Selfie_01");
	case CupSled::Core::EPioneerPoseId::PhotoDab:
		return TEXT("/Game/FactoryGame/Character/Player/Animation/ThirdPerson/PhotoMode_Dab.PhotoMode_Dab");
	case CupSled::Core::EPioneerPoseId::PhotoPraiseTheSun:
		return TEXT(
		    "/Game/FactoryGame/Character/Player/Animation/ThirdPerson/PhotoMode_PraiseTheSun.PhotoMode_PraiseTheSun");
	case CupSled::Core::EPioneerPoseId::PhotoJotaro:
		return TEXT("/Game/FactoryGame/Character/Player/Animation/ThirdPerson/PhotoMode_Jotaro.PhotoMode_Jotaro");
	case CupSled::Core::EPioneerPoseId::PhotoKamenRider:
		return TEXT(
		    "/Game/FactoryGame/Character/Player/Animation/ThirdPerson/PhotoMode_KamenRider.PhotoMode_KamenRider");
	case CupSled::Core::EPioneerPoseId::PhotoSailorMoon:
		return TEXT(
		    "/Game/FactoryGame/Character/Player/Animation/ThirdPerson/PhotoMode_SailorMoonA.PhotoMode_SailorMoonA");
	case CupSled::Core::EPioneerPoseId::PhotoSlavSquat:
		return TEXT("/Game/FactoryGame/Character/Player/Animation/ThirdPerson/PhotoMode_SlavSquat.PhotoMode_SlavSquat");
	case CupSled::Core::EPioneerPoseId::PhotoYamcha:
		return TEXT(
		    "/Game/FactoryGame/Character/Player/Animation/ThirdPerson/PhotoMode_YamchaPose.PhotoMode_YamchaPose");
	case CupSled::Core::EPioneerPoseId::PhotoFlex:
		return TEXT(
		    "/Game/FactoryGame/Character/Player/Animation/ThirdPerson/PhotoMode_ArnoldFlexB.PhotoMode_ArnoldFlexB");
	case CupSled::Core::EPioneerPoseId::PhotoCoolStance:
		return TEXT(
		    "/Game/FactoryGame/Character/Player/Animation/ThirdPerson/PhotoMode_CoolStanceA.PhotoMode_CoolStanceA");
	case CupSled::Core::EPioneerPoseId::PhotoFancyStance:
		return TEXT(
		    "/Game/FactoryGame/Character/Player/Animation/ThirdPerson/PhotoMode_FancyStanceA.PhotoMode_FancyStanceA");
	case CupSled::Core::EPioneerPoseId::PhotoProudStance:
		return TEXT(
		    "/Game/FactoryGame/Character/Player/Animation/ThirdPerson/PhotoMode_ProudStance.PhotoMode_ProudStance");
	case CupSled::Core::EPioneerPoseId::PhotoShinji:
		return TEXT("/Game/FactoryGame/Character/Player/Animation/ThirdPerson/PhotoMode_Shinji.PhotoMode_Shinji");
	case CupSled::Core::EPioneerPoseId::PhotoSitCrosslegged:
		return TEXT(
		    "/Game/FactoryGame/Character/Player/Animation/ThirdPerson/PhotoMode_SitCrosslegged.PhotoMode_SitCrosslegged");
	case CupSled::Core::EPioneerPoseId::PhotoSitRelaxed:
		return TEXT(
		    "/Game/FactoryGame/Character/Player/Animation/ThirdPerson/PhotoMode_SitRelaxed.PhotoMode_SitRelaxed");
	case CupSled::Core::EPioneerPoseId::PhotoWeCanDoIt:
		return TEXT("/Game/FactoryGame/Character/Player/Animation/ThirdPerson/PhotoMode_WeCanDoIt.PhotoMode_WeCanDoIt");
	case CupSled::Core::EPioneerPoseId::PhotoKoreanHeart:
		return TEXT(
		    "/Game/FactoryGame/Character/Player/Animation/ThirdPerson/PhotoMode_KoreanHeart.PhotoMode_KoreanHeart");
	case CupSled::Core::EPioneerPoseId::PhotoParry:
		return TEXT("/Game/FactoryGame/Character/Player/Animation/ThirdPerson/PhotoMode_Parry.PhotoMode_Parry");
	case CupSled::Core::EPioneerPoseId::HypertubeIdle:
		return TEXT("/Game/FactoryGame/Character/Player/Animation/ThirdPerson/HypertubeIdle_01.HypertubeIdle_01");
	case CupSled::Core::EPioneerPoseId::ParachuteIdle:
		return TEXT("/Game/FactoryGame/Character/Player/Animation/ThirdPerson/ParachuteIdle_01.ParachuteIdle_01");
	case CupSled::Core::EPioneerPoseId::HoverPackFlying:
		return TEXT("/Game/FactoryGame/Character/Player/Animation/ThirdPerson/HoverPackFlying_01.HoverPackFlying_01");
	case CupSled::Core::EPioneerPoseId::ZiplineHang:
		return TEXT(
		    "/Game/FactoryGame/Character/Player/Animation/ThirdPerson/ZiplineAttachedIdle_01.ZiplineAttachedIdle_01");
	case CupSled::Core::EPioneerPoseId::CrouchSlide:
		return TEXT("/Game/FactoryGame/Character/Player/Animation/ThirdPerson/CrouchSlide_01.CrouchSlide_01");
	default:
		return nullptr;
	}
}
} // namespace

UPhysicalMaterial* FCupSledVisualAdapter::CreateFrictionlessPhysMat(UObject* Outer)
{
	UPhysicalMaterial* Mat =
	    NewObject<UPhysicalMaterial>(IsValid(Outer) ? Outer : GetTransientPackage(), NAME_None, RF_Transient);
	if (IsValid(Mat))
	{
		Mat->Friction = 0.0f;
		Mat->StaticFriction = 0.0f;
		Mat->Restitution = 0.0f;
		Mat->bOverrideFrictionCombineMode = true;
		Mat->FrictionCombineMode = EFrictionCombineMode::Min;
		Mat->bOverrideRestitutionCombineMode = true;
		Mat->RestitutionCombineMode = EFrictionCombineMode::Min;
	}
	return Mat;
}

void FCupSledVisualAdapter::ConfigureCartPhysics(AFGWheeledVehicle* Cart, UPhysicalMaterial* FrictionlessPhysMat)
{
	if (!IsValid(Cart) || Cart->IsActorBeingDestroyed())
	{
		return;
	}

	if (UFGWheeledVehicleMovementComponent* Move = Cart->GetVehicleMovementComponent())
	{
		if (Move->bMechanicalSimEnabled)
		{
			Move->EnableMechanicalSim(false);
		}
		if (Move->bWheelFrictionEnabled)
		{
			Move->EnableWheelFriction(false);
		}
		if (Move->bSuspensionEnabled)
		{
			Move->EnableSuspension(false);
		}
		Move->EnableSelfRighting(false);
		if (Move->SleepThreshold != 0.0f)
		{
			Move->SleepThreshold = 0.0f;
		}

		// UE5 ChaosVehicles does not push GT EnableMechanicalSim/Suspension/WheelFriction bools
		// down to PVehicle or the active Chaos suspension constraints after CreateVehicle().
		UChaosWheeledVehicleSimulation* SimPT = FCupSledMovementAccess::GetWheeledSimulationPT(Move);
		if (SimPT != nullptr && SimPT->PVehicle.IsValid())
		{
			bool bNeedsDisable =
			    SimPT->PVehicle->bMechanicalSimEnabled || SimPT->PVehicle->bSuspensionEnabled ||
			    SimPT->PVehicle->bWheelFrictionEnabled ||
			    (SimPT->PVehicle->HasTorqueControlSetup() && SimPT->PVehicle->GetTorqueControl().Setup().Enabled) ||
			    (SimPT->PVehicle->HasTargetRotationControlSetup() &&
			     SimPT->PVehicle->GetTargetRotationControl().Setup().Enabled) ||
			    (SimPT->PVehicle->HasStabilizeControlSetup() && SimPT->PVehicle->GetStabilizeControl().Setup().Enabled);

			if (!bNeedsDisable)
			{
				for (const FPhysicsConstraintHandle& Handle : SimPT->ConstraintHandles)
				{
					if (Handle.IsValid())
					{
						if (const Chaos::FSuspensionConstraint* Susp =
						        static_cast<const Chaos::FSuspensionConstraint*>(Handle.Constraint))
						{
							if (Susp->GetEnabled() || Susp->GetSpringStiffness() != 0.0f ||
							    Susp->GetHardstopStiffness() != 0.0f)
							{
								bNeedsDisable = true;
								break;
							}
						}
					}
				}
			}

			if (bNeedsDisable)
			{
				USkeletalMeshComponent* CartMesh = Cart->GetMesh();
				FBodyInstance* TargetInstance = IsValid(CartMesh) ? CartMesh->GetBodyInstance() : nullptr;
				if (TargetInstance != nullptr && FPhysicsInterface::IsValid(TargetInstance->GetPhysicsActor()))
				{
					FPhysicsCommand::ExecuteWrite(
					    TargetInstance->GetPhysicsActor(),
					    [SimPT](const FPhysicsActorHandle& /*Chassis*/)
					    {
						    if (SimPT == nullptr || !SimPT->PVehicle.IsValid())
						    {
							    return;
						    }
						    Chaos::FSimpleWheeledVehicle& PVehicle = *SimPT->PVehicle;
						    PVehicle.bMechanicalSimEnabled = false;
						    PVehicle.bSuspensionEnabled = false;
						    PVehicle.bWheelFrictionEnabled = false;

						    if (PVehicle.Aerodynamics.Num() > 0)
						    {
							    PVehicle.GetAerodynamics().SetDragCoefficient(0.0f);
							    PVehicle.GetAerodynamics().SetDownforceCoefficient(0.0f);
						    }
						    if (PVehicle.HasTorqueControlSetup())
						    {
							    PVehicle.GetTorqueControl().AccessSetup().Enabled = false;
						    }
						    if (PVehicle.HasTargetRotationControlSetup())
						    {
							    PVehicle.GetTargetRotationControl().AccessSetup().Enabled = false;
						    }
						    if (PVehicle.HasStabilizeControlSetup())
						    {
							    PVehicle.GetStabilizeControl().AccessSetup().Enabled = false;
						    }

						    for (FPhysicsConstraintHandle& Handle : SimPT->ConstraintHandles)
						    {
							    if (Handle.IsValid())
							    {
								    if (Chaos::FSuspensionConstraint* Susp =
								            static_cast<Chaos::FSuspensionConstraint*>(Handle.Constraint))
								    {
									    Susp->SetEnabled(false);
									    Susp->SetSpringStiffness(0.0f);
									    Susp->SetHardstopStiffness(0.0f);
									    Susp->SetSpringPreload(0.0f);
									    Susp->SetSpringDamping(0.0f);
								    }
							    }
						    }
					    });
				}
			}
		}
	}

	if (USkeletalMeshComponent* Mesh = Cart->GetMesh())
	{
		if (Mesh->GetLinearDamping() != 0.0f)
		{
			Mesh->SetLinearDamping(0.0f);
		}
		if (Mesh->GetAngularDamping() != 0.0f)
		{
			Mesh->SetAngularDamping(0.0f);
		}
		if (IsValid(FrictionlessPhysMat) && Mesh->BodyInstance.GetPhysMaterialOverride() != FrictionlessPhysMat)
		{
			Mesh->SetPhysMaterialOverride(FrictionlessPhysMat);
		}
		if (!Mesh->BodyInstance.GetOverrideMaxDepenetrationVelocity() ||
		    Mesh->BodyInstance.GetMaxDepenetrationVelocity() > 150.0f)
		{
			Mesh->BodyInstance.SetMaxDepenetrationVelocity(150.0f);
		}
	}

	// Disable rear cart inventory / workbench interact colliders so looking near the back mounts cleanly.
	TInlineComponentArray<UPrimitiveComponent*> Prims;
	Cart->GetComponents<UPrimitiveComponent>(Prims);
	for (UPrimitiveComponent* Prim : Prims)
	{
		if (!IsValid(Prim))
		{
			continue;
		}
		const FString CompName = Prim->GetName();
		if (CompName.Contains(TEXT("WorkbenchInteract"), ESearchCase::IgnoreCase) ||
		    CompName.Contains(TEXT("Trunk"), ESearchCase::IgnoreCase) ||
		    CompName.Contains(TEXT("Storage"), ESearchCase::IgnoreCase))
		{
			if (Prim->GetCollisionEnabled() != ECollisionEnabled::NoCollision)
			{
				Prim->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			}
			Prim->SetCollisionResponseToAllChannels(ECR_Ignore);
			if (Prim->GetGenerateOverlapEvents())
			{
				Prim->SetGenerateOverlapEvents(false);
			}
		}
	}
}

void FCupSledVisualAdapter::SkipCartFoldAnimation(AFGWheeledVehicle* Cart)
{
	if (!IsValid(Cart) || Cart->IsActorBeingDestroyed() || !Cart->HasActorBegunPlay())
	{
		return;
	}
	if (UFunction* Fn = Cart->FindFunction(TEXT("FoldAnimationDone")))
	{
		if (Fn->NumParms == 0)
		{
			Cart->ProcessEvent(Fn, nullptr);
		}
	}
}

bool FCupSledVisualAdapter::IsVanillaVehicleSimDisabled(AFGWheeledVehicle* Cart)
{
	if (!IsValid(Cart) || Cart->IsActorBeingDestroyed())
	{
		return false;
	}
	UFGWheeledVehicleMovementComponent* Move = Cart->GetVehicleMovementComponent();
	const UChaosWheeledVehicleSimulation* SimPT = FCupSledMovementAccess::GetWheeledSimulationPT(Move);
	if (SimPT == nullptr || !SimPT->PVehicle.IsValid())
	{
		return false;
	}
	return !SimPT->PVehicle->bMechanicalSimEnabled && !SimPT->PVehicle->bSuspensionEnabled &&
	       !SimPT->PVehicle->bWheelFrictionEnabled;
}

UStaticMesh* FCupSledVisualAdapter::EnsureFoldedMeshLoaded()
{
	if (!CachedFoldedMesh.IsValid())
	{
		CachedFoldedMesh = LoadObject<UStaticMesh>(nullptr, kFoldedCartMeshPath);
		if (!CachedFoldedMesh.IsValid())
		{
			UE_LOG(LogFactoryCartSledding, Warning, TEXT("Failed to load folded Factory Cart mesh at %s"),
			       kFoldedCartMeshPath);
		}
	}
	return CachedFoldedMesh.Get();
}

UStaticMeshComponent* FCupSledVisualAdapter::AttachOrGetVisualSled(AFGWheeledVehicle* Cart)
{
	if (IsRunningDedicatedServer() || !IsValid(Cart) || Cart->IsActorBeingDestroyed())
	{
		return nullptr;
	}

	USkeletalMeshComponent* CartMesh = Cart->GetMesh();
	if (!IsValid(CartMesh))
	{
		return nullptr;
	}

	if (FVisualEntry* Existing = VisualEntries.Find(Cart))
	{
		if (Existing->SledMesh.IsValid())
		{
			if (!CartMesh->bHiddenInGame)
			{
				CartMesh->SetHiddenInGame(true, false);
			}
			return Existing->SledMesh.Get();
		}
	}

	UStaticMesh* FoldedMesh = EnsureFoldedMeshLoaded();
	if (!IsValid(FoldedMesh))
	{
		return nullptr;
	}

	// Hide only the wheeled chassis skeletal mesh; do not propagate to children (keeps Pioneer + sled visible).
	CartMesh->SetHiddenInGame(true, false);

	UStaticMeshComponent* SledMesh = NewObject<UStaticMeshComponent>(Cart, NAME_None, RF_Transient);
	if (!IsValid(SledMesh))
	{
		return nullptr;
	}

	ConfigureNoCollisionSledMesh(SledMesh, FoldedMesh, true);
	SledMesh->SetupAttachment(CartMesh);
	SledMesh->SetRelativeLocation(kSledRelativeLocation);
	SledMesh->SetRelativeRotation(FRotator::ZeroRotator);
	SledMesh->RegisterComponent();

	FVisualEntry& Entry = VisualEntries.FindOrAdd(Cart);
	Entry.SledMesh = SledMesh;
	Entry.CurrentBankDeg = 0.0f;

	// Disable BP_Golfcart's PostProcess component (which causes bright/white screen flashes on flips).
	TInlineComponentArray<UPostProcessComponent*> PostProcessComps;
	Cart->GetComponents<UPostProcessComponent>(PostProcessComps);
	for (UPostProcessComponent* PP : PostProcessComps)
	{
		if (IsValid(PP))
		{
			Entry.DisabledPostProcess = PP;
			Entry.bSavedPostProcessEnabled = PP->bEnabled;
			Entry.SavedPostProcessBlend = PP->BlendWeight;
			PP->bEnabled = false;
			PP->BlendWeight = 0.0f;
			break;
		}
	}

	SyncCustomization(Cart);
	return SledMesh;
}

void FCupSledVisualAdapter::SyncCustomization(AFGWheeledVehicle* Cart)
{
	if (IsRunningDedicatedServer() || !IsValid(Cart))
	{
		return;
	}

	const FVisualEntry* Entry = VisualEntries.Find(Cart);
	USkeletalMeshComponent* CartMesh = Cart->GetMesh();
	if (!Entry || !Entry->SledMesh.IsValid() || !IsValid(CartMesh))
	{
		return;
	}

	UStaticMeshComponent* SledMesh = Entry->SledMesh.Get();
	const TArray<float>& PrimData = CartMesh->GetCustomPrimitiveData().Data;
	if (PrimData.Num() > 0)
	{
		SledMesh->SetCustomPrimitiveDataFloatArray(0, PrimData);
	}
}

UStaticMeshComponent* FCupSledVisualAdapter::FindVisualSledMesh(const AFGWheeledVehicle* Cart) const
{
	if (!IsValid(Cart))
	{
		return nullptr;
	}
	if (const FVisualEntry* Entry = VisualEntries.Find(Cart))
	{
		return Entry->SledMesh.Get();
	}
	return nullptr;
}

UAnimSequence* FCupSledVisualAdapter::LoadPoseAsset(CupSled::Core::EPioneerPoseId Pose)
{
	if (Pose == CupSled::Core::EPioneerPoseId::DefaultSit || Pose == CupSled::Core::EPioneerPoseId::TPose)
	{
		return nullptr;
	}

	if (const TWeakObjectPtr<UAnimSequence>* Found = CachedPoseAnims.Find(Pose))
	{
		if (Found->IsValid())
		{
			return Found->Get();
		}
	}

	const TCHAR* ObjPath = GetThirdPersonAnimObjectPath(Pose);
	if (ObjPath == nullptr)
	{
		return nullptr;
	}

	UAnimSequence* Loaded = LoadObject<UAnimSequence>(nullptr, ObjPath);
	if (IsValid(Loaded) && !Loaded->IsValidAdditive())
	{
		CachedPoseAnims.Add(Pose, Loaded);
		return Loaded;
	}

	UE_LOG(LogFactoryCartSledding, Warning, TEXT("Vanilla pose asset unavailable or additive at %s"), ObjPath);
	return nullptr;
}

void FCupSledVisualAdapter::ClearDriverStabilization(FVisualEntry& Entry, AFGWheeledVehicle* Cart)
{
	AFGCharacterPlayer* PrevDriver = Entry.StabilizedDriver.Get();
	if (!GExitPurge && IsValid(PrevDriver) && !PrevDriver->IsActorBeingDestroyed() && IsValid(Cart))
	{
		if (USkeletalMeshComponent* Mesh3P = PrevDriver->GetMesh3P(); IsValid(Mesh3P))
		{
			Mesh3P->RemoveTickPrerequisiteActor(Cart);
		}
	}
	Entry.StabilizedDriver.Reset();
}

void FCupSledVisualAdapter::RestoreDriverPose(FVisualEntry& Entry, bool bWorldTearingDown)
{
	if (!Entry.bPoseOverridden)
	{
		return;
	}

	AFGCharacterPlayer* Driver = Entry.PoseDriver.Get();
	if (!bWorldTearingDown && !GExitPurge && IsValid(Driver) && !Driver->IsActorBeingDestroyed())
	{
		if (USkeletalMeshComponent* Mesh3P = Driver->GetMesh3P(); IsValid(Mesh3P))
		{
			if (!Driver->IsRagdolled() && !Mesh3P->IsSimulatingPhysics())
			{
				Mesh3P->SetRelativeLocationAndRotation(Entry.SavedMesh3PRelLoc, Entry.SavedMesh3PRelRot);
			}
			Mesh3P->SetAnimationMode(EAnimationMode::AnimationBlueprint, true);
		}
	}

	Entry.PoseDriver.Reset();
	Entry.bPoseOverridden = false;
	Entry.AppliedPose = CupSled::Core::EPioneerPoseId::DefaultSit;
	Entry.CurrentPioneerOffset = FVector::ZeroVector;
	Entry.CurrentPioneerRot = FRotator::ZeroRotator;
	Entry.PoseBlendAlpha = 0.0f;
	Entry.bExitingPose = false;
}

void FCupSledVisualAdapter::UpdateTrickAndBankVisuals(AFGWheeledVehicle* Cart,
                                                      const CupSled::Core::FSledTrickCatalog& TrickCatalog,
                                                      uint8 ActiveTrickId, bool bIsGrab, bool bIsGrind,
                                                      bool bIsWipedOut, uint8 ActiveCartFlipId,
                                                      const FVector& CartFlipAnglesDeg, bool bCartFlipCatchPopActive,
                                                      float TargetBankAngleDeg, float DeltaTime, float PoseBlendInSec)
{
	if (IsRunningDedicatedServer() || !IsValid(Cart) || Cart->IsActorBeingDestroyed())
	{
		return;
	}

	UStaticMeshComponent* SledMesh = AttachOrGetVisualSled(Cart);
	if (!IsValid(SledMesh))
	{
		return;
	}

	FVisualEntry* Entry = VisualEntries.Find(Cart);
	if (!Entry)
	{
		return;
	}

	// Keep BP_Golfcart's trick PostProcess flash suppressed every tick so Blueprint tick cannot re-enable it.
	if (UPostProcessComponent* PP = Entry->DisabledPostProcess.Get(); IsValid(PP))
	{
		if (PP->bEnabled)
		{
			PP->bEnabled = false;
		}
		if (PP->BlendWeight > 0.0f)
		{
			PP->BlendWeight = 0.0f;
		}
	}

	auto HasNonZeroVec = [](const CupSled::Core::DVec3& V) -> bool
	{ return FMath::Abs(V.X) > 0.05 || FMath::Abs(V.Y) > 0.05 || FMath::Abs(V.Z) > 0.05; };

	const CupSled::Core::FGrabTrickDef* GrabDef =
	    (bIsGrab && ActiveTrickId != 0) ? CupSled::Core::FindGrabTrickById(TrickCatalog, ActiveTrickId) : nullptr;
	const bool bHasRealGrabVisual =
	    GrabDef != nullptr &&
	    ((GrabDef->Visual.Pose != CupSled::Core::EPioneerPoseId::DefaultSit) ||
	     HasNonZeroVec(GrabDef->Visual.PioneerOffsetCm) || HasNonZeroVec(GrabDef->Visual.PioneerRotDeg) ||
	     HasNonZeroVec(GrabDef->Visual.SledOffsetCm) || HasNonZeroVec(GrabDef->Visual.SledRotDeg));

	const bool bHasCartFlipSpin =
	    !bIsGrind && !bIsWipedOut && (ActiveCartFlipId != 0 || !CartFlipAnglesDeg.IsNearlyZero(0.5));

	CupSled::Core::FTrickVisualSpec Spec{};
	bool bWantsTrickVisual = false;
	FVector CartFlipRelOffset = FVector::ZeroVector;
	if (bHasRealGrabVisual)
	{
		Spec = GrabDef->Visual;
		bWantsTrickVisual = true;
		if (bHasCartFlipSpin)
		{
			Spec.SledOffsetCm = {};
			Spec.SledRotDeg = {};
			const CupSled::Core::FCartFlipTrickDef* CartFlip =
			    CupSled::Core::FindCartFlipTrickById(TrickCatalog, ActiveCartFlipId);
			const double PopCm = CartFlip ? CartFlip->PopHeightCm : 24.0;
			CartFlipRelOffset = FVector(0.0, 0.0, -PopCm * 0.55);
		}
	}
	else if (bIsGrind && ActiveTrickId != 0)
	{
		if (const CupSled::Core::FGrindTrickDef* Grind = CupSled::Core::FindGrindTrickById(TrickCatalog, ActiveTrickId))
		{
			Spec = Grind->Visual;
			bWantsTrickVisual = (Spec.Pose != CupSled::Core::EPioneerPoseId::DefaultSit) ||
			                    HasNonZeroVec(Spec.PioneerOffsetCm) || HasNonZeroVec(Spec.PioneerRotDeg) ||
			                    HasNonZeroVec(Spec.SledOffsetCm) || HasNonZeroVec(Spec.SledRotDeg);
		}
	}
	else if (bHasCartFlipSpin)
	{
		if (const CupSled::Core::FCartFlipTrickDef* CartFlip =
		        CupSled::Core::FindCartFlipTrickById(TrickCatalog, ActiveCartFlipId))
		{
			Spec.Pose = CartFlip->Pose;
			Spec.PioneerOffsetCm = {0.0, 0.0, 18.0};
			CartFlipRelOffset = FVector(0.0, 0.0, -CartFlip->PopHeightCm * 0.55);
			bWantsTrickVisual = (Spec.Pose != CupSled::Core::EPioneerPoseId::DefaultSit);
		}
		else
		{
			Spec.Pose = CupSled::Core::EPioneerPoseId::JumpIdle;
			Spec.PioneerOffsetCm = {0.0, 0.0, 18.0};
			CartFlipRelOffset = FVector(0.0, 0.0, -12.0);
			bWantsTrickVisual = true;
		}
	}
	else if (bIsWipedOut)
	{
		Spec.Pose = CupSled::Core::EPioneerPoseId::JumpIdle;
		Spec.PioneerOffsetCm = {0.0, 0.0, 8.0};
		Spec.PioneerRotDeg = {-18.0, 22.0, 28.0};
		Spec.SledOffsetCm = {0.0, 0.0, -6.0};
		Spec.SledRotDeg = {16.0, 24.0, 32.0};
		bWantsTrickVisual = true;
	}

	const float Dt = FMath::Max(DeltaTime, 0.0f);
	const float BlendDur = FMath::Clamp(PoseBlendInSec, 0.05f, 0.60f);
	const uint16 VisualTrickKey =
	    bHasCartFlipSpin
	        ? static_cast<uint16>(0x400u | ActiveCartFlipId)
	        : (bHasRealGrabVisual
	               ? static_cast<uint16>(0x100u | ActiveTrickId)
	               : ((bIsGrind && ActiveTrickId != 0) ? static_cast<uint16>(0x200u | ActiveTrickId) : 0u));

	if (VisualTrickKey != Entry->LastTrickVisualKey)
	{
		if (Entry->LastTrickVisualKey == 0 && VisualTrickKey != 0 && !Entry->bPoseOverridden)
		{
			Entry->PoseBlendAlpha = 0.0f;
		}
		Entry->LastTrickVisualKey = VisualTrickKey;
		if (VisualTrickKey != 0)
		{
			Entry->SnapBounceTimerSec = 0.14f;
		}
	}
	Entry->SnapBounceTimerSec = FMath::Max(0.0f, Entry->SnapBounceTimerSec - Dt);

	if (bCartFlipCatchPopActive && !Entry->bLastCatchPop)
	{
		Entry->CatchPopTimerSec = 0.15f;
	}
	Entry->bLastCatchPop = bCartFlipCatchPopActive;
	Entry->CatchPopTimerSec = FMath::Max(0.0f, Entry->CatchPopTimerSec - Dt);

	const float SnapPulse =
	    (Entry->SnapBounceTimerSec > 0.0f) ? FMath::Sin((Entry->SnapBounceTimerSec / 0.14f) * UE_PI) : 0.0f;
	const float CatchPulse =
	    (Entry->CatchPopTimerSec > 0.0f) ? FMath::Sin((Entry->CatchPopTimerSec / 0.15f) * UE_PI) : 0.0f;

	const float ClampedBank = FMath::Clamp(TargetBankAngleDeg, -75.0f, 75.0f);
	Entry->CurrentBankDeg = FMath::FInterpTo(Entry->CurrentBankDeg, ClampedBank, Dt, 18.0f);

	const float SledTrickRate = FMath::Clamp(3.6f / BlendDur, 10.0f, 22.0f);
	const float InterpRate = bHasCartFlipSpin ? 26.0f : (bWantsTrickVisual ? SledTrickRate : 18.0f);
	const FVector TargetSledOff = FVector(Spec.SledOffsetCm.X, Spec.SledOffsetCm.Y, Spec.SledOffsetCm.Z) +
	                              CartFlipRelOffset + FVector(0.0, 0.0, -5.0 * CatchPulse + 4.0 * SnapPulse);
	const FRotator TargetSledRot(Spec.SledRotDeg.X, Spec.SledRotDeg.Y, Spec.SledRotDeg.Z);
	Entry->CurrentSledOffset = FMath::VInterpTo(Entry->CurrentSledOffset, TargetSledOff, Dt, InterpRate);

	SledMesh->SetRelativeLocation(kSledRelativeLocation + Entry->CurrentSledOffset);
	if (bHasCartFlipSpin)
	{
		// Compose axis-angle quaternions directly so +/-90 deg pitch spins never hit Euler gimbal lock.
		const FQuat SpinQuat = FQuat(FVector::UpVector, FMath::DegreesToRadians(CartFlipAnglesDeg.Y)) *
		                       FQuat(FVector::RightVector, FMath::DegreesToRadians(CartFlipAnglesDeg.X)) *
		                       FQuat(FVector::ForwardVector, FMath::DegreesToRadians(CartFlipAnglesDeg.Z));
		Entry->bWasCartFlipSpinning = true;
		Entry->LastCartFlipSpinQuat = SpinQuat;
		Entry->CurrentSledQuat = SpinQuat;
		SledMesh->SetRelativeRotation(SpinQuat);
	}
	else
	{
		if (Entry->bWasCartFlipSpinning)
		{
			Entry->CurrentSledQuat = Entry->LastCartFlipSpinQuat;
			Entry->bWasCartFlipSpinning = false;
		}
		const FRotator SnapKickRot = TargetSledRot * (0.14f * SnapPulse);
		const float BankForSled = (bWantsTrickVisual && bHasRealGrabVisual) ? 0.0f : Entry->CurrentBankDeg;
		const FQuat GoalQuat =
		    FRotator(0.0, 0.0, BankForSled).Quaternion() * (TargetSledRot + SnapKickRot).Quaternion();
		const float BlendAlpha = FMath::Clamp(1.0f - FMath::Exp(-InterpRate * Dt), 0.0f, 1.0f);
		Entry->CurrentSledQuat = FQuat::Slerp(Entry->CurrentSledQuat, GoalQuat, BlendAlpha).GetNormalized();
		SledMesh->SetRelativeRotation(Entry->CurrentSledQuat);
	}

	AFGCharacterPlayer* Driver = Cast<AFGCharacterPlayer>(Cart->GetDriver());
	if (Entry->StabilizedDriver.IsValid() && Entry->StabilizedDriver.Get() != Driver)
	{
		ClearDriverStabilization(*Entry, Cart);
	}
	if (IsValid(Driver) && !Driver->IsActorBeingDestroyed() && !Driver->IsRagdolled())
	{
		if (USkeletalMeshComponent* DriverMesh3P = Driver->GetMesh3P();
		    IsValid(DriverMesh3P) && !DriverMesh3P->IsSimulatingPhysics())
		{
			if (Entry->StabilizedDriver.Get() != Driver)
			{
				Entry->StabilizedDriver = Driver;
				DriverMesh3P->AddTickPrerequisiteActor(Cart);
			}
			// Reset AnimInstance dynamics (cloth/head/torso spring chains) so high-speed sled movement cannot wobble bones.
			DriverMesh3P->ResetAnimInstanceDynamics(ETeleportType::TeleportPhysics);
			if (!Entry->bPoseOverridden)
			{
				if (UFGCharacterAnimInstance* CharAnim =
				        Cast<UFGCharacterAnimInstance>(DriverMesh3P->GetAnimInstance()))
				{
					CharAnim->mAccelerationVectorLength = 0.0f;
					CharAnim->mAccelerationLocalNormalized = FVector::ZeroVector;
					CharAnim->mYawDelta = 0.0f;
				}
			}
		}
	}

	if (Entry->bPoseOverridden &&
	    (!IsValid(Driver) || Entry->PoseDriver.Get() != Driver || Driver->IsActorBeingDestroyed()))
	{
		RestoreDriverPose(*Entry, false);
	}

	if (!bWantsTrickVisual)
	{
		if (Entry->bPoseOverridden && IsValid(Driver) && !Driver->IsActorBeingDestroyed())
		{
			USkeletalMeshComponent* Mesh3P = Driver->GetMesh3P();
			if (!IsValid(Mesh3P) || Driver->IsRagdolled() || Mesh3P->IsSimulatingPhysics())
			{
				RestoreDriverPose(*Entry, false);
				return;
			}
			Entry->bExitingPose = true;
			Entry->PoseBlendAlpha = FMath::Clamp(Entry->PoseBlendAlpha - Dt / (BlendDur * 0.75f), 0.0f, 1.0f);
			const float ExitRate = FMath::Clamp(7.5f / BlendDur, 10.0f, 28.0f);
			Entry->CurrentPioneerOffset =
			    FMath::VInterpTo(Entry->CurrentPioneerOffset, FVector::ZeroVector, Dt, ExitRate);
			Entry->CurrentPioneerRot = FMath::RInterpTo(Entry->CurrentPioneerRot, FRotator::ZeroRotator, Dt, ExitRate);

			const FQuat ComposedRot = FQuat(Entry->CurrentPioneerRot) * FQuat(Entry->SavedMesh3PRelRot);
			Mesh3P->SetRelativeLocationAndRotation(Entry->SavedMesh3PRelLoc + Entry->CurrentPioneerOffset,
			                                       ComposedRot.Rotator());

			if (Entry->PoseBlendAlpha <= 0.02f ||
			    (Entry->CurrentPioneerOffset.IsNearlyZero(0.5) && Entry->CurrentPioneerRot.IsNearlyZero(1.0)))
			{
				RestoreDriverPose(*Entry, false);
			}
		}
		return;
	}

	if (!IsValid(Driver) || Driver->IsActorBeingDestroyed())
	{
		return;
	}

	USkeletalMeshComponent* Mesh3P = Driver->GetMesh3P();
	if (!IsValid(Mesh3P))
	{
		return;
	}

	Entry->bExitingPose = false;
	if (!Entry->bPoseOverridden)
	{
		Entry->PoseDriver = Driver;
		Entry->bPoseOverridden = true;
		Entry->AppliedPose = CupSled::Core::EPioneerPoseId::DefaultSit;
		Entry->SavedMesh3PRelLoc = Mesh3P->GetRelativeLocation();
		Entry->SavedMesh3PRelRot = Mesh3P->GetRelativeRotation();
		Entry->CurrentPioneerOffset = FVector::ZeroVector;
		Entry->CurrentPioneerRot = FRotator::ZeroRotator;
		Entry->PoseBlendAlpha = 0.0f;
	}

	if (Entry->AppliedPose != Spec.Pose)
	{
		Entry->AppliedPose = Spec.Pose;
		if (Spec.Pose == CupSled::Core::EPioneerPoseId::DefaultSit)
		{
			Mesh3P->SetAnimationMode(EAnimationMode::AnimationBlueprint, true);
		}
		else if (Spec.Pose == CupSled::Core::EPioneerPoseId::TPose)
		{
			Mesh3P->SetAnimationMode(EAnimationMode::AnimationSingleNode);
			Mesh3P->SetAnimation(nullptr);
		}
		else
		{
			if (UAnimSequence* Seq = LoadPoseAsset(Spec.Pose); IsValid(Seq))
			{
				Mesh3P->PlayAnimation(Seq, true);
			}
			else
			{
				Mesh3P->SetAnimationMode(EAnimationMode::AnimationSingleNode);
				Mesh3P->SetAnimation(nullptr);
			}
		}
	}

	Entry->PoseBlendAlpha = FMath::Clamp(Entry->PoseBlendAlpha + Dt / BlendDur, 0.0f, 1.0f);
	const float SmoothAlpha = FMath::SmoothStep(0.0f, 1.0f, Entry->PoseBlendAlpha);
	const float PioneerRate = FMath::Clamp(6.0f / BlendDur, 8.0f, 26.0f);

	const FVector GoalPioneerOff(Spec.PioneerOffsetCm.X * SmoothAlpha, Spec.PioneerOffsetCm.Y * SmoothAlpha,
	                             (Spec.PioneerOffsetCm.Z + 6.0 * SnapPulse - 4.0 * CatchPulse) * SmoothAlpha);
	const FRotator GoalPioneerRot(Spec.PioneerRotDeg.X * SmoothAlpha, Spec.PioneerRotDeg.Y * SmoothAlpha,
	                              Spec.PioneerRotDeg.Z * SmoothAlpha);
	Entry->CurrentPioneerOffset = FMath::VInterpTo(Entry->CurrentPioneerOffset, GoalPioneerOff, Dt, PioneerRate);
	Entry->CurrentPioneerRot = FMath::RInterpTo(Entry->CurrentPioneerRot, GoalPioneerRot, Dt, PioneerRate);

	// Compose trick rotation left of SavedMesh3PRelRot so Pitch/Yaw/Roll follow vehicle axes despite -90 deg Mesh3P yaw.
	const FQuat ComposedRot =
	    FQuat(Entry->CurrentPioneerRot + GoalPioneerRot * (0.12f * SnapPulse)) * FQuat(Entry->SavedMesh3PRelRot);
	Mesh3P->SetRelativeLocationAndRotation(Entry->SavedMesh3PRelLoc + Entry->CurrentPioneerOffset,
	                                       ComposedRot.Rotator());
}

void FCupSledVisualAdapter::UpdateCarriedSledVisuals(UWorld* World, bool bEnabled, UClass* RegCartDescClass,
                                                     UClass* GoldCartDescClass,
                                                     const TSet<const AFGCharacterPlayer*>& RemoteCarryingPlayers)
{
#if UE_SERVER
	return;
#else
	if (IsRunningDedicatedServer() || !IsValid(World))
	{
		return;
	}

	if (!bEnabled)
	{
		for (auto& Pair : CarriedSledMeshes)
		{
			DestroyCompIfValid(Pair.Value.Mesh3PComp);
			DestroyCompIfValid(Pair.Value.Mesh1PComp);
		}
		CarriedSledMeshes.Empty();
		return;
	}

	for (auto It = CarriedSledMeshes.CreateIterator(); It; ++It)
	{
		const AFGCharacterPlayer* Char = It.Key().Get();
		if (!IsValid(Char) || Char->IsActorBeingDestroyed())
		{
			DestroyCompIfValid(It.Value().Mesh3PComp);
			DestroyCompIfValid(It.Value().Mesh1PComp);
			It.RemoveCurrent();
		}
	}

	UStaticMesh* FoldedMesh = EnsureFoldedMeshLoaded();
	if (!IsValid(FoldedMesh))
	{
		return;
	}

	for (TActorIterator<AFGCharacterPlayer> It(World); It; ++It)
	{
		AFGCharacterPlayer* Char = *It;
		if (!IsValid(Char) || Char->IsActorBeingDestroyed())
		{
			continue;
		}

		auto HasOwnedGolfCart = [&](const AFGCharacterPlayer* Player) -> bool
		{
			const auto CheckInv = [&](const UFGInventoryComponent* Inv) -> bool
			{
				if (!IsValid(Inv))
				{
					return false;
				}
				if (IsValid(RegCartDescClass) && Inv->HasItems(RegCartDescClass, 1))
				{
					return true;
				}
				if (IsValid(GoldCartDescClass) && Inv->HasItems(GoldCartDescClass, 1))
				{
					return true;
				}
				return false;
			};
			return CheckInv(Player->GetInventory()) || CheckInv(Player->GetEquipmentSlot(EEquipmentSlot::ES_ARMS));
		};

		const bool bShowCarry =
		    Char->IsAliveAndWell() && !Char->IsRagdolled() && !Char->IsDrivingVehicle() &&
		    !Char->IsBuildGunEquipped() && Char->GetActiveEquipments().Num() == 0 &&
		    (Char->IsLocallyControlled() ? HasOwnedGolfCart(Char) : RemoteCarryingPlayers.Contains(Char));

		FCarriedSledVisual* Existing = CarriedSledMeshes.Find(Char);
		if (!bShowCarry && !Existing)
		{
			continue;
		}

		FCarriedSledVisual& Visual = CarriedSledMeshes.FindOrAdd(Char);
		USkeletalMeshComponent* Mesh3P = Char->GetMesh3P();
		if (IsValid(Mesh3P))
		{
			UStaticMeshComponent* Comp3P = Visual.Mesh3PComp.Get();
			if (!IsValid(Comp3P) && bShowCarry)
			{
				Comp3P = NewObject<UStaticMeshComponent>(Char, NAME_None, RF_Transient);
				if (IsValid(Comp3P))
				{
					const FName Socket3P = ResolveRightHandSocket(Mesh3P);
					ConfigureNoCollisionSledMesh(Comp3P, FoldedMesh, true);
					Comp3P->SetupAttachment(Mesh3P, Socket3P);
					if (Socket3P != NAME_None)
					{
						Comp3P->SetRelativeLocation(FVector(4.0, 2.0, -8.0));
						Comp3P->SetRelativeRotation(FRotator(0.0, 90.0, 18.0));
					}
					else
					{
						Comp3P->SetRelativeLocation(FVector(0.0, 22.0, 48.0));
						Comp3P->SetRelativeRotation(FRotator(0.0, 0.0, 82.0));
					}
					Comp3P->SetRelativeScale3D(FVector(0.55));
					Comp3P->RegisterComponent();
					Visual.Mesh3PComp = Comp3P;
				}
			}
			if (IsValid(Comp3P))
			{
				const bool bHide3PForOwner = Char->IsLocallyControlled() && Char->IsFirstPerson();
				if (Comp3P->bOwnerNoSee != bHide3PForOwner)
				{
					Comp3P->SetOwnerNoSee(bHide3PForOwner);
				}
				if (Comp3P->IsVisible() != bShowCarry)
				{
					Comp3P->SetVisibility(bShowCarry, false);
				}
			}
		}

		const bool bShow1P = bShowCarry && Char->IsLocallyControlled() && Char->IsFirstPerson();
		UStaticMeshComponent* Comp1P = Visual.Mesh1PComp.Get();
		if (!IsValid(Comp1P) && bShow1P)
		{
			if (USkeletalMeshComponent* Mesh1P = Char->GetMesh1P(); IsValid(Mesh1P))
			{
				Comp1P = NewObject<UStaticMeshComponent>(Char, NAME_None, RF_Transient);
				if (IsValid(Comp1P))
				{
					const FName Socket1P = ResolveRightHandSocket(Mesh1P);
					ConfigureNoCollisionSledMesh(Comp1P, FoldedMesh, false);
					Comp1P->SetOnlyOwnerSee(true);
					Comp1P->SetupAttachment(Mesh1P, Socket1P);
					if (Socket1P != NAME_None)
					{
						Comp1P->SetRelativeLocation(FVector(6.0, 4.0, -6.0));
					}
					else
					{
						Comp1P->SetRelativeLocation(FVector(34.0, 22.0, -24.0));
					}
					Comp1P->SetRelativeRotation(FRotator(-12.0, 95.0, 15.0));
					Comp1P->SetRelativeScale3D(FVector(0.24));
					Comp1P->RegisterComponent();
					Visual.Mesh1PComp = Comp1P;
				}
			}
		}
		if (IsValid(Comp1P) && Comp1P->IsVisible() != bShow1P)
		{
			Comp1P->SetVisibility(bShow1P, false);
		}
	}
#endif
}

void FCupSledVisualAdapter::RestoreDriverPoseForCart(AFGWheeledVehicle* Cart)
{
	if (!IsValid(Cart))
	{
		return;
	}
	if (FVisualEntry* Entry = VisualEntries.Find(Cart))
	{
		ClearDriverStabilization(*Entry, Cart);
		RestoreDriverPose(*Entry, false);
	}
}

void FCupSledVisualAdapter::RestoreCart(AFGWheeledVehicle* Cart, bool bWorldTearingDown)
{
	if (FVisualEntry* Entry = VisualEntries.Find(Cart))
	{
		ClearDriverStabilization(*Entry, Cart);
		RestoreDriverPose(*Entry, bWorldTearingDown);
		if (!bWorldTearingDown && !GExitPurge)
		{
			if (UPostProcessComponent* PP = Entry->DisabledPostProcess.Get(); IsValid(PP))
			{
				PP->bEnabled = Entry->bSavedPostProcessEnabled;
				PP->BlendWeight = Entry->SavedPostProcessBlend;
			}
			DestroyCompIfValid(Entry->SledMesh);
		}
	}

	if (!IsValid(Cart))
	{
		VisualEntries.Remove(Cart);
		PruneInvalidEntries(bWorldTearingDown);
		return;
	}

	if (!bWorldTearingDown && !GExitPurge)
	{
		if (USkeletalMeshComponent* CartMesh = Cart->GetMesh(); IsValid(CartMesh))
		{
			CartMesh->SetHiddenInGame(false, false);
			CartMesh->SetPhysMaterialOverride(nullptr);
		}
	}

	VisualEntries.Remove(Cart);
}

void FCupSledVisualAdapter::PruneInvalidEntries(bool bWorldTearingDown)
{
	for (auto It = VisualEntries.CreateIterator(); It; ++It)
	{
		const AFGWheeledVehicle* Cart = It.Key().Get();
		if (IsValid(Cart) && !Cart->IsActorBeingDestroyed())
		{
			continue;
		}
		FVisualEntry& Entry = It.Value();
		ClearDriverStabilization(Entry, It.Key().Get());
		RestoreDriverPose(Entry, bWorldTearingDown);
		if (!bWorldTearingDown && !GExitPurge)
		{
			if (UPostProcessComponent* PP = Entry.DisabledPostProcess.Get(); IsValid(PP))
			{
				PP->bEnabled = Entry.bSavedPostProcessEnabled;
				PP->BlendWeight = Entry.SavedPostProcessBlend;
			}
			DestroyCompIfValid(Entry.SledMesh);
		}
		It.RemoveCurrent();
	}
}

void FCupSledVisualAdapter::ClearAll()
{
	for (auto& Pair : CarriedSledMeshes)
	{
		DestroyCompIfValid(Pair.Value.Mesh3PComp);
		DestroyCompIfValid(Pair.Value.Mesh1PComp);
	}
	CarriedSledMeshes.Empty();
	CachedPoseAnims.Empty();
	VisualEntries.Empty();
}
