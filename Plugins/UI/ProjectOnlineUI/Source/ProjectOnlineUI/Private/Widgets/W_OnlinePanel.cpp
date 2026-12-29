// Copyright ALIS. All Rights Reserved.
// License terms: see repository root LICENSE.

#include "Widgets/W_OnlinePanel.h"

#include "Blueprint/WidgetTree.h"
#include "Components/EditableTextBox.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Layout/ProjectWidgetLayoutLoader.h"
#include "Presentation/ProjectUIWidgetBinder.h"

#define LOCTEXT_NAMESPACE "OnlinePanel"

void UOnlineActionButton::SetAction(TFunction<void()> InAction)
{
	Action = MoveTemp(InAction);
	OnClicked.AddUniqueDynamic(this, &UOnlineActionButton::HandleClicked);
}

void UOnlineActionButton::HandleClicked()
{
	if (Action)
	{
		Action();
	}
}

UW_OnlinePanel::UW_OnlinePanel(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	ConfigFilePath = UProjectWidgetLayoutLoader::GetPluginUIConfigPath(TEXT("ProjectOnlineUI"), TEXT("OnlinePanel.json"));
}

UOnlinePanelViewModel* UW_OnlinePanel::GetPanel() const
{
	return Cast<UOnlinePanelViewModel>(GetViewModel());
}

void UW_OnlinePanel::NativeConstruct()
{
	Super::NativeConstruct();

	if (RootWidget)
	{
		FProjectUIWidgetBinder Binder(RootWidget, GetClass()->GetName());
		BackdropButton = Binder.FindRequired<UButton>(TEXT("BackdropButton"));
		CloseButton = Binder.FindRequired<UButton>(TEXT("CloseButton"));
		ConnectButton = Binder.FindRequired<UButton>(TEXT("ConnectButton"));
		AddFriendButton = Binder.FindRequired<UButton>(TEXT("AddFriendButton"));
		FriendsTabButton = Binder.FindRequired<UButton>(TEXT("FriendsTabButton"));
		GamesTabButton = Binder.FindRequired<UButton>(TEXT("GamesTabButton"));
		BoardsTabButton = Binder.FindRequired<UButton>(TEXT("BoardsTabButton"));
		RewardsTabButton = Binder.FindRequired<UButton>(TEXT("RewardsTabButton"));
		StatusText = Binder.FindRequired<UTextBlock>(TEXT("StatusText"));
		AddFriendRow = Binder.FindRequired<UHorizontalBox>(TEXT("AddFriendRow"));
		RowsScroll = Binder.FindRequired<UScrollBox>(TEXT("RowsScroll"));
		Binder.LogMissingRequired(TEXT("OnlinePanel"));

		ServerInput = AddInput(TEXT("ServerInputHost"), LOCTEXT("ServerHint", "Server address"));
		NameInput = AddInput(TEXT("NameInputHost"), LOCTEXT("NameHint", "Your name"));
		FriendInput = AddInput(TEXT("FriendInputHost"), LOCTEXT("FriendHint", "Player name"));
		if (const UOnlinePanelViewModel* Panel = GetPanel())
		{
			if (ServerInput && NameInput)
			{
				ServerInput->SetText(FText::FromString(Panel->GetServerUrl()));
				NameInput->SetText(FText::FromString(Panel->GetPlayerName()));
			}
		}
	}

	// Base class callback binding happens before widgets are resolved.
	BindCallbacks();
	RefreshFromViewModel();
}

UEditableTextBox* UW_OnlinePanel::AddInput(FName HostName, const FText& Hint)
{
	USizeBox* Host = FProjectUIWidgetBinder(RootWidget, GetClass()->GetName()).FindOptional<USizeBox>(HostName);
	if (!Host || !WidgetTree)
	{
		return nullptr;
	}
	// A rebuilt widget keeps the text the player already typed.
	if (UEditableTextBox* Existing = Cast<UEditableTextBox>(Host->GetContent()))
	{
		return Existing;
	}
	UEditableTextBox* Input = WidgetTree->ConstructWidget<UEditableTextBox>(UEditableTextBox::StaticClass());
	Input->SetHintText(Hint);
	Host->AddChild(Input);
	return Input;
}

