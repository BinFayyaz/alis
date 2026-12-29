// Copyright ALIS. All Rights Reserved.
// License terms: see repository root LICENSE.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "ProjectOnlineUIBootstrap.generated.h"

class APlayerController;
class UInputComponent;
class UOnlinePanelViewModel;
class UOnlinePlaySubsystem;

/**
 * Connects the online session to its panel and to the keys used while playing.
 * The keys sit on an input component of their own, so no controller class
 * needs to know about online play.
 */
UCLASS()
class PROJECTONLINEUI_API UProjectOnlineUIBootstrap : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

private:
	bool Tick(float DeltaSeconds);
	void AddKeys(APlayerController* Controller);

	void HandlePanelKey();
	void HandleAttackKey();
	void HandleLootKey();
	void HandleAcceptKey();
	void HandleRefuseKey();

	UOnlinePlaySubsystem* GetOnline() const;
	UOnlinePanelViewModel* GetPanel() const;

	FTSTicker::FDelegateHandle TickHandle;
	TWeakObjectPtr<APlayerController> KeyedController;

	UPROPERTY(Transient)
	TObjectPtr<UInputComponent> Keys;
};
