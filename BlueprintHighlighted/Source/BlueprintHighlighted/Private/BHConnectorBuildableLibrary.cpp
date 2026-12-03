#include "BHConnectorBuildableLibrary.h"

#include "Equipment/FGBuildGunDismantle.h"
#include "FGBuildableSubsystem.h"
#include "Patching/NativeHookManager.h"
#include "FGBlueprintFunctionLibrary.h"
#include "FGBlueprintSubsystem.h"
#include "FGElevatorCabin.h"
#include "FGRecipeManager.h"
#include "FGRecipe.h"
#include "FGSplineBuildableInterface.h"
#include "FGCircuitConnectionComponent.h"
#include "FGPowerConnectionComponent.h"
#include "FGFactoryConnectionComponent.h"
#include "FGPipeConnectionComponent.h"
#include "FGRailroadTrackConnectionComponent.h"
#include "Buildables/FGBuildable.h"
#include "Buildables/FGBuildableConveyorAttachment.h"
#include "Buildables/FGBuildableConveyorLift.h"
#include "Buildables/FGBuildableElevator.h"
#include "Buildables/FGBuildableFloodlight.h"
#include "Buildables/FGBuildablePassthrough.h"
#include "Buildables/FGBuildablePipeBase.h"
#include "FGConnectionComponent.h"
#include "Buildables/FGBuildableRailroadTrack.h"
#include "Buildables/FGBuildableSplitterSmart.h"
#include "Buildables/FGBuildableWire.h"
#include "Resources/FGNoneDescriptor.h"
#include "UObject/UnrealType.h"
#include <Buildables/FGBuildableFactoryBuilding.h>
#include "Buildables/FGBuildablePole.h"
#include "FGBuildablePolePipe.h"

namespace
{
	bool IsCopiedPowerEndpoint(const UFGPowerConnectionComponent* Power, const AFGBuildable* Copy)
	{
		return IsValid(Copy) && IsValid(Power) && Power->GetOwner() == Copy && Power->IsRegistered();
	}

	bool ConnectCopiedFloorStopPower(
		AFGBuildableElevator* Shaft,
		UFGPowerConnectionComponent* ShaftPower,
		const TArray<AFGBuildableElevatorFloorStop*>& Stops)
	{
		if (!IsCopiedPowerEndpoint(ShaftPower, Shaft))
		{
			return false;
		}

		TArray<TPair<AFGBuildableElevatorFloorStop*, UFGPowerConnectionComponent*>> StopPowerEndpoints;
		for (AFGBuildableElevatorFloorStop* Stop : Stops)
		{
			if (!IsValid(Stop))
			{
				return false;
			}
			TInlineComponentArray<UFGPowerConnectionComponent*> Components(Stop);
			if (Components.IsEmpty())
			{
				return false;
			}
			for (UFGPowerConnectionComponent* Power : Components)
			{
				if (!IsCopiedPowerEndpoint(Power, Stop))
				{
					return false;
				}
				StopPowerEndpoints.Emplace(Stop, Power);
			}
		}

		for (const auto& Endpoint : StopPowerEndpoints)
		{
			if (!IsCopiedPowerEndpoint(ShaftPower, Shaft) || !IsCopiedPowerEndpoint(Endpoint.Value, Endpoint.Key))
			{
				return false;
			}
			ShaftPower->AddHiddenConnection(Endpoint.Value);
		}
		return true;
	}

	void UntrackTemporaryActor(AActor* Actor)
	{
		if (IsValid(Actor) && Actor->GetNetMode() != NM_DedicatedServer)
		{
			UFGBlueprintFunctionLibrary::RemoveStaticSignificance(Actor);
		}
	}

	void DestroyElevatorCopies(AFGBuildableElevator* Shaft, const TArray<AFGBuildableElevatorFloorStop*>& Stops)
	{
		for (AFGBuildableElevatorFloorStop* Stop : Stops)
		{
			if (IsValid(Stop))
			{
				Stop->Destroy();
			}
		}
		if (IsValid(Shaft))
		{
			Shaft->Destroy();
		}
	}

	// Components are created from the same construction script when spawning from the same class,
	// so matching by component name finds the equivalent connector on a freshly duplicated buildable.
	template<typename TConnection>
	TConnection* FindMatchingComponentByName(AFGBuildable* NewBuildable, TConnection* OriginalComponent)
	{
		if (!NewBuildable || !OriginalComponent)
		{
			return nullptr;
		}

		const FName TargetName = OriginalComponent->GetFName();

		TArray<TConnection*> Candidates;
		NewBuildable->GetComponents<TConnection>(Candidates);

		for (TConnection* Candidate : Candidates)
		{
			if (Candidate->GetFName() == TargetName)
			{
				return Candidate;
			}
		}

		// Fall back to the first free connector of the same class if the name didn't match -
		// better than failing outright when a subclass renames its components.
		return Candidates.Num() > 0 ? Candidates[0] : nullptr;
	}

	UFGCircuitConnectionComponent* FindMatchingCircuitConnection(AFGBuildable* NewBuildable, UFGCircuitConnectionComponent* OriginalConnection)
	{
		return FindMatchingComponentByName(NewBuildable, OriginalConnection);
	}

	void CopySavedConnectionDirections(AFGBuildableConveyorAttachment* Original, AFGBuildableConveyorAttachment* Copy)
	{
		static const FArrayProperty* SavedDirectionsProperty = CastField<FArrayProperty>(
			AFGBuildableConveyorAttachment::StaticClass()->FindPropertyByName(TEXT("mSavedDirections")));
		if (!SavedDirectionsProperty)
		{
			return;
		}

		FScriptArrayHelper OriginalDirections(SavedDirectionsProperty, SavedDirectionsProperty->ContainerPtrToValuePtr<void>(Original));
		if (OriginalDirections.Num() == 0)
		{
			Original->SaveCurrentDirections();
		}

		SavedDirectionsProperty->CopyCompleteValue_InContainer(Copy, Original);
	}

	void CopySplitterSortRules(AFGBuildable* Original, AFGBuildable* Copy)
	{
		AFGBuildableSplitterSmart* OriginalSplitter = Cast<AFGBuildableSplitterSmart>(Original);
		AFGBuildableSplitterSmart* NewSplitter = Cast<AFGBuildableSplitterSmart>(Copy);
		if (OriginalSplitter && NewSplitter)
		{
			NewSplitter->SetSortRules(OriginalSplitter->GetSortRules());
		}
	}

