// Copyright ALIS. All Rights Reserved.
// License terms: see repository root LICENSE.

#include "OnlinePawnSync.h"

#include "Components/ActorComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Interfaces/IInventoryCommands.h"
#include "Interfaces/IInventoryReadOnly.h"
#include "Interfaces/IVitalsReadOnly.h"
#include "Misc/ScopeExit.h"
#include "ProjectGameplayTags.h"
#include "ProjectOnlinePlayModule.h"
#include "ProjectServiceLocator.h"
#include "Services/IAttributeEffectService.h"
#include "WorldPartition/WorldPartition.h"
#include "WorldPartition/WorldPartitionSubsystem.h"

namespace
{
const FPrimaryAssetType ItemType(TEXT("ObjectDefinition"));
/** Smaller rises are natural recovery, not a healing item. */
constexpr double HealJump = 5.0;

template <typename InterfaceType, typename InterfaceClass>
InterfaceType* FindComponentInterface(const APawn* Pawn)
{
	if (Pawn)
	{
		for (UActorComponent* Component : Pawn->GetComponents())
		{
			if (Component && Component->GetClass()->ImplementsInterface(InterfaceClass::StaticClass()))
			{
				return Cast<InterfaceType>(Component);
			}
		}
	}
	return nullptr;
}
}

IVitalsReadOnly* FOnlinePawnSync::FindVitals() const
{
	return FindComponentInterface<IVitalsReadOnly, UVitalsReadOnly>(FollowedPawn.Get());
}

IInventoryReadOnly* FOnlinePawnSync::FindInventory() const
{
	return FindComponentInterface<IInventoryReadOnly, UInventoryReadOnly>(FollowedPawn.Get());
}

IInventoryCommands* FOnlinePawnSync::FindInventoryCommands() const
{
	return FindComponentInterface<IInventoryCommands, UInventoryCommands>(FollowedPawn.Get());
}

bool FOnlinePawnSync::Follow(APawn* Pawn)
{
	if (FollowedPawn.Get() == Pawn && Pawn)
	{
		return false;
	}
	Release();
	FollowedPawn = Pawn;
	double Max = 0.0;
	if (!ReadHealth(KnownHealth, Max))
	{
		// Features attach after possession. Try again on the next update.
		FollowedPawn.Reset();
		return false;
	}
	KnownItems = ReadItems();
	return true;
}

void FOnlinePawnSync::Release()
{
	HoldInput(false);
	LimitFlightSpeed(0.0);
	FollowedPawn.Reset();
	KnownItems.Reset();
	PendingDamage = 0.0;
	bHealed = false;
}

// Health

bool FOnlinePawnSync::ReadHealth(double& OutHealth, double& OutMax) const
{
	FVitalsReadOnlySnapshot Snapshot;
	const IVitalsReadOnly* Vitals = FindVitals();
	if (!Vitals || !Vitals->GetVitalsSnapshot(Snapshot) || Snapshot.MaxCondition <= 0.0f)
	{
		return false;
	}
	OutHealth = Snapshot.Condition;
	OutMax = Snapshot.MaxCondition;
	return true;
}

double FOnlinePawnSync::TakeLocalDamage()
{
	double Health = 0.0;
	double Max = 0.0;
	if (!ReadHealth(Health, Max))
	{
		return 0.0;
	}
	if (Health < KnownHealth)
	{
		PendingDamage += (KnownHealth - Health) * ServerMaxHealth / Max;
	}
	bHealed = Health > KnownHealth + HealJump;
	KnownHealth = Health;

	// Slow drains are gathered so they do not cost a message each time.
	if (PendingDamage < 0.5)
	{
		return 0.0;
	}
	const double Damage = PendingDamage;
	PendingDamage = 0.0;
	return Damage;
}

void FOnlinePawnSync::ApplyHealth(double Health, double MaxHealth)
{
	ServerMaxHealth = FMath::Max(1.0, MaxHealth);
	double Current = 0.0;
	double Max = 0.0;
	const TSharedPtr<IAttributeEffectService> Effects = FProjectServiceLocator::Resolve<IAttributeEffectService>();
	if (!Effects || !ReadHealth(Current, Max))
	{
		return;
	}
	// The server handles death. A local zero would run the offline death rules.
	const double Target = FMath::Clamp(Health / ServerMaxHealth * Max, 1.0, Max);
	if (!FMath::IsNearlyEqual(Target, Current, 0.05))
	{
		TMap<FGameplayTag, float> Magnitudes;
		Magnitudes.Add(ProjectTags::SetByCaller_Condition.GetTag(), static_cast<float>(Target - Current));
		Effects->ApplyMagnitudes(FollowedPawn.Get(), Magnitudes);
	}
	ReadHealth(KnownHealth, Max);
}

