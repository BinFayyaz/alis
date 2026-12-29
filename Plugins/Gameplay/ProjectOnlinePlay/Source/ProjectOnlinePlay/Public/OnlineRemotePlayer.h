// Copyright ALIS. All Rights Reserved.
// License terms: see repository root LICENSE.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "OnlinePlayTypes.h"
#include "UObject/PrimaryAssetId.h"
#include "OnlineRemotePlayer.generated.h"

class UTextRenderComponent;

/**
 * Another player, drawn slightly in the past so that movement stays smooth
 * between server updates. Holds no game state of its own.
 */
UCLASS(NotPlaceable, Transient)
class PROJECTONLINEPLAY_API AOnlineRemotePlayer : public AActor
{
	GENERATED_BODY()

public:
	AOnlineRemotePlayer();

	void Setup(const FString& InName, const FPrimaryAssetId& InCharacterId);
	void AddSample(const FOnlineSample& Sample, int32 InHealth, bool bInDead);

	const FString& GetPlayerName() const { return PlayerName; }

	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	void TrySpawnBody();
	void UpdateLabel();
	FOnlineSample SampleAt(double Time) const;

	UPROPERTY(VisibleAnywhere, Category = "Online")
	TObjectPtr<UTextRenderComponent> Label;

	/** The character built from the same definition as the local player. */
	UPROPERTY(Transient)
	TObjectPtr<AActor> Body;

	FString PlayerName;
	FPrimaryAssetId CharacterId;
	TArray<FOnlineSample> Samples;
	/** Local clock minus server clock, taken from the fastest delivery seen. */
	double ClockOffset = TNumericLimits<double>::Max();
	double NextSpawnAttempt = 0.0;
	int32 Health = 0;
	bool bDead = false;
};