	struct FBalancerProps
	{
		FObjectPropertyBase* Leader = nullptr;
		FArrayProperty* Modules = nullptr;
		FObjectPropertyBase* Module = nullptr;
		FArrayProperty* Filters = nullptr;
		FClassProperty* FilterClass = nullptr;
		UFunction* SetFilters = nullptr;

		bool IsValid() const
		{
			return Leader && Modules && Module && Filters && FilterClass && SetFilters;
		}
	};

	FBalancerProps FindBalancerProps(UClass* Class)
	{
		FBalancerProps Props;
		if (!Class)
		{
			return Props;
		}

		Props.Leader = CastField<FObjectPropertyBase>(Class->FindPropertyByName(TEXT("GroupLeader")));
		Props.Modules = CastField<FArrayProperty>(Class->FindPropertyByName(TEXT("mGroupModules")));
		Props.Module = Props.Modules ? CastField<FObjectPropertyBase>(Props.Modules->Inner) : nullptr;
		Props.Filters = CastField<FArrayProperty>(Class->FindPropertyByName(TEXT("mFilteredItems")));
		Props.FilterClass = Props.Filters ? CastField<FClassProperty>(Props.Filters->Inner) : nullptr;
		Props.SetFilters = Class->FindFunctionByName(TEXT("SetFilteredItems"));
		return Props;
	}

	void AddModule(const FBalancerProps& Props, AFGBuildable* Leader, AFGBuildable* Module)
	{
		FScriptArrayHelper Modules(Props.Modules, Props.Modules->ContainerPtrToValuePtr<void>(Leader));
		for (int32 Index = 0; Index < Modules.Num(); ++Index)
		{
			if (Props.Module->GetObjectPropertyValue(Modules.GetRawPtr(Index)) == Module)
			{
				return;
			}
		}

		Props.Module->SetObjectPropertyValue(Modules.GetRawPtr(Modules.AddValue()), Module);
	}

	void ApplyFilters(const FBalancerProps& Props, AFGBuildable* Original, AFGBuildable* Copy)
	{
		TArray<UClass*> ItemClasses;
		FScriptArrayHelper Items(Props.Filters, Props.Filters->ContainerPtrToValuePtr<void>(Original));
		for (int32 Index = 0; Index < Items.Num(); ++Index)
		{
			UClass* ItemClass = Cast<UClass>(Props.FilterClass->GetObjectPropertyValue(Items.GetRawPtr(Index)));
			if (ItemClass && !ItemClass->IsChildOf(UFGNoneDescriptor::StaticClass()))
			{
				ItemClasses.Add(ItemClass);
			}
		}

		if (ItemClasses.Num() == 0)
		{
			return;
		}

		struct FParams
		{
			TArray<TSubclassOf<UFGItemDescriptor>> Items;
		};

		FParams Params;
		for (UClass* ItemClass : ItemClasses)
		{
			Params.Items.Add(ItemClass);
		}
		Copy->ProcessEvent(Props.SetFilters, &Params);
	}

	bool IsLowerLocation(const FVector& Location, const FVector& Best)
	{
		if (Location.X != Best.X)
		{
			return Location.X < Best.X;
		}
		if (Location.Y != Best.Y)
		{
			return Location.Y < Best.Y;
		}
		return Location.Z < Best.Z;
	}

	void CopyLoadBalancerSettings(AFGBuildable* Original, AFGBuildable* Copy)
	{
		const FBalancerProps Props = FindBalancerProps(Original->GetClass());
		if (!Props.IsValid() || Original->GetClass() != Copy->GetClass())
		{
			return;
		}

		AFGBuildable* OriginalLeader = Cast<AFGBuildable>(Props.Leader->GetObjectPropertyValue_InContainer(Original));
		if (!OriginalLeader)
		{
			OriginalLeader = Original;
		}

		TArray<AFGBuildable*> OriginalMembers;
		OriginalMembers.Add(OriginalLeader);
		FScriptArrayHelper LeaderModules(Props.Modules, Props.Modules->ContainerPtrToValuePtr<void>(OriginalLeader));
		for (int32 Index = 0; Index < LeaderModules.Num(); ++Index)
		{
			if (AFGBuildable* Module = Cast<AFGBuildable>(Props.Module->GetObjectPropertyValue(LeaderModules.GetRawPtr(Index))))
			{
				OriginalMembers.AddUnique(Module);
			}
		}

		const FTransform Delta = Copy->GetActorTransform() * Original->GetActorTransform().Inverse();
		TArray<TPair<AFGBuildable*, AFGBuildable*>> Copies;
		Copies.Emplace(Original, Copy);

		if (AFGBuildableSubsystem* Subsystem = AFGBuildableSubsystem::Get(Copy))
		{
			for (AFGBuildable* Member : OriginalMembers)
			{
				if (!Member || Member == Original)
				{
					continue;
				}

				const FVector ExpectedLocation = (Delta * Member->GetActorTransform()).GetLocation();
				AFGBuildable* Found = nullptr;
				float BestDistSq = FMath::Square(5.f);
				for (AFGBuildable* Buildable : Subsystem->GetAllBuildablesRef())
				{
					if (!Buildable || Buildable->GetClass() != Member->GetClass() || OriginalMembers.Contains(Buildable))
					{
						continue;
					}

					const float DistSq = FVector::DistSquared(Buildable->GetActorLocation(), ExpectedLocation);
					if (DistSq <= BestDistSq)
					{
						Found = Buildable;
						BestDistSq = DistSq;
					}
				}

				if (Found)
				{
					Copies.Emplace(Member, Found);
				}
			}
		}

		AFGBuildable* NewLeader = Copy;
		FVector BestLocation = Copy->GetActorLocation();
		for (const TPair<AFGBuildable*, AFGBuildable*>& Pair : Copies)
		{
			const FVector Location = Pair.Value->GetActorLocation();
			if (IsLowerLocation(Location, BestLocation))
			{
				NewLeader = Pair.Value;
				BestLocation = Location;
			}
		}

		const FBalancerProps LeaderProps = FindBalancerProps(NewLeader->GetClass());
		for (const TPair<AFGBuildable*, AFGBuildable*>& Pair : Copies)
		{
			const FBalancerProps MemberProps = FindBalancerProps(Pair.Key->GetClass());
			FScriptArrayHelper Modules(MemberProps.Modules, MemberProps.Modules->ContainerPtrToValuePtr<void>(Pair.Value));
			Modules.EmptyValues();
			MemberProps.Leader->SetObjectPropertyValue_InContainer(Pair.Value, NewLeader);
			AddModule(LeaderProps, NewLeader, Pair.Value);
			ApplyFilters(MemberProps, Pair.Key, Pair.Value);
			Pair.Value->ForceNetUpdate();
		}
	}

