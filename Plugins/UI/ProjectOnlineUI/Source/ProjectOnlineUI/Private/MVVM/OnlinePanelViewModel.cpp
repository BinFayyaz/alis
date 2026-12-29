// Copyright ALIS. All Rights Reserved.
// License terms: see repository root LICENSE.

#include "MVVM/OnlinePanelViewModel.h"

#include "OnlinePlaySubsystem.h"

#define LOCTEXT_NAMESPACE "OnlinePanel"

namespace
{
FString FormatBoardValue(const FOnlineBoard& Board, int64 Value)
{
	return Board.bTime
		? FString::Printf(TEXT("%lld:%06.3f"), Value / 60000, static_cast<double>(Value % 60000) / 1000.0)
		: FString::Printf(TEXT("%lld"), Value);
}
}

void UOnlinePanelViewModel::Initialize(UObject* Context)
{
	Super::Initialize(Context);
	UpdatebPanelVisible(false);
}

void UOnlinePanelViewModel::Shutdown()
{
	if (Online.IsValid())
	{
		Online->OnChanged.Remove(ChangedHandle);
	}
	Online.Reset();
	Super::Shutdown();
}

bool UOnlinePanelViewModel::GetBoolProperty(FName PropertyName) const
{
	return PropertyName == TEXT("bPanelVisible") ? GetbPanelVisible() : Super::GetBoolProperty(PropertyName);
}

void UOnlinePanelViewModel::Bind(UOnlinePlaySubsystem* InOnline)
{
	if (Online.Get() == InOnline || !InOnline)
	{
		return;
	}
	Online = InOnline;
	ChangedHandle = InOnline->OnChanged.AddUObject(this, &UOnlinePanelViewModel::Refresh);
	Refresh();
}

void UOnlinePanelViewModel::TogglePanel()
{
	UpdatebPanelVisible(!GetbPanelVisible());
}

void UOnlinePanelViewModel::HidePanel()
{
	UpdatebPanelVisible(false);
}

void UOnlinePanelViewModel::SetTab(EOnlinePanelTab InTab)
{
	Tab = InTab;
	Refresh();
}

bool UOnlinePanelViewModel::IsOnline() const
{
	return Online.IsValid() && Online->GetState() == EOnlinePlayState::Online;
}

bool UOnlinePanelViewModel::IsOffline() const
{
	return !Online.IsValid() || Online->GetState() == EOnlinePlayState::Offline;
}

FText UOnlinePanelViewModel::GetStatus() const
{
	return Online.IsValid() ? FText::FromString(Online->GetStatusText()) : FText::GetEmpty();
}

FString UOnlinePanelViewModel::GetServerUrl() const
{
	return Online.IsValid() ? Online->GetServerUrl() : FString();
}

FString UOnlinePanelViewModel::GetPlayerName() const
{
	return Online.IsValid() ? Online->GetPlayerName() : FString();
}

void UOnlinePanelViewModel::ConnectOrDisconnect(const FString& ServerUrl, const FString& PlayerName)
{
	if (!Online.IsValid())
	{
		return;
	}
	if (IsOffline())
	{
		Online->Connect(ServerUrl, PlayerName);
	}
	else
	{
		Online->Disconnect();
	}
}

void UOnlinePanelViewModel::AddFriend(const FString& Name)
{
	if (IsOnline() && !Name.TrimStartAndEnd().IsEmpty())
	{
		Online->AddFriend(Name);
	}
}

FOnlinePanelRow& UOnlinePanelViewModel::AddRow(const FString& Text)
{
	FOnlinePanelRow& Row = Rows.AddDefaulted_GetRef();
	Row.Text = FText::FromString(Text);
	return Row;
}

void UOnlinePanelViewModel::Refresh()
{
	Rows.Reset();
	if (IsOnline())
	{
		switch (Tab)
		{
		case EOnlinePanelTab::Friends:
			AddFriendRows();
			break;
		case EOnlinePanelTab::Games:
			AddGameRows();
			break;
		case EOnlinePanelTab::Leaderboards:
			AddLeaderboardRows();
			break;
		case EOnlinePanelTab::Rewards:
			AddRewardRows();
			break;
		}
	}
	NotifyPropertyChanged(TEXT("Rows"));
}

