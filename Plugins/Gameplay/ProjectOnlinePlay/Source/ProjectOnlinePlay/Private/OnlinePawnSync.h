// Copyright ALIS. All Rights Reserved.
// License terms: see repository root LICENSE.

#pragma once

#include "CoreMinimal.h"

class APawn;
class APlayerController;
class IInventoryCommands;
class IInventoryReadOnly;
class IVitalsReadOnly;

/** Item changes the player made in the game since the last look. */
struct FOnlineItemChanges
{
	TMap<FString, int32> Gained;
	TMap<FString, int32> Lost;
	/** The losses healed the player, so they were used and not dropped. */
	bool bUsed = false;

	bool IsEmpty() const { return Gained.IsEmpty() && Lost.IsEmpty(); }
};

/**
 * Keeps the local player's pawn, health and items equal to the server's.
 * Differences the game itself made are reported; everything else is overwritten.
 */
class FOnlinePawnSync
{
public:
	/** Follow a pawn. Returns true when it is a new one with health to sync. */
	bool Follow(APawn* Pawn);
	void Release();

	APawn* GetPawn() const { return FollowedPawn.Get(); }

	void SetCatalog(TSet<FString> InCatalog) { Catalog = MoveTemp(InCatalog); }

	/** Damage the game did since the last call, in server health points. */
	double TakeLocalDamage();
	void ApplyHealth(double Health, double MaxHealth);
	/** End hunger, thirst and ailments, so a respawn cannot lead straight to the next death. */
	void RestoreVitals();

	FOnlineItemChanges TakeItemChanges();
	void ApplyItems(const TMap<FString, int32>& ServerItems);
	/** Item held in the main hand, or empty. */
	FString GetHeldItem() const;

	/** Put the pawn at a server position, waiting for the world there to load. */
	void Place(FVector Location, float Yaw, bool bFindGround);

	/** Stop or allow movement input. Safe to call every frame. */
	void HoldInput(bool bHold);
	/** Cap flight speed to what the server accepts in a match. Zero removes the cap. */
	void LimitFlightSpeed(double Speed);

private:
	IVitalsReadOnly* FindVitals() const;
	IInventoryReadOnly* FindInventory() const;
	IInventoryCommands* FindInventoryCommands() const;
	bool ReadHealth(double& OutHealth, double& OutMax) const;
	TMap<FString, int32> ReadItems() const;

	TWeakObjectPtr<APawn> FollowedPawn;
	TWeakObjectPtr<APlayerController> HeldController;
	TSet<FString> Catalog;
	TMap<FString, int32> KnownItems;
	double KnownHealth = 0.0;
	double ServerMaxHealth = 100.0;
	double PendingDamage = 0.0;
	double UncappedFlightSpeed = 0.0;
	bool bHealed = false;
};