void FOnlinePawnSync::RestoreVitals()
{
	FVitalsReadOnlySnapshot Vitals;
	const IVitalsReadOnly* Source = FindVitals();
	const TSharedPtr<IAttributeEffectService> Effects = FProjectServiceLocator::Resolve<IAttributeEffectService>();
	if (!Source || !Effects || !Source->GetVitalsSnapshot(Vitals))
	{
		return;
	}
	TMap<FGameplayTag, float> Magnitudes;
	Magnitudes.Add(ProjectTags::SetByCaller_Calories.GetTag(), Vitals.MaxCalories - Vitals.Calories);
	Magnitudes.Add(ProjectTags::SetByCaller_Hydration.GetTag(), Vitals.MaxHydration - Vitals.Hydration);
	Magnitudes.Add(ProjectTags::SetByCaller_Fatigue.GetTag(), -Vitals.Fatigue);
	// Ailments are clamped at zero by their attribute set.
	Magnitudes.Add(ProjectTags::SetByCaller_Bleeding.GetTag(), -1000.0f);
	Magnitudes.Add(ProjectTags::SetByCaller_Poisoned.GetTag(), -1000.0f);
	Magnitudes.Add(ProjectTags::SetByCaller_Radiation.GetTag(), -1000.0f);
	Effects->ApplyMagnitudes(FollowedPawn.Get(), Magnitudes);
}

// Items

TMap<FString, int32> FOnlinePawnSync::ReadItems() const
{
	TMap<FString, int32> Items;
	if (const IInventoryReadOnly* Inventory = FindInventory())
	{
		TArray<FInventoryEntryView> Entries;
		Inventory->GetEntriesView(Entries);
		for (const FInventoryEntryView& Entry : Entries)
		{
			const FString Name = Entry.ItemId.PrimaryAssetName.ToString();
			if (Entry.Quantity > 0 && Catalog.Contains(Name))
			{
				Items.FindOrAdd(Name) += Entry.Quantity;
			}
		}
	}
	return Items;
}

FOnlineItemChanges FOnlinePawnSync::TakeItemChanges()
{
	FOnlineItemChanges Changes;
	TMap<FString, int32> Items = ReadItems();
	for (const FString& Name : Catalog)
	{
		const int32 Difference = Items.FindRef(Name) - KnownItems.FindRef(Name);
		if (Difference > 0)
		{
			Changes.Gained.Add(Name, Difference);
		}
		else if (Difference < 0)
		{
			Changes.Lost.Add(Name, -Difference);
		}
	}
	Changes.bUsed = bHealed;
	KnownItems = MoveTemp(Items);
	return Changes;
}

void FOnlinePawnSync::ApplyItems(const TMap<FString, int32>& ServerItems)
{
	const IInventoryReadOnly* Inventory = FindInventory();
	IInventoryCommands* Commands = FindInventoryCommands();
	if (!Inventory || !Commands)
	{
		return;
	}
	const TMap<FString, int32> Current = ReadItems();
	TArray<FInventoryEntryView> Entries;
	Inventory->GetEntriesView(Entries);
	for (const FString& Name : Catalog)
	{
		int32 Difference = ServerItems.FindRef(Name) - Current.FindRef(Name);
		if (Difference > 0)
		{
			Commands->RequestAddItem(FPrimaryAssetId(ItemType, FName(*Name)), Difference);
			continue;
		}
		for (const FInventoryEntryView& Entry : Entries)
		{
			if (Difference >= 0)
			{
				break;
			}
			if (Entry.ItemId.PrimaryAssetName.ToString() == Name)
			{
				const int32 Quantity = FMath::Min(Entry.Quantity, -Difference);
				Commands->RequestRemoveItem(Entry.InstanceId, Quantity);
				Difference += Quantity;
			}
		}
	}
	// Items that did not fit stay on the server. Comparing with what really
	// arrived keeps them from being reported as thrown away.
	KnownItems = ReadItems();
}