	void AssignSnappedConnection(AFGBuildablePassthrough* Hole, bool bBottom, UFGConnectionComponent* Connection)
	{
		if (!Hole || !Connection)
		{
			return;
		}

		UFGConnectionComponent* Current = bBottom
			? Hole->GetBottomSnappedConnection<UFGConnectionComponent>()
			: Hole->GetTopSnappedConnection<UFGConnectionComponent>();
		if (Current == Connection)
		{
			return;
		}

		if (bBottom)
		{
			Hole->SetBottomSnappedConnection(Connection);
		}
		else
		{
			Hole->SetTopSnappedConnection(Connection);
		}

		const FName PropertyName = bBottom ? TEXT("mBottomSnappedConnection") : TEXT("mTopSnappedConnection");
		if (FObjectPropertyBase* Property = CastField<FObjectPropertyBase>(AFGBuildablePassthrough::StaticClass()->FindPropertyByName(PropertyName)))
		{
			Property->SetObjectPropertyValue_InContainer(Hole, Connection);
		}

		Hole->ForceNetUpdate();
	}

	void RelinkPassthroughConnections(
		AFGBuildablePassthrough* OriginalHole,
		AFGBuildablePassthrough* NewHole,
		const TMap<AFGBuildable*, AFGBuildable*>& OldToNewBuildables)
	{
		UFGConnectionComponent* OriginalConnections[2] = {
			OriginalHole->GetBottomSnappedConnection<UFGConnectionComponent>(),
			OriginalHole->GetTopSnappedConnection<UFGConnectionComponent>(),
		};

		for (int32 Index = 0; Index < 2; ++Index)
		{
			UFGConnectionComponent* OriginalConnection = OriginalConnections[Index];
			if (!OriginalConnection)
			{
				continue;
			}

			AFGBuildable* OldOwner = Cast<AFGBuildable>(OriginalConnection->GetOwner());
			AFGBuildable* const* NewOwner = OldToNewBuildables.Find(OldOwner);
			if (!NewOwner || !*NewOwner)
			{
				continue;
			}

			UFGConnectionComponent* NewConnection = FindMatchingComponentByName(*NewOwner, OriginalConnection);
			AssignSnappedConnection(NewHole, Index == 0, NewConnection);
		}
	}

	void SetLiftSnappedPassthroughs(AFGBuildableConveyorLift* Lift, const TArray<AFGBuildablePassthrough*>& Passthroughs)
	{
		FArrayProperty* Property = CastField<FArrayProperty>(AFGBuildableConveyorLift::StaticClass()->FindPropertyByName(TEXT("mSnappedPassthroughs")));
		FObjectPropertyBase* Inner = Property ? CastField<FObjectPropertyBase>(Property->Inner) : nullptr;
		if (!Property || !Inner)
		{
			return;
		}

		FScriptArrayHelper Array(Property, Property->ContainerPtrToValuePtr<void>(Lift));
		Array.EmptyValues();
		for (AFGBuildablePassthrough* Passthrough : Passthroughs)
		{
			Inner->SetObjectPropertyValue(Array.GetRawPtr(Array.AddValue()), Passthrough);
		}

		// The replication notification would refresh the same instances again.
		UBHConnectorBuildableLibrary::RefreshBuildableInstances(Lift);
		Lift->ForceNetUpdate();
	}

	void ReconnectConveyorLiftPassthroughs(
		AFGBuildableConveyorLift* OriginalLift,
		AFGBuildableConveyorLift* NewLift,
		const TMap<AFGBuildable*, AFGBuildable*>& OldToNewBuildables)
	{
		const TArray<AFGBuildablePassthrough*> OriginalHoles = OriginalLift->GetSnappedPassthroughs();
		if (OriginalHoles.Num() == 0)
		{
			return;
		}

		TArray<AFGBuildablePassthrough*> NewHoles;
		NewHoles.SetNumZeroed(FMath::Max(OriginalHoles.Num(), 2));

		bool bMappedAny = false;
		for (int32 Index = 0; Index < OriginalHoles.Num(); ++Index)
		{
			AFGBuildablePassthrough* OriginalHole = OriginalHoles[Index];
			if (!OriginalHole)
			{
				continue;
			}

			AFGBuildable* const* MappedHole = OldToNewBuildables.Find(OriginalHole);
			if (!MappedHole)
			{
				continue;
			}

			AFGBuildablePassthrough* NewHole = Cast<AFGBuildablePassthrough>(*MappedHole);
			if (!NewHole)
			{
				continue;
			}

			NewHoles[Index] = NewHole;
			bMappedAny = true;
			RelinkPassthroughConnections(OriginalHole, NewHole, OldToNewBuildables);
		}

		if (!bMappedAny || NewLift->GetSnappedPassthroughs() == NewHoles)
		{
			return;
		}

		SetLiftSnappedPassthroughs(NewLift, NewHoles);
	}

	void ReconnectPipePassthroughs(
		AFGBuildablePipeBase* OriginalPipe,
		AFGBuildablePipeBase* NewPipe,
		const TMap<AFGBuildable*, AFGBuildable*>& OldToNewBuildables)
	{
		const TArray<AFGBuildablePassthrough*> OriginalHoles = OriginalPipe->GetSnappedPassthroughs();
		if (OriginalHoles.IsEmpty()) return;

		TArray<AFGBuildablePassthrough*> NewHoles;
		bool bMappedAny = false;
		for (AFGBuildablePassthrough* OriginalHole : OriginalHoles)
		{
			AFGBuildable* const* Mapped = OriginalHole ? OldToNewBuildables.Find(OriginalHole) : nullptr;
			AFGBuildablePassthrough* NewHole = Mapped ? Cast<AFGBuildablePassthrough>(*Mapped) : nullptr;
			NewHoles.Add(NewHole); // Preserve endpoint slots, including unselected/null holes.
			if (NewHole)
			{
				bMappedAny = true;
				RelinkPassthroughConnections(OriginalHole, NewHole, OldToNewBuildables);
			}
		}
		if (!bMappedAny || NewPipe->GetSnappedPassthroughs() == NewHoles) return;

		FArrayProperty* Property = CastField<FArrayProperty>(AFGBuildablePipeBase::StaticClass()->FindPropertyByName(TEXT("mSnappedPassthroughs")));
		FObjectPropertyBase* Inner = Property ? CastField<FObjectPropertyBase>(Property->Inner) : nullptr;
		if (!Property || !Inner) return;
		FScriptArrayHelper Array(Property, Property->ContainerPtrToValuePtr<void>(NewPipe));
		Array.EmptyValues();
		for (AFGBuildablePassthrough* Hole : NewHoles)
			Inner->SetObjectPropertyValue(Array.GetRawPtr(Array.AddValue()), Hole);
		NewPipe->ForceNetUpdate();
	}

