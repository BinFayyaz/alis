// Copyright ALIS. All Rights Reserved.
// License terms: see repository root LICENSE.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "OnlinePlayTypes.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "OnlinePlaySubsystem.generated.h"

class AOnlineMarker;
class AOnlineRemotePlayer;
class FJsonObject;
class FOnlinePawnSync;
class IWebSocket;

DECLARE_MULTICAST_DELEGATE(FOnOnlinePlayChanged);

/**
 * The game's connection to an ALIS online server.
 *
 * The server owns health, items, scores and positions it assigns. This class
 * sends requests, mirrors the answers into the running game and keeps the
 * lists that the online panel shows.
 * Message reference: tools/OnlineServer/PROTOCOL.md
 */
UCLASS()
class PROJECTONLINEPLAY_API UOnlinePlaySubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** Any list or status below changed. */
	FOnOnlinePlayChanged OnChanged;

	// Session

	/** Join a server. The name is used only for the first visit to that server. */
	void Connect(const FString& InServerUrl, const FString& InPlayerName);
	void Disconnect();
	EOnlinePlayState GetState() const { return State; }
	const FString& GetStatusText() const { return StatusText; }
	const FString& GetServerUrl() const { return ServerUrl; }
	const FString& GetPlayerName() const { return PlayerName; }

	// Actions

	void Attack();
	/** Take the nearest dropped loot. */
	void LootNearest();
	void AddFriend(const FString& Name);
	void ReplyToFriend(const FString& Name, bool bAccept);
	void RemoveFriend(const FString& Name);
	void RequestTeleport(const FString& Name);
	void ReplyToTeleport(const FString& Name, bool bAccept);
	/** Answer the newest open teleport request. Returns false when there is none. */
	bool ReplyToLatestTeleport(bool bAccept);
	void CreateMatch(const FString& Kind, const FString& Course);
	void JoinMatch(int32 Id);
	void StartMatch();
	void LeaveMatch();
	void ClaimDailyBonus();
	void RequestLeaderboard(const FString& BoardId);

	// What the server last said

	const TArray<FOnlineFriend>& GetFriends() const { return Friends; }
	const TArray<FString>& GetFriendRequests() const { return FriendRequests; }
	const TArray<FString>& GetTeleportRequests() const { return TeleportRequests; }
	const TArray<FOnlineMatchListing>& GetOpenMatches() const { return OpenMatches; }
	const TArray<FString>& GetCourses() const { return Courses; }
	const FOnlineMatch& GetMatch() const { return Match; }
	const TArray<FOnlineBoard>& GetBoards() const { return Boards; }
	const FOnlineBoard& GetShownBoard() const { return ShownBoard; }
	const TArray<FOnlineBoardRow>& GetBoardRows() const { return BoardRows; }
	bool IsDailyBonusAvailable() const { return bDailyAvailable; }
	int32 GetDailyStreak() const { return DailyStreak; }
	const FString& GetLastReward() const { return LastReward; }

private:
	struct FLootBag
	{
		FVector Location = FVector::ZeroVector;
		TWeakObjectPtr<AOnlineMarker> Marker;
	};

	using FMessageHandler = void (UOnlinePlaySubsystem::*)(const FJsonObject&);

	bool Tick(float DeltaSeconds);
	void OpenSocket(APawn* Pawn);
	void CloseSocket();
	void ClearSession();
	void FinishClosedSocket();
	void FollowPawn(APawn* Pawn);
	FString LoadToken() const;
	/** An empty token forgets the saved one. */
	void SaveToken(const FString& Token) const;
	void SetState(EOnlinePlayState NewState, const FString& Text);
	void Notify(const FString& Text, float Seconds = 4.0f) const;

	void Send(const TCHAR* Type, TFunctionRef<void(FJsonObject&)> Fill);
	void Send(const TCHAR* Type);
	void SendNamed(const TCHAR* Type, const FString& Name);
	void SendMove(double Now);
	void ReportLocalChanges();
	void UpdateCheckpointMarker();

	void HandleOpened();
	void HandleFailed(const FString& Error);
	void HandleClosed(int32 Code, const FString& Reason, bool bClean);
	void HandleText(const FString& Text);

	void OnWelcome(const FJsonObject& Message);
	void OnError(const FJsonObject& Message);
	void OnNotice(const FJsonObject& Message);
	void OnPlayer(const FJsonObject& Message);
	void OnGone(const FJsonObject& Message);
	void OnStateUpdate(const FJsonObject& Message);
	void OnPlace(const FJsonObject& Message);
	void OnHealth(const FJsonObject& Message);
	void OnDeath(const FJsonObject& Message);
	void OnItems(const FJsonObject& Message);
	void OnBag(const FJsonObject& Message);
	void OnBagGone(const FJsonObject& Message);
	void OnLooted(const FJsonObject& Message);
	void OnFriends(const FJsonObject& Message);
	void OnTeleportRequest(const FJsonObject& Message);
	void OnTeleportClosed(const FJsonObject& Message);
	void OnMatches(const FJsonObject& Message);
	void OnMatch(const FJsonObject& Message);
	void OnMatchLeft(const FJsonObject& Message);
	void OnMatchOver(const FJsonObject& Message);
	void OnCheckpoint(const FJsonObject& Message);
	void OnScore(const FJsonObject& Message);
	void OnLeaderboard(const FJsonObject& Message);
	void OnDaily(const FJsonObject& Message);
	void OnReward(const FJsonObject& Message);

	TMap<FString, FMessageHandler> Handlers;
	FTSTicker::FDelegateHandle TickHandle;
	TSharedPtr<IWebSocket> Socket;
	TSharedPtr<FOnlinePawnSync> PawnSync;

	EOnlinePlayState State = EOnlinePlayState::Offline;
	FString StatusText;
	FString ServerUrl;
	FString PlayerName;
	bool bWantsOnline = false;
	double NextConnectAttempt = 0.0;
	/** Set by socket callbacks. The socket is released later, outside its own callback. */
	bool bSocketEnded = false;
	int32 CloseCode = 0;
	TWeakObjectPtr<UWorld> SessionWorld;

	int32 LocalId = 0;
	double Epoch = 0.0;
	double SendInterval = 0.05;
	double NextMove = 0.0;
	double NextReport = 0.0;
	double LastSentMove = 0.0;
	FVector LastSentLocation = FVector::ZeroVector;
	float LastSentYaw = 0.0f;
	bool bForceMove = false;
	double GroundSpeed = 0.0;

	double Health = 0.0;
	double MaxHealth = 100.0;
	bool bDead = false;
	TMap<FString, int32> Items;
	int32 ItemReport = 0;
	bool bHasItems = false;

	TMap<int32, TWeakObjectPtr<AOnlineRemotePlayer>> RemotePlayers;
	TMap<int32, FLootBag> LootBags;
	TWeakObjectPtr<AOnlineMarker> CheckpointMarker;

	TArray<FOnlineFriend> Friends;
	TArray<FString> FriendRequests;
	TArray<FString> TeleportRequests;
	TArray<FOnlineMatchListing> OpenMatches;
	TArray<FString> Courses;
	FOnlineMatch Match;
	TArray<FOnlineBoard> Boards;
	FOnlineBoard ShownBoard;
	TArray<FOnlineBoardRow> BoardRows;
	bool bDailyAvailable = false;
	int32 DailyStreak = 0;
	FString LastReward;
};