FString FOnlinePawnSync::GetHeldItem() const
{
	if (const IInventoryReadOnly* Inventory = FindInventory())
	{
		TArray<FInventoryEntryView> Entries;
		Inventory->GetEntriesView(Entries);
		for (const FInventoryEntryView& Entry : Entries)
		{
			if (Entry.EquippedSlot.IsValid()
				&& Entry.EquippedSlot.ToString() == TEXT("Item.EquipmentSlot.MainHand"))
			{
				return Entry.ItemId.PrimaryAssetName.ToString();
			}
		}
	}
	return FString();
}

// Movement

void FOnlinePawnSync::Place(FVector Location, float Yaw, bool bFindGround)
{
	APawn* Pawn = FollowedPawn.Get();
	UWorld* World = Pawn ? Pawn->GetWorld() : nullptr;
	if (!World)
	{
		return;
	}

	const UWorldPartition* Partition = World->GetWorldPartition();
	if (Partition && Partition->IsStreamingEnabled())
	{
		struct FArrivalSource final : IWorldPartitionStreamingSourceProvider
		{
			FVector Location;
			virtual bool GetStreamingSource(FWorldPartitionStreamingSource& Source) const override
			{
				Source.Name = TEXT("ProjectOnlineArrival");
				Source.Location = Location;
				auto& Shape = Source.Shapes.AddDefaulted_GetRef();
				Shape.bUseGridLoadingRange = false;
				Shape.Radius = 100;
				return true;
			}
		} Arrival;
		Arrival.Location = Location;
		auto* Streaming = World->GetSubsystem<UWorldPartitionSubsystem>();
		if (Streaming && !Streaming->IsStreamingCompleted(&Arrival))
		{
			Streaming->RegisterStreamingSourceProvider(&Arrival);
			ON_SCOPE_EXIT { Streaming->UnregisterStreamingSourceProvider(&Arrival); };
			World->BlockTillLevelStreamingCompleted();
		}
	}

	if (bFindGround)
	{
		FCollisionQueryParams Query(SCENE_QUERY_STAT(OnlineArrival), false, Pawn);
		FHitResult Hit;
		// Near the given height first, so an arrival indoors stays on its floor.
		const FVector Up = FVector::UpVector;
		const bool bFound =
			World->LineTraceSingleByChannel(Hit, Location + Up * 300.0, Location - Up * 300.0, ECC_Visibility, Query)
			|| World->LineTraceSingleByChannel(Hit, Location + Up * 50000.0, Location - Up * 50000.0, ECC_Visibility, Query);
		if (bFound)
		{
			Location.Z = Hit.ImpactPoint.Z + Pawn->GetDefaultHalfHeight() + 2.0;
		}
	}

	const FRotator Rotation(0.0, Yaw, 0.0);
	if (!Pawn->TeleportTo(Location, Rotation))
	{
		Pawn->SetActorLocationAndRotation(Location, Rotation, false, nullptr, ETeleportType::TeleportPhysics);
	}
	if (const ACharacter* Character = Cast<ACharacter>(Pawn))
	{
		Character->GetCharacterMovement()->StopMovementImmediately();
	}
	if (AController* Controller = Pawn->GetController())
	{
		Controller->SetControlRotation(Rotation);
	}
}

void FOnlinePawnSync::HoldInput(bool bHold)
{
	// The engine counts these calls, so each hold needs exactly one release.
	if (bHold && !HeldController.IsValid())
	{
		if (const APawn* Pawn = FollowedPawn.Get())
		{
			if (APlayerController* Controller = Cast<APlayerController>(Pawn->GetController()))
			{
				Controller->SetIgnoreMoveInput(true);
				HeldController = Controller;
			}
		}
	}
	else if (!bHold && HeldController.IsValid())
	{
		HeldController->SetIgnoreMoveInput(false);
		HeldController.Reset();
	}
}

void FOnlinePawnSync::LimitFlightSpeed(double Speed)
{
	const ACharacter* Character = Cast<ACharacter>(FollowedPawn.Get());
	UCharacterMovementComponent* Movement = Character ? Character->GetCharacterMovement() : nullptr;
	if (Speed > 0.0 && Movement)
	{
		if (UncappedFlightSpeed <= 0.0)
		{
			UncappedFlightSpeed = Movement->MaxFlySpeed;
		}
		Movement->MaxFlySpeed = FMath::Min(Movement->MaxFlySpeed, static_cast<float>(Speed));
	}
	else if (Speed <= 0.0 && UncappedFlightSpeed > 0.0)
	{
		if (Movement)
		{
			Movement->MaxFlySpeed = static_cast<float>(UncappedFlightSpeed);
		}
		UncappedFlightSpeed = 0.0;
	}
}