	void ReconnectPassthroughSnaps(
		AFGBuildable* OriginalBuildable,
		const TMap<AFGBuildable*, AFGBuildable*>& OldToNewBuildables)
	{
		if (AFGBuildablePipeBase* OriginalPipe = Cast<AFGBuildablePipeBase>(OriginalBuildable))
		{
			AFGBuildable* const* Mapped = OldToNewBuildables.Find(OriginalPipe);
			if (AFGBuildablePipeBase* NewPipe = Mapped ? Cast<AFGBuildablePipeBase>(*Mapped) : nullptr)
				ReconnectPipePassthroughs(OriginalPipe, NewPipe, OldToNewBuildables);
			return;
		}
		if (AFGBuildableConveyorLift* OriginalLift = Cast<AFGBuildableConveyorLift>(OriginalBuildable))
		{
			AFGBuildable* const* MappedLift = OldToNewBuildables.Find(OriginalLift);
			if (AFGBuildableConveyorLift* NewLift = MappedLift ? Cast<AFGBuildableConveyorLift>(*MappedLift) : nullptr)
			{
				ReconnectConveyorLiftPassthroughs(OriginalLift, NewLift, OldToNewBuildables);
			}
			return;
		}

		AFGBuildablePassthrough* OriginalHole = Cast<AFGBuildablePassthrough>(OriginalBuildable);
		if (!OriginalHole)
		{
			return;
		}

		for (const TPair<AFGBuildable*, AFGBuildable*>& Pair : OldToNewBuildables)
		{
			AFGBuildablePipeBase* OriginalPipe = Cast<AFGBuildablePipeBase>(Pair.Key);
			AFGBuildablePipeBase* NewPipe = Cast<AFGBuildablePipeBase>(Pair.Value);
			if (OriginalPipe && NewPipe && OriginalPipe->GetSnappedPassthroughs().Contains(OriginalHole))
				ReconnectPipePassthroughs(OriginalPipe, NewPipe, OldToNewBuildables);
			AFGBuildableConveyorLift* OriginalLift = Cast<AFGBuildableConveyorLift>(Pair.Key);
			AFGBuildableConveyorLift* NewLift = Cast<AFGBuildableConveyorLift>(Pair.Value);
			if (!OriginalLift || !NewLift)
			{
				continue;
			}

			if (OriginalLift->GetSnappedPassthroughs().Contains(OriginalHole))
			{
				ReconnectConveyorLiftPassthroughs(OriginalLift, NewLift, OldToNewBuildables);
			}
		}
	}

	void CopySnapTransform(UFGConnectionComponent* OriginalSnap, UFGConnectionComponent* NewSnap)
	{
		if (!OriginalSnap || !NewSnap)
		{
			return;
		}

		NewSnap->SetRelativeTransform(OriginalSnap->GetRelativeTransform());
	}

	void CopyPoleHeight(AFGBuildable* OriginalBuildable, AFGBuildable* NewBuildable)
	{
		AFGBuildablePole* OriginalPole = Cast<AFGBuildablePole>(OriginalBuildable);
		AFGBuildablePole* NewPole = Cast<AFGBuildablePole>(NewBuildable);
		if (!OriginalPole || !NewPole)
		{
			return;
		}

		AFGBuildablePolePipe* OriginalPipePole = Cast<AFGBuildablePolePipe>(OriginalPole);
		AFGBuildablePolePipe* NewPipePole = Cast<AFGBuildablePolePipe>(NewPole);
		const float VerticalAngle = OriginalPipePole ? OriginalPipePole->mVerticalAngle : 0.f;
		const bool bAngleMatches = !OriginalPipePole || !NewPipePole || NewPipePole->mVerticalAngle == VerticalAngle;
		if (NewPole->mHeight == OriginalPole->mHeight && NewPole->mSelectedPoleVersion == OriginalPole->mSelectedPoleVersion && bAngleMatches)
		{
			return;
		}

		NewPole->SetPoleHeight(OriginalPole->mHeight);
		NewPole->mSelectedPoleVersion = OriginalPole->mSelectedPoleVersion;

		if (OriginalPipePole && NewPipePole)
		{
			NewPipePole->SetVerticalAngle(VerticalAngle);
			NewPipePole->mVerticalAngle = VerticalAngle;
		}

		CopySnapTransform(OriginalPole->mSnapOnly0, NewPole->mSnapOnly0);

		if (NewPole->HasActorBegunPlay())
		{
			UBHConnectorBuildableLibrary::RefreshBuildableInstances(NewPole);
			CopySnapTransform(OriginalPole->mSnapOnly0, NewPole->mSnapOnly0);
		}

		NewPole->ForceNetUpdate();
	}
}

