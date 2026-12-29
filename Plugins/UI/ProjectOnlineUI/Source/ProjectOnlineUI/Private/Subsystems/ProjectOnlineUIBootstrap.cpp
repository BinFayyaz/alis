// Copyright ALIS. All Rights Reserved.
// License terms: see repository root LICENSE.

#include "Subsystems/ProjectOnlineUIBootstrap.h"

#include "Components/InputComponent.h"
#include "Engine/GameInstance.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
#include "MVVM/OnlinePanelViewModel.h"
#include "OnlinePlaySubsystem.h"
#include "Subsystems/ProjectUIFactorySubsystem.h"

void UProjectOnlineUIBootstrap::Initialize(FSubsystemCollectionBase& Collection)
{
	Collection.InitializeDependency<UOnlinePlaySubsystem>();
	Super::Initialize(Collection);
	// Controllers are replaced on every map load, so look for a new one now and then.
	TickHandle = FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateUObject(this, &UProjectOnlineUIBootstrap::Tick), 0.25f);
}

void UProjectOnlineUIBootstrap::Deinitialize()
{
	FTSTicker::RemoveTicker(TickHandle);
	Keys = nullptr;
	Super::Deinitialize();
}

UOnlinePlaySubsystem* UProjectOnlineUIBootstrap::GetOnline() const
{
	return GetGameInstance()->GetSubsystem<UOnlinePlaySubsystem>();
}

UOnlinePanelViewModel* UProjectOnlineUIBootstrap::GetPanel() const
{
	const UProjectUIFactorySubsystem* Factory = GetGameInstance()->GetSubsystem<UProjectUIFactorySubsystem>();
	return Factory ? Cast<UOnlinePanelViewModel>(Factory->GetSharedViewModel(UOnlinePanelViewModel::StaticClass())) : nullptr;
}

bool UProjectOnlineUIBootstrap::Tick(float DeltaSeconds)
{
	if (UOnlinePanelViewModel* Panel = GetPanel())
	{
		Panel->Bind(GetOnline());
	}
	APlayerController* Controller = GetGameInstance()->GetFirstLocalPlayerController();
	// The main menu has a controller but no pawn, and nothing to do online.
	if (Controller && Controller->GetPawn() && KeyedController.Get() != Controller)
	{
		AddKeys(Controller);
	}
	return true;
}

void UProjectOnlineUIBootstrap::AddKeys(APlayerController* Controller)
{
	KeyedController = Controller;
	Keys = NewObject<UInputComponent>(Controller, TEXT("OnlineKeys"));
	Keys->RegisterComponent();
	const auto Bind = [this](const FKey& Key, void (UProjectOnlineUIBootstrap::*Handler)())
	{
		// The game's own bindings for the same key keep working.
		Keys->BindKey(Key, IE_Pressed, this, Handler).bConsumeInput = false;
	};
	Bind(EKeys::O, &UProjectOnlineUIBootstrap::HandlePanelKey);
	Bind(EKeys::LeftMouseButton, &UProjectOnlineUIBootstrap::HandleAttackKey);
	Bind(EKeys::G, &UProjectOnlineUIBootstrap::HandleLootKey);
	Bind(EKeys::Y, &UProjectOnlineUIBootstrap::HandleAcceptKey);
	Bind(EKeys::N, &UProjectOnlineUIBootstrap::HandleRefuseKey);
	Controller->PushInputComponent(Keys);
}

void UProjectOnlineUIBootstrap::HandlePanelKey()
{
	if (UOnlinePanelViewModel* Panel = GetPanel())
	{
		Panel->TogglePanel();
	}
}

void UProjectOnlineUIBootstrap::HandleAttackKey()
{
	// A visible cursor means the click belongs to an open panel.
	if (KeyedController.IsValid() && !KeyedController->bShowMouseCursor)
	{
		GetOnline()->Attack();
	}
}

void UProjectOnlineUIBootstrap::HandleLootKey()
{
	GetOnline()->LootNearest();
}

void UProjectOnlineUIBootstrap::HandleAcceptKey()
{
	GetOnline()->ReplyToLatestTeleport(true);
}

void UProjectOnlineUIBootstrap::HandleRefuseKey()
{
	GetOnline()->ReplyToLatestTeleport(false);
}