void UW_OnlinePanel::BindCallbacks()
{
	if (!BackdropButton || !CloseButton || !ConnectButton || !AddFriendButton
		|| !FriendsTabButton || !GamesTabButton || !BoardsTabButton || !RewardsTabButton)
	{
		return;
	}
	BackdropButton->OnClicked.AddUniqueDynamic(this, &UW_OnlinePanel::HandleCloseClicked);
	CloseButton->OnClicked.AddUniqueDynamic(this, &UW_OnlinePanel::HandleCloseClicked);
	ConnectButton->OnClicked.AddUniqueDynamic(this, &UW_OnlinePanel::HandleConnectClicked);
	AddFriendButton->OnClicked.AddUniqueDynamic(this, &UW_OnlinePanel::HandleAddFriendClicked);
	FriendsTabButton->OnClicked.AddUniqueDynamic(this, &UW_OnlinePanel::HandleFriendsTabClicked);
	GamesTabButton->OnClicked.AddUniqueDynamic(this, &UW_OnlinePanel::HandleGamesTabClicked);
	BoardsTabButton->OnClicked.AddUniqueDynamic(this, &UW_OnlinePanel::HandleBoardsTabClicked);
	RewardsTabButton->OnClicked.AddUniqueDynamic(this, &UW_OnlinePanel::HandleRewardsTabClicked);
}

void UW_OnlinePanel::RefreshFromViewModel_Implementation()
{
	Super::RefreshFromViewModel_Implementation();

	const UOnlinePanelViewModel* Panel = GetPanel();
	if (!Panel || !Panel->GetbPanelVisible())
	{
		SetVisibility(ESlateVisibility::Collapsed);
		return;
	}
	SetVisibility(ESlateVisibility::Visible);
	bRowsChanged = true;

	if (StatusText)
	{
		StatusText->SetText(Panel->GetStatus());
	}
	if (ConnectButton)
	{
		// The layout builds a button label as a text block inside a box.
		const UHorizontalBox* Box = Cast<UHorizontalBox>(ConnectButton->GetContent());
		if (UTextBlock* Label = Box ? Cast<UTextBlock>(Box->GetChildAt(0)) : nullptr)
		{
			Label->SetText(Panel->IsOffline() ? LOCTEXT("Connect", "Connect") : LOCTEXT("Disconnect", "Disconnect"));
		}
	}
	if (ServerInput && NameInput)
	{
		ServerInput->SetIsReadOnly(!Panel->IsOffline());
		NameInput->SetIsReadOnly(!Panel->IsOffline());
	}
	if (AddFriendRow)
	{
		const bool bShow = Panel->IsOnline() && Panel->GetTab() == EOnlinePanelTab::Friends;
		AddFriendRow->SetVisibility(bShow ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	}
	struct FTabButton
	{
		UButton* Button;
		EOnlinePanelTab Tab;
	};
	const FTabButton Tabs[] = {
		{FriendsTabButton, EOnlinePanelTab::Friends},
		{GamesTabButton, EOnlinePanelTab::Games},
		{BoardsTabButton, EOnlinePanelTab::Leaderboards},
		{RewardsTabButton, EOnlinePanelTab::Rewards},
	};
	for (const FTabButton& Entry : Tabs)
	{
		if (Entry.Button)
		{
			UProjectWidgetLayoutLoader::ApplyButtonVariantStyle(
				Entry.Button, Entry.Tab == Panel->GetTab() ? TEXT("Primary") : TEXT("Secondary"), GetActiveTheme());
		}
	}
}

void UW_OnlinePanel::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	if (bRowsChanged)
	{
		bRowsChanged = false;
		RebuildRows();
	}
}