AFGBuildable* UBHConnectorBuildableLibrary::SpawnConnectorBuildableCopy(
	UObject* WorldContextObject,
	AFGBuildable* BuildableToCopy,
	TSubclassOf<AFGBuildable> BuildableClass,
	const FTransform& Transform)
{
	if (!BuildableToCopy || !BuildableClass)
	{
		return nullptr;
	}

	auto lightweight = Cast< AFGBuildableFactoryBuildingLightweight>(BuildableToCopy);
	if (lightweight)
	{
		return BuildableToCopy;
	}

	// Wires and elevator assemblies are handled by their own copy passes.
	if (BuildableToCopy->IsA<AFGBuildableWire>() || BuildableToCopy->IsA<AFGBuildableElevator>()
		|| BuildableToCopy->IsA<AFGBuildableElevatorFloorStop>())
	{
		return nullptr;
	}

	AFGBuildableSubsystem* BuildableSubsystem = AFGBuildableSubsystem::Get(WorldContextObject);
	if (!BuildableSubsystem)
	{
		return nullptr;
	}

	AFGBuildable* NewBuildable = BuildableSubsystem->BeginSpawnBuildable(BuildableClass, Transform);
	if (!NewBuildable)
	{
		return nullptr;
	}

	TSubclassOf<UFGRecipe> BuiltWithRecipe = BuildableToCopy->GetBuiltWithRecipe();
	AFGRecipeManager* RecipeManager = AFGRecipeManager::Get(WorldContextObject);
	if (BuiltWithRecipe != nullptr && RecipeManager != nullptr)
	{
		if (!RecipeManager->IsRecipeAvailable(BuiltWithRecipe))
		{
			FString RecipeName = BuiltWithRecipe->GetName();
			RecipeName.RemoveFromEnd(TEXT("_C"));
			if (RecipeName.EndsWith(TEXT("Lift")))
			{
				RecipeName.RemoveFromEnd(TEXT("Lift"));
				FString BaseRecipePath = TEXT("/Game/FactoryGame/Recipes/Buildings/") + RecipeName + TEXT(".") + RecipeName + TEXT("_C");
				TSubclassOf<UFGRecipe> BaseRecipe = LoadClass<UFGRecipe>(nullptr, *BaseRecipePath);
				if (BaseRecipe != nullptr)
				{
					if (RecipeManager->IsRecipeAvailable(BaseRecipe))
					{
						BuiltWithRecipe = BaseRecipe;
					}
				}
			}
		}
	}
	NewBuildable->SetBuiltWithRecipe(BuiltWithRecipe);

	// Belts/pipes/hypertube/rail: copy the spline data before FinishSpawning (BeginPlay flushes it into
	// the spline component and it must not be touched afterwards - see FGSplineBuildableInterface.h).
	IFGSplineBuildableInterface* SourceSpline = Cast<IFGSplineBuildableInterface>(BuildableToCopy);
	IFGSplineBuildableInterface* NewSpline = Cast<IFGSplineBuildableInterface>(NewBuildable);
	if (SourceSpline && NewSpline)
	{
		if (TArray<FSplinePointData>* MutableSplineData = NewSpline->GetMutableSplinePointData())
		{
			*MutableSplineData = SourceSpline->GetSplinePointData();
		}
	}

	if (AFGBuildableConveyorAttachment* OriginalAttachment = Cast<AFGBuildableConveyorAttachment>(BuildableToCopy))
	{
		if (AFGBuildableConveyorAttachment* NewAttachment = Cast<AFGBuildableConveyorAttachment>(NewBuildable))
		{
			CopySavedConnectionDirections(OriginalAttachment, NewAttachment);
		}
	}

	if (AFGBuildableConveyorLift* LiftToCopy = Cast<AFGBuildableConveyorLift>(BuildableToCopy))
	{
		if (AFGBuildableConveyorLift* NewLift = Cast<AFGBuildableConveyorLift>(NewBuildable))
		{
			static const TCHAR* LiftPropertyNames[] =
			{
				TEXT("mTopTransform"),
				TEXT("mIsReversed"),
				TEXT("mIsBeltUsingInputRotation"),
				TEXT("mInputMeshDisplayMode"),
				TEXT("mOutputMeshDisplayMode"),
			};

			for (const TCHAR* PropertyName : LiftPropertyNames)
			{
				if (const FProperty* Property = AFGBuildableConveyorLift::StaticClass()->FindPropertyByName(PropertyName))
				{
					Property->CopyCompleteValue_InContainer(NewLift, LiftToCopy);
				}
			}
		}
	}

	if (AFGBuildablePassthroughBase* OriginalPassthrough = Cast<AFGBuildablePassthroughBase>(BuildableToCopy))
	{
		if (AFGBuildablePassthroughBase* NewPassthrough = Cast<AFGBuildablePassthroughBase>(NewBuildable))
		{
			NewPassthrough->SetSnappedBuildingThickness_BeforeBeginPlay(OriginalPassthrough->GetSnappedBuildingThickness());
		}
	}

	if (AFGBuildableFloodlight* OriginalFloodlight = Cast<AFGBuildableFloodlight>(BuildableToCopy))
	{
		if (AFGBuildableFloodlight* NewFloodlight = Cast<AFGBuildableFloodlight>(NewBuildable))
		{
			if (const FIntProperty* FixtureAngle = FindFProperty<FIntProperty>(AFGBuildableFloodlight::StaticClass(), TEXT("mFixtureAngle")))
			{
				NewFloodlight->SetFixtureAngle(FixtureAngle->GetPropertyValue_InContainer(OriginalFloodlight));
			}
		}
	}

	NewBuildable->FinishSpawning(Transform);

	// This is the same hook the blueprint subsystem calls after loading a saved blueprint - it
	// cleans up any stale connection references left over from spawning/serialization. It does
	// NOT create new connections; that happens separately in ReconnectSpawnedBuildable once all
	// buildables in the selection have been duplicated.
	if (NewBuildable->IsA<AFGBuildableConveyorLift>())
	{
		// FinishSpawning already ran the lift's connection setup through BeginPlay.
		NewBuildable->AFGBuildable::PostSerializedFromBlueprint(/*isBlueprintWorld=*/true);
	}
	else if (!NewBuildable->IsA<AFGBuildableRailroadTrack>())
	{
		NewBuildable->PostSerializedFromBlueprint(/*isBlueprintWorld=*/true);
	}

	UntrackTemporaryActor(NewBuildable);

	return NewBuildable;
}