void UOnlinePanelViewModel::AddFriendRows()
{
	UOnlinePlaySubsystem* Session = Online.Get();
	for (const FString& Name : Session->GetTeleportRequests())
	{
		AddRow(FString::Printf(TEXT("%s wants to teleport to you"), *Name)).Actions = {
			{LOCTEXT("Accept", "Accept"), [Session, Name]() { Session->ReplyToTeleport(Name, true); }},
			{LOCTEXT("Refuse", "Refuse"), [Session, Name]() { Session->ReplyToTeleport(Name, false); }},
		};
	}
	for (const FString& Name : Session->GetFriendRequests())
	{
		AddRow(FString::Printf(TEXT("%s wants to be your friend"), *Name)).Actions = {
			{LOCTEXT("Accept", "Accept"), [Session, Name]() { Session->ReplyToFriend(Name, true); }},
			{LOCTEXT("Refuse", "Refuse"), [Session, Name]() { Session->ReplyToFriend(Name, false); }},
		};
	}
	for (const FOnlineFriend& Friend : Session->GetFriends())
	{
		const TCHAR* Presence = !Friend.bOnline ? TEXT("offline")
			: Friend.bSameWorld ? TEXT("online") : TEXT("in another world");
		FOnlinePanelRow& Row = AddRow(FString::Printf(TEXT("%s - %s"), *Friend.Name, Presence));
		const FString Name = Friend.Name;
		if (Friend.bSameWorld)
		{
			Row.Actions.Add({LOCTEXT("Teleport", "Teleport"), [Session, Name]() { Session->RequestTeleport(Name); }});
		}
		Row.Actions.Add({LOCTEXT("Remove", "Remove"), [Session, Name]() { Session->RemoveFriend(Name); }});
	}
	if (Rows.IsEmpty())
	{
		AddRow(TEXT("No friends yet. Enter a player's name above."));
	}
}

void UOnlinePanelViewModel::AddGameRows()
{
	UOnlinePlaySubsystem* Session = Online.Get();
	const FOnlineMatch& Match = Session->GetMatch();
	if (Match.Id != 0)
	{
		FOnlinePanelRow& Row = AddRow(FString::Printf(TEXT("%s (%s) - %s"), *Match.Kind, *Match.Course, *Match.Phase));
		if (Match.Phase == TEXT("lobby") && Match.Host == Session->GetPlayerName())
		{
			Row.Actions.Add({LOCTEXT("Start", "Start"), [Session]() { Session->StartMatch(); }});
		}
		Row.Actions.Add({LOCTEXT("Leave", "Leave"), [Session]() { Session->LeaveMatch(); }});
		AddRow(FString::Printf(TEXT("Players: %s"), *FString::Join(Match.Players, TEXT(", "))));
	}
	else if (!Match.Lines.IsEmpty())
	{
		AddRow(FString::Printf(TEXT("Last %s:"), *Match.Kind));
	}
	for (const FString& Line : Match.Lines)
	{
		AddRow(Line);
	}
	if (Match.Id != 0)
	{
		return;
	}

	for (const FOnlineMatchListing& Open : Session->GetOpenMatches())
	{
		const int32 Id = Open.Id;
		AddRow(FString::Printf(TEXT("%s (%s) by %s, %d waiting"), *Open.Kind, *Open.Course, *Open.Host, Open.Players))
			.Actions.Add({LOCTEXT("Join", "Join"), [Session, Id]() { Session->JoinMatch(Id); }});
	}
	AddRow(TEXT("New games start where you stand. Pick open ground."));
	for (const FString& Course : Session->GetCourses())
	{
		AddRow(FString::Printf(TEXT("Race: %s"), *Course))
			.Actions.Add({LOCTEXT("Host", "Host"), [Session, Course]() { Session->CreateMatch(TEXT("race"), Course); }});
	}
	AddRow(TEXT("Deathmatch arena"))
		.Actions.Add({LOCTEXT("Host", "Host"), [Session]() { Session->CreateMatch(TEXT("deathmatch"), FString()); }});
}

void UOnlinePanelViewModel::AddLeaderboardRows()
{
	UOnlinePlaySubsystem* Session = Online.Get();
	const FOnlineBoard& Shown = Session->GetShownBoard();
	if (!Shown.Id.IsEmpty())
	{
		AddRow(Shown.Title);
		for (const FOnlineBoardRow& Entry : Session->GetBoardRows())
		{
			AddRow(FString::Printf(TEXT("%d. %s  %s"), Entry.Rank, *Entry.Name, *FormatBoardValue(Shown, Entry.Value)));
		}
		if (Session->GetBoardRows().IsEmpty())
		{
			AddRow(TEXT("Nobody is ranked here yet."));
		}
	}
	for (const FOnlineBoard& Board : Session->GetBoards())
	{
		const FString Id = Board.Id;
		AddRow(Board.Title)
			.Actions.Add({LOCTEXT("Show", "Show"), [Session, Id]() { Session->RequestLeaderboard(Id); }});
	}
}

void UOnlinePanelViewModel::AddRewardRows()
{
	UOnlinePlaySubsystem* Session = Online.Get();
	if (Session->IsDailyBonusAvailable())
	{
		AddRow(FString::Printf(TEXT("Daily bonus, day %d in a row"), Session->GetDailyStreak()))
			.Actions.Add({LOCTEXT("Take", "Take"), [Session]() { Session->ClaimDailyBonus(); }});
	}
	else
	{
		AddRow(FString::Printf(TEXT("Today's bonus is taken. Days in a row: %d"), Session->GetDailyStreak()));
	}
	AddRow(TEXT("Every 7th day in a row brings a rare item. Other days can too."));
	if (!Session->GetLastReward().IsEmpty())
	{
		AddRow(FString::Printf(TEXT("Last reward: %s"), *Session->GetLastReward()));
	}
}

#undef LOCTEXT_NAMESPACE
