// Copyright ALIS. All Rights Reserved.
// License terms: see repository root LICENSE.

#pragma once

#include "CoreMinimal.h"
#include "MVVM/ProjectViewModel.h"
#include "OnlinePanelViewModel.generated.h"

class UOnlinePlaySubsystem;

enum class EOnlinePanelTab : uint8
{
	Friends,
	Games,
	Leaderboards,
	Rewards
};

struct FOnlinePanelAction
{
	FText Label;
	TFunction<void()> Run;
};

/** One line of the list with the buttons that belong to it. */
struct FOnlinePanelRow
{
	FText Text;
	TArray<FOnlinePanelAction> Actions;
};

/** Turns the online session into the rows and buttons of the online panel. */
UCLASS()
class PROJECTONLINEUI_API UOnlinePanelViewModel : public UProjectViewModel
{
	GENERATED_BODY()

public:
	virtual void Initialize(UObject* Context) override;
	virtual void Shutdown() override;
	virtual bool GetBoolProperty(FName PropertyName) const override;

	VIEWMODEL_PROPERTY(bool, bPanelVisible)

	/** Called once by the bootstrap, which owns access to the session. */
	void Bind(UOnlinePlaySubsystem* InOnline);
	void TogglePanel();
	void HidePanel();
	void SetTab(EOnlinePanelTab InTab);
	EOnlinePanelTab GetTab() const { return Tab; }

	bool IsOnline() const;
	bool IsOffline() const;
	FText GetStatus() const;
	FString GetServerUrl() const;
	FString GetPlayerName() const;
	void ConnectOrDisconnect(const FString& ServerUrl, const FString& PlayerName);
	void AddFriend(const FString& Name);

	const TArray<FOnlinePanelRow>& GetRows() const { return Rows; }

private:
	void Refresh();
	void AddFriendRows();
	void AddGameRows();
	void AddLeaderboardRows();
	void AddRewardRows();
	FOnlinePanelRow& AddRow(const FString& Text);

	TWeakObjectPtr<UOnlinePlaySubsystem> Online;
	FDelegateHandle ChangedHandle;
	EOnlinePanelTab Tab = EOnlinePanelTab::Friends;
	TArray<FOnlinePanelRow> Rows;
};