void UBHConnectorBuildableLibrary::CopySelectedElevators(
	UObject* WorldContextObject,
	const TArray<AFGBuildable*>& SelectedBuildables,
	TArray<AFGBuildable*>& NewBuildables,
	TMap<AFGBuildable*, AFGBuildable*>& OldToNewBuildables,
	int32& NumIgnored)
{
	static const FFloatProperty* ShaftHeightProperty = FindFProperty<FFloatProperty>(
		AFGBuildableElevator::StaticClass(), TEXT("mHeight"));
	static const FArrayProperty* FloorStopsProperty = FindFProperty<FArrayProperty>(
		AFGBuildableElevator::StaticClass(), TEXT("mFloorStopInfos"));
	static const FObjectPropertyBase* ShaftPowerProperty = FindFProperty<FObjectPropertyBase>(
		AFGBuildableElevator::StaticClass(), TEXT("mPowerConnectionComponent"));
	static const FObjectPropertyBase* StopElevatorProperty = FindFProperty<FObjectPropertyBase>(
		AFGBuildableElevatorFloorStop::StaticClass(), TEXT("mElevator"));
	AFGBuildableSubsystem* BuildableSubsystem = AFGBuildableSubsystem::Get(WorldContextObject);

	for (AFGBuildable* Selected : SelectedBuildables)
	{
		AFGBuildableElevator* Original = Cast<AFGBuildableElevator>(Selected);
		if (!IsValid(Original) || OldToNewBuildables.Contains(Original))
		{
			continue;
		}

		TArray<FElevatorFloorStopInfo> Stops;
		Original->GetFloorStopInfos(Stops);
		if (!BuildableSubsystem || !ShaftHeightProperty || !FloorStopsProperty || !ShaftPowerProperty || !StopElevatorProperty
			|| Stops.Num() < 2 || Stops.ContainsByPredicate(
			[](const FElevatorFloorStopInfo& Stop) { return !IsValid(Stop.FloorStop.Get()); }))
		{
			++NumIgnored;
			continue;
		}

		const FTransform ShaftTransform = Original->GetActorTransform();
		AFGBuildableElevator* Shaft = Cast<AFGBuildableElevator>(
			BuildableSubsystem->BeginSpawnBuildable(Original->GetClass(), ShaftTransform));
		if (!Shaft)
		{
			++NumIgnored;
			continue;
		}

		TArray<AFGBuildableElevatorFloorStop*> NewStops;
		for (const FElevatorFloorStopInfo& Stop : Stops)
		{
			auto* Copy = Cast<AFGBuildableElevatorFloorStop>(BuildableSubsystem->BeginSpawnBuildable(
				Stop.FloorStop->GetClass(), Stop.FloorStop->GetActorTransform()));
			if (!Copy)
			{
				break;
			}
			NewStops.Add(Copy);
		}

		if (NewStops.Num() != Stops.Num())
		{
			DestroyElevatorCopies(Shaft, NewStops);
			++NumIgnored;
			continue;
		}

		ShaftHeightProperty->SetPropertyValue_InContainer(Shaft, Original->GetElevatorHeight());
		Shaft->SetBuiltWithRecipe(Original->GetBuiltWithRecipe());
		Shaft->GetCustomizationData_Native() = Original->GetCustomizationData_Native();
		Shaft->SetSongID(Original->GetSongID());

		// Start the temporary shaft with no stops so its BeginPlay does not link power.
		auto& CopiedFloorInfos = *FloorStopsProperty->ContainerPtrToValuePtr<TArray<FElevatorFloorStopInfo>>(Shaft);
		CopiedFloorInfos.Reset();
		Shaft->FinishSpawning(ShaftTransform);
		if (!IsValid(Shaft))
		{
			DestroyElevatorCopies(Shaft, NewStops);
			++NumIgnored;
			continue;
		}
		UntrackTemporaryActor(Shaft);
		if (AFGElevatorCabin* Cabin = Shaft->GetElevatorCabin(); IsValid(Cabin) && Cabin->GetOwningElevator() == Shaft)
		{
			UntrackTemporaryActor(Cabin);
		}
		auto* ShaftPower = Cast<UFGPowerConnectionComponent>(ShaftPowerProperty->GetObjectPropertyValue_InContainer(Shaft));

		for (int32 Index = 0; Index < Stops.Num(); ++Index)
		{
			AFGBuildableElevatorFloorStop* OriginalStop = Stops[Index].FloorStop;
			AFGBuildableElevatorFloorStop* Copy = NewStops[Index];
			Copy->SetBuiltWithRecipe(OriginalStop->GetBuiltWithRecipe());
			Copy->GetCustomizationData_Native() = OriginalStop->GetCustomizationData_Native();
			// An orphaned floor stop destroys itself during BeginPlay.
			StopElevatorProperty->SetObjectPropertyValue_InContainer(Copy, Shaft);
			Copy->FinishSpawning(OriginalStop->GetActorTransform());
			UntrackTemporaryActor(Copy);
		}

		if (!ConnectCopiedFloorStopPower(Shaft, ShaftPower, NewStops))
		{
			DestroyElevatorCopies(Shaft, NewStops);
			++NumIgnored;
			continue;
		}

		for (int32 Index = 0; Index < Stops.Num(); ++Index)
		{
			FElevatorFloorStopInfo& Info = Stops[Index];
			AFGBuildableElevatorFloorStop* Copy = NewStops[Index];
			NewBuildables.Add(Copy);
			OldToNewBuildables.Add(Info.FloorStop.Get(), Copy);
			Info.FloorStop = Copy;
			Info.CachedIconTexture = nullptr;
		}
		CopiedFloorInfos = MoveTemp(Stops);
		NewBuildables.Add(Shaft);
		OldToNewBuildables.Add(Original, Shaft);
	}

	for (AFGBuildable* Selected : SelectedBuildables)
	{
		if (IsValid(Selected) && Selected->IsA<AFGBuildableElevatorFloorStop>()
			&& !OldToNewBuildables.Contains(Selected))
		{
			++NumIgnored;
		}
	}
}

AFGBuildableWire* UBHConnectorBuildableLibrary::DuplicateWireBetweenNewBuildables(
	UObject* WorldContextObject,
	AFGBuildableWire* WireToCopy,
	AFGBuildable* NewFirstBuildable,
	AFGBuildable* NewSecondBuildable)
{
	if (!WireToCopy || !NewFirstBuildable || !NewSecondBuildable)
	{
		return nullptr;
	}

	UFGCircuitConnectionComponent* OriginalConnection0 = WireToCopy->GetConnection(0);
	UFGCircuitConnectionComponent* OriginalConnection1 = WireToCopy->GetConnection(1);
	if (!OriginalConnection0 || !OriginalConnection1)
	{
		return nullptr;
	}

	UFGCircuitConnectionComponent* NewConnection0 = FindMatchingCircuitConnection(NewFirstBuildable, OriginalConnection0);
	UFGCircuitConnectionComponent* NewConnection1 = FindMatchingCircuitConnection(NewSecondBuildable, OriginalConnection1);
	if (!NewConnection0 || !NewConnection1)
	{
		return nullptr;
	}

	AFGBuildableSubsystem* BuildableSubsystem = AFGBuildableSubsystem::Get(WorldContextObject);
	if (!BuildableSubsystem)
	{
		return nullptr;
	}

	AFGBuildable* NewWireBuildable = BuildableSubsystem->BeginSpawnBuildable(WireToCopy->GetClass(), WireToCopy->GetActorTransform());
	AFGBuildableWire* NewWire = Cast<AFGBuildableWire>(NewWireBuildable);
	if (!NewWire)
	{
		return nullptr;
	}

	if (!NewWire->Connect(NewConnection0, NewConnection1))
	{
		NewWire->Destroy();
		return nullptr;
	}

	NewWire->FinishSpawning(WireToCopy->GetActorTransform());

	return NewWire;
}

void UBHConnectorBuildableLibrary::RefreshBuildableInstances(AFGBuildable* Buildable)
{
	if (!Buildable)
	{
		return;
	}

	Buildable->Internal_CallRemoveInstances();
	Buildable->CallSetupInstances(false);
}