void UW_OnlinePanel::RebuildRows()
{
	const UOnlinePanelViewModel* Panel = GetPanel();
	if (!RowsScroll || !Panel || !WidgetTree)
	{
		return;
	}
	UProjectUIThemeData* Theme = GetActiveTheme();
	const FSlateColor TextColor(UProjectWidgetLayoutLoader::ResolveThemeColor(TEXT("Text"), Theme));
	const float Offset = RowsScroll->GetScrollOffset();
	RowsScroll->ClearChildren();
	for (const FOnlinePanelRow& Row : Panel->GetRows())
	{
		UHorizontalBox* Line = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		UTextBlock* Text = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
		Text->SetText(Row.Text);
		Text->SetFont(UProjectWidgetLayoutLoader::ResolveThemeFont(TEXT("BodyMedium"), Theme));
		Text->SetColorAndOpacity(TextColor);
		Text->SetAutoWrapText(true);
		if (UHorizontalBoxSlot* TextSlot = Line->AddChildToHorizontalBox(Text))
		{
			TextSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			TextSlot->SetVerticalAlignment(VAlign_Center);
			TextSlot->SetPadding(FMargin(0.0f, 6.0f));
		}
		for (const FOnlinePanelAction& Action : Row.Actions)
		{
			UOnlineActionButton* Button = WidgetTree->ConstructWidget<UOnlineActionButton>(UOnlineActionButton::StaticClass());
			UProjectWidgetLayoutLoader::ApplyButtonVariantStyle(Button, TEXT("Secondary"), Theme);
			Button->SetAction(Action.Run);
			UTextBlock* Label = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
			Label->SetText(Action.Label);
			Label->SetFont(UProjectWidgetLayoutLoader::ResolveThemeFont(TEXT("Button"), Theme));
			Label->SetColorAndOpacity(TextColor);
			Button->AddChild(Label);
			if (UHorizontalBoxSlot* ButtonSlot = Line->AddChildToHorizontalBox(Button))
			{
				ButtonSlot->SetPadding(FMargin(8.0f, 2.0f, 0.0f, 2.0f));
			}
		}
		RowsScroll->AddChild(Line);
	}
	RowsScroll->SetScrollOffset(Offset);
}

void UW_OnlinePanel::HandleCloseClicked()
{
	if (UOnlinePanelViewModel* Panel = GetPanel())
	{
		Panel->HidePanel();
	}
}

void UW_OnlinePanel::HandleConnectClicked()
{
	UOnlinePanelViewModel* Panel = GetPanel();
	if (Panel && ServerInput && NameInput)
	{
		Panel->ConnectOrDisconnect(ServerInput->GetText().ToString(), NameInput->GetText().ToString());
	}
}

void UW_OnlinePanel::HandleAddFriendClicked()
{
	UOnlinePanelViewModel* Panel = GetPanel();
	if (Panel && FriendInput)
	{
		Panel->AddFriend(FriendInput->GetText().ToString());
		FriendInput->SetText(FText::GetEmpty());
	}
}

void UW_OnlinePanel::HandleFriendsTabClicked()
{
	if (UOnlinePanelViewModel* Panel = GetPanel())
	{
		Panel->SetTab(EOnlinePanelTab::Friends);
	}
}

void UW_OnlinePanel::HandleGamesTabClicked()
{
	if (UOnlinePanelViewModel* Panel = GetPanel())
	{
		Panel->SetTab(EOnlinePanelTab::Games);
	}
}

void UW_OnlinePanel::HandleBoardsTabClicked()
{
	if (UOnlinePanelViewModel* Panel = GetPanel())
	{
		Panel->SetTab(EOnlinePanelTab::Leaderboards);
	}
}

void UW_OnlinePanel::HandleRewardsTabClicked()
{
	if (UOnlinePanelViewModel* Panel = GetPanel())
	{
		Panel->SetTab(EOnlinePanelTab::Rewards);
	}
}

#undef LOCTEXT_NAMESPACE
