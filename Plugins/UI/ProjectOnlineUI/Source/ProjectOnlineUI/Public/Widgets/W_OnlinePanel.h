// Copyright ALIS. All Rights Reserved.
// License terms: see repository root LICENSE.

#pragma once

#include "CoreMinimal.h"
#include "Components/Button.h"
#include "MVVM/OnlinePanelViewModel.h"
#include "Widgets/ProjectUserWidget.h"
#include "W_OnlinePanel.generated.h"

class UEditableTextBox;
class UScrollBox;
class UTextBlock;

/** Button that runs one row action. */
UCLASS()
class PROJECTONLINEUI_API UOnlineActionButton : public UButton
{
	GENERATED_BODY()

public:
	void SetAction(TFunction<void()> InAction);

private:
	UFUNCTION()
	void HandleClicked();

	TFunction<void()> Action;
};

/** Menu-layer panel for the online session: sign-in, friends, games, leaderboards and rewards. */
UCLASS()
class PROJECTONLINEUI_API UW_OnlinePanel : public UProjectUserWidget
{
	GENERATED_BODY()

public:
	UW_OnlinePanel(const FObjectInitializer& ObjectInitializer);

protected:
	virtual void NativeConstruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual void BindCallbacks() override;
	virtual void RefreshFromViewModel_Implementation() override;

private:
	UFUNCTION()
	void HandleCloseClicked();

	UFUNCTION()
	void HandleConnectClicked();

	UFUNCTION()
	void HandleAddFriendClicked();

	UFUNCTION()
	void HandleFriendsTabClicked();

	UFUNCTION()
	void HandleGamesTabClicked();

	UFUNCTION()
	void HandleBoardsTabClicked();

	UFUNCTION()
	void HandleRewardsTabClicked();

	UOnlinePanelViewModel* GetPanel() const;
	UEditableTextBox* AddInput(FName HostName, const FText& Hint);
	void RebuildRows();

	UPROPERTY()
	TObjectPtr<UButton> BackdropButton;

	UPROPERTY()
	TObjectPtr<UButton> CloseButton;

	UPROPERTY()
	TObjectPtr<UButton> ConnectButton;

	UPROPERTY()
	TObjectPtr<UButton> AddFriendButton;

	UPROPERTY()
	TObjectPtr<UButton> FriendsTabButton;

	UPROPERTY()
	TObjectPtr<UButton> GamesTabButton;

	UPROPERTY()
	TObjectPtr<UButton> BoardsTabButton;

	UPROPERTY()
	TObjectPtr<UButton> RewardsTabButton;

	UPROPERTY()
	TObjectPtr<UTextBlock> StatusText;

	UPROPERTY()
	TObjectPtr<UWidget> AddFriendRow;

	UPROPERTY()
	TObjectPtr<UScrollBox> RowsScroll;

	UPROPERTY()
	TObjectPtr<UEditableTextBox> ServerInput;

	UPROPERTY()
	TObjectPtr<UEditableTextBox> NameInput;

	UPROPERTY()
	TObjectPtr<UEditableTextBox> FriendInput;

	/** Rows are rebuilt on tick, never inside the click of a button they contain. */
	bool bRowsChanged = false;
};