void UBHConnectorBuildableLibrary::CopyBuildableSettings(AFGBuildable* OriginalBuildable, AFGBuildable* NewBuildable)
{
	if (!OriginalBuildable || !NewBuildable)
	{
		return;
	}

	CopySplitterSortRules(OriginalBuildable, NewBuildable);
	CopyLoadBalancerSettings(OriginalBuildable, NewBuildable);
	CopyPoleHeight(OriginalBuildable, NewBuildable);
}

void UBHConnectorBuildableLibrary::SetPotential(AFGBuildableFactory* building, float newPotential)
{
	building->SetPendingPotential(newPotential);
}

void UBHConnectorBuildableLibrary::AllowLiftAttachmentsInBlueprints(UObject* WorldContextObject)
{
	AFGBlueprintSubsystem* BlueprintSubsystem = AFGBlueprintSubsystem::GetBlueprintSubsystem(WorldContextObject);
	if (BlueprintSubsystem == nullptr)
	{
		return;
	}

	TArray<FString> LiftAttachmentPaths;
	LiftAttachmentPaths.Add(TEXT("/Game/FactoryGame/Buildable/Factory/CA_MergerLift/Build_ConveyorAttachmentMergerLift.Build_ConveyorAttachmentMergerLift_C"));
	LiftAttachmentPaths.Add(TEXT("/Game/FactoryGame/Buildable/Factory/CA_MergerLiftPriority/Build_ConveyorAttachmentMergerPriorityLift.Build_ConveyorAttachmentMergerPriorityLift_C"));
	LiftAttachmentPaths.Add(TEXT("/Game/FactoryGame/Buildable/Factory/CA_SplitterLift/Build_ConveyorAttachmentSplitterLift.Build_ConveyorAttachmentSplitterLift_C"));
	LiftAttachmentPaths.Add(TEXT("/Game/FactoryGame/Buildable/Factory/CA_SplitterLiftProgrammable/Build_ConveyorAttachmentSplitterProgrammableLift.Build_ConveyorAttachmentSplitterProgrammableLift_C"));
	LiftAttachmentPaths.Add(TEXT("/Game/FactoryGame/Buildable/Factory/CA_SplitterLiftSmart/Build_ConveyorAttachmentSplitterSmartLift.Build_ConveyorAttachmentSplitterSmartLift_C"));

	for (int32 i = 0; i < LiftAttachmentPaths.Num(); i++)
	{
		TSubclassOf<AFGBuildable> LiftAttachmentClass = LoadClass<AFGBuildable>(nullptr, *LiftAttachmentPaths[i]);
		if (LiftAttachmentClass != nullptr)
		{
			BlueprintSubsystem->mIgnoreRecipeRequirements.AddUnique(LiftAttachmentClass);
		}
	}
}

bool UBHConnectorBuildableLibrary::TryWriteBlueprint(AFGBlueprintSubsystem* BlueprintSubsystem,
	const FBlueprintRecord& Record, const FTransform& BlueprintOrigin, const TArray<AFGBuildable*>& Buildables,
	FIntVector Dimensions, bool bOverwriteConfirmed)
{
	if (!BlueprintSubsystem)
	{
		return false;
	}

	UFGBlueprintDescriptor* Existing = BlueprintSubsystem->GetBlueprintDescriptorByNameString(Record.BlueprintName);
	if ((Existing != nullptr) != bOverwriteConfirmed)
	{
		return false;
	}

	FBlueprintRecord SaveRecord = Existing ? FBlueprintRecord{} : Record;
	if (Existing)
	{
		// Use the stored name and metadata, including the original filename casing.
		BlueprintSubsystem->GetBlueprintRecordForDescriptor(Existing, SaveRecord);
		if (!SaveRecord.IsValid())
		{
			return false;
		}
	}
	BlueprintSubsystem->WriteBlueprintToArchive(SaveRecord, BlueprintOrigin, Buildables, Dimensions);
	return true;
}

void UBHConnectorBuildableLibrary::ReconnectSpawnedBuildable(
	AFGBuildable* OriginalBuildable,
	AFGBuildable* NewBuildable,
	TMap<AFGBuildable*, AFGBuildable*>& OldToNewBuildables)
{
	if (!OriginalBuildable || !NewBuildable)
	{
		return;
	}

	CopyPoleHeight(OriginalBuildable, NewBuildable);

	OldToNewBuildables.Add(OriginalBuildable, NewBuildable);

	// Belts (factory connections). Checking every connector - not just ones pointing at
	// already-processed neighbors - means each real connection gets made exactly once,
	// whichever of its two buildables happens to be duplicated second.
	TArray<UFGFactoryConnectionComponent*> FactoryConnections;
	OriginalBuildable->GetComponents<UFGFactoryConnectionComponent>(FactoryConnections);
	for (UFGFactoryConnectionComponent* OriginalConnection : FactoryConnections)
	{
		if (!OriginalConnection->IsConnected())
		{
			continue;
		}

		UFGFactoryConnectionComponent* OriginalNeighborConnection = OriginalConnection->GetConnection();
		AFGBuildable* OldNeighbor = Cast<AFGBuildable>(OriginalNeighborConnection->GetOwner());
		AFGBuildable** NewNeighbor = OldToNewBuildables.Find(OldNeighbor);
		if (!NewNeighbor)
		{
			continue;
		}

		UFGFactoryConnectionComponent* NewConnection = FindMatchingComponentByName(NewBuildable, OriginalConnection);
		UFGFactoryConnectionComponent* NewNeighborConnection = FindMatchingComponentByName(*NewNeighbor, OriginalNeighborConnection);
		if (NewConnection && NewNeighborConnection && !NewConnection->IsConnected() && !NewNeighborConnection->IsConnected())
		{
			NewConnection->SetConnection(NewNeighborConnection);
		}
	}

	// Pipes and hypertubes (both derive from UFGPipeConnectionComponentBase).
	TArray<UFGPipeConnectionComponentBase*> PipeConnections;
	OriginalBuildable->GetComponents<UFGPipeConnectionComponentBase>(PipeConnections);
	for (UFGPipeConnectionComponentBase* OriginalConnection : PipeConnections)
	{
		if (!OriginalConnection->IsConnected())
		{
			continue;
		}

		UFGPipeConnectionComponentBase* OriginalNeighborConnection = OriginalConnection->GetConnection();
		AFGBuildable* OldNeighbor = Cast<AFGBuildable>(OriginalNeighborConnection->GetOwner());
		AFGBuildable** NewNeighbor = OldToNewBuildables.Find(OldNeighbor);
		if (!NewNeighbor)
		{
			continue;
		}

		UFGPipeConnectionComponentBase* NewConnection = FindMatchingComponentByName(NewBuildable, OriginalConnection);
		UFGPipeConnectionComponentBase* NewNeighborConnection = FindMatchingComponentByName(*NewNeighbor, OriginalNeighborConnection);
		if (NewConnection && NewNeighborConnection && !NewConnection->IsConnected() && !NewNeighborConnection->IsConnected())
		{
			NewConnection->SetConnection(NewNeighborConnection);
		}
	}

	// Rail. Track connections can hold more than one link (switches), so walk all of them.
	TArray<UFGRailroadTrackConnectionComponent*> RailConnections;
	OriginalBuildable->GetComponents<UFGRailroadTrackConnectionComponent>(RailConnections);
	for (UFGRailroadTrackConnectionComponent* OriginalConnection : RailConnections)
	{
		for (UFGRailroadTrackConnectionComponent* OriginalNeighborConnection : OriginalConnection->GetConnections())
		{
			if (!OriginalNeighborConnection)
			{
				continue;
			}

			AFGBuildable* OldNeighbor = Cast<AFGBuildable>(OriginalNeighborConnection->GetOwner());
			AFGBuildable** NewNeighbor = OldToNewBuildables.Find(OldNeighbor);
			if (!NewNeighbor)
			{
				continue;
			}

			UFGRailroadTrackConnectionComponent* NewConnection = FindMatchingComponentByName(NewBuildable, OriginalConnection);
			UFGRailroadTrackConnectionComponent* NewNeighborConnection = FindMatchingComponentByName(*NewNeighbor, OriginalNeighborConnection);
			if (NewConnection && NewNeighborConnection && !NewConnection->GetConnections().Contains(NewNeighborConnection))
			{
				NewConnection->AddConnection(NewNeighborConnection);
			}
		}
	}

	ReconnectPassthroughSnaps(OriginalBuildable, OldToNewBuildables);
}

namespace
{
	struct FFirstDismantleHighlight
	{
		TWeakObjectPtr<AActor> Actor;
		bool bSeenInSelection = false;
	};

	TMap<TWeakObjectPtr<UFGBuildGunStateDismantle>, FFirstDismantleHighlight> GFirstDismantleHighlight;

	bool IsInDismantleSelection(const UFGBuildGunStateDismantle* State, AActor* Actor)
	{
		return State && Actor && (State->GetPendingDismantleActors().Contains(Actor) || State->GetSelectedActor() == Actor);
	}

	void ForgetFirstDismantleHighlight(UFGBuildGunStateDismantle* State)
	{
		if (State)
		{
			GFirstDismantleHighlight.Remove(State);
		}
	}

	void RememberFirstDismantleHighlight(UFGBuildGunStateDismantle* State, AActor* Actor)
	{
		if (!State || !Actor)
		{
			return;
		}

		FFirstDismantleHighlight& First = GFirstDismantleHighlight.FindOrAdd(State);
		if (First.Actor.IsValid())
		{
			return;
		}

		First.Actor = Actor;
		First.bSeenInSelection = IsInDismantleSelection(State, Actor);
	}

	void UpdateFirstDismantleHighlight(UFGBuildGunStateDismantle* State)
	{
		if (!State)
		{
			return;
		}

		if (State->GetNumPendingDismantleActors(false) == 0 && State->GetSelectedActor() == nullptr)
		{
			ForgetFirstDismantleHighlight(State);
			return;
		}

		FFirstDismantleHighlight* First = GFirstDismantleHighlight.Find(State);
		AActor* Actor = First ? First->Actor.Get() : nullptr;
		if (!Actor)
		{
			return;
		}

		if (IsInDismantleSelection(State, Actor))
		{
			First->bSeenInSelection = true;
		}
		else if (First->bSeenInSelection)
		{
			ForgetFirstDismantleHighlight(State);
		}
	}
}

AActor* UBHConnectorBuildableLibrary::GetFirstHighlightedDismantleActor(UFGBuildGunStateDismantle* DismantleState)
{
	if (!DismantleState)
	{
		return nullptr;
	}

	if (const FFirstDismantleHighlight* First = GFirstDismantleHighlight.Find(DismantleState))
	{
		if (AActor* Actor = First->Actor.Get())
		{
			if (!First->bSeenInSelection || IsInDismantleSelection(DismantleState, Actor))
			{
				return Actor;
			}
		}
	}

	if (DismantleState->mPendingDismantleActors.Num() > 0)
	{
		return DismantleState->mPendingDismantleActors[0];
	}

	return DismantleState->mCurrentlySelectedActor;
}

void UBHConnectorBuildableLibrary::InstallDismantleHighlightTracking()
{
#if !WITH_EDITOR
	static bool bInstalled = false;
	if (bInstalled)
	{
		return;
	}
	bInstalled = true;

	SUBSCRIBE_METHOD(UFGBuildGunStateDismantle::SetAimedAtActor, [](auto& Scope, UFGBuildGunStateDismantle* Self, AActor* Selected)
	{
		(void)Scope;
		if (!Self || !Selected || !Self->mIsMultiSelectActive)
		{
			return;
		}

		RememberFirstDismantleHighlight(Self, Selected);
	});

	SUBSCRIBE_METHOD_AFTER(UFGBuildGunStateDismantle::AddPendingDismantleActor, [](UFGBuildGunStateDismantle* Self, AActor* Selected)
	{
		if (Self && Selected && !GFirstDismantleHighlight.Contains(Self))
		{
			RememberFirstDismantleHighlight(Self, Selected);
		}
		UpdateFirstDismantleHighlight(Self);
	});

	SUBSCRIBE_METHOD_AFTER(UFGBuildGunStateDismantle::ClearPendingSelectedActors, [](UFGBuildGunStateDismantle* Self)
	{
		ForgetFirstDismantleHighlight(Self);
	});

	UFGBuildGunStateDismantle* DismantleCDO = GetMutableDefault<UFGBuildGunStateDismantle>();
	SUBSCRIBE_METHOD_VIRTUAL_AFTER(UFGBuildGunStateDismantle::BeginState_Implementation, DismantleCDO, [](UFGBuildGunStateDismantle* Self)
	{
		ForgetFirstDismantleHighlight(Self);
	});
	SUBSCRIBE_METHOD_VIRTUAL_AFTER(UFGBuildGunStateDismantle::EndState_Implementation, DismantleCDO, [](UFGBuildGunStateDismantle* Self)
	{
		ForgetFirstDismantleHighlight(Self);
	});
#endif
}
