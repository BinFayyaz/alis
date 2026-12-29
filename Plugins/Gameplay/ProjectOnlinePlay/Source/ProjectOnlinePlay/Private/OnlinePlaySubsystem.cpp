// Copyright ALIS. All Rights Reserved.
// License terms: see repository root LICENSE.
// Session, timing and requests. Server messages are read in OnlinePlayMessages.cpp.

#include "OnlinePlaySubsystem.h"

#include "Dom/JsonObject.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/PlatformTime.h"
#include "IWebSocket.h"
#include "Interfaces/IMindService.h"
#include "Misc/CommandLine.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Parse.h"
#include "Misc/SecureHash.h"
#include "Modules/ModuleManager.h"
#include "OnlineMarker.h"
#include "OnlinePawnSync.h"
#include "OnlineRemotePlayer.h"
#include "ProjectOnlinePlayModule.h"
#include "ProjectServiceLocator.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "WebSocketsModule.h"

namespace
{
constexpr double ReconnectSeconds = 3.0;
constexpr double ReportInterval = 0.1;
/** Repeat the position now and then even while standing still. */
constexpr double IdleMoveInterval = 1.0;
constexpr int32 SignedInElsewhere = 4001;
const TCHAR* DefaultServerUrl = TEXT("ws://127.0.0.1:7788");
const TCHAR* ConfigSection = TEXT("ProjectOnlinePlay");
}

bool UOnlinePlaySubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	return !IsRunningDedicatedServer() && Super::ShouldCreateSubsystem(Outer);
}

void UOnlinePlaySubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	PawnSync = MakeShared<FOnlinePawnSync>();

	Handlers = {
		{TEXT("welcome"), &UOnlinePlaySubsystem::OnWelcome},
		{TEXT("error"), &UOnlinePlaySubsystem::OnError},
		{TEXT("notice"), &UOnlinePlaySubsystem::OnNotice},
		{TEXT("player"), &UOnlinePlaySubsystem::OnPlayer},
		{TEXT("gone"), &UOnlinePlaySubsystem::OnGone},
		{TEXT("state"), &UOnlinePlaySubsystem::OnStateUpdate},
		{TEXT("place"), &UOnlinePlaySubsystem::OnPlace},
		{TEXT("health"), &UOnlinePlaySubsystem::OnHealth},
		{TEXT("death"), &UOnlinePlaySubsystem::OnDeath},
		{TEXT("items"), &UOnlinePlaySubsystem::OnItems},
		{TEXT("bag"), &UOnlinePlaySubsystem::OnBag},
		{TEXT("bag_gone"), &UOnlinePlaySubsystem::OnBagGone},
		{TEXT("looted"), &UOnlinePlaySubsystem::OnLooted},
		{TEXT("friends"), &UOnlinePlaySubsystem::OnFriends},
		{TEXT("tp_request"), &UOnlinePlaySubsystem::OnTeleportRequest},
		{TEXT("tp_closed"), &UOnlinePlaySubsystem::OnTeleportClosed},
		{TEXT("matches"), &UOnlinePlaySubsystem::OnMatches},
		{TEXT("match"), &UOnlinePlaySubsystem::OnMatch},
		{TEXT("match_left"), &UOnlinePlaySubsystem::OnMatchLeft},
		{TEXT("match_over"), &UOnlinePlaySubsystem::OnMatchOver},
		{TEXT("checkpoint"), &UOnlinePlaySubsystem::OnCheckpoint},
		{TEXT("score"), &UOnlinePlaySubsystem::OnScore},
		{TEXT("leaderboard"), &UOnlinePlaySubsystem::OnLeaderboard},
		{TEXT("daily"), &UOnlinePlaySubsystem::OnDaily},
		{TEXT("reward"), &UOnlinePlaySubsystem::OnReward},
	};

	if (!GConfig->GetString(ConfigSection, TEXT("ServerUrl"), ServerUrl, GGameUserSettingsIni))
	{
		ServerUrl = DefaultServerUrl;
	}
	GConfig->GetString(ConfigSection, TEXT("PlayerName"), PlayerName, GGameUserSettingsIni);
	StatusText = TEXT("Offline");

	// -OnlineServer=ws://host:port -OnlineName=Name joins without the panel.
	FString Url;
	FString Name = PlayerName;
	if (FParse::Value(FCommandLine::Get(), TEXT("OnlineServer="), Url))
	{
		FParse::Value(FCommandLine::Get(), TEXT("OnlineName="), Name);
		Connect(Url, Name);
	}
	TickHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UOnlinePlaySubsystem::Tick));
}

void UOnlinePlaySubsystem::Deinitialize()
{
	FTSTicker::RemoveTicker(TickHandle);
	bWantsOnline = false;
	CloseSocket();
	PawnSync.Reset();
	Super::Deinitialize();
}

// Session

void UOnlinePlaySubsystem::Connect(const FString& InServerUrl, const FString& InPlayerName)
{
	const FString Url = InServerUrl.TrimStartAndEnd();
	if (!Url.StartsWith(TEXT("ws://")) && !Url.StartsWith(TEXT("wss://")))
	{
		SetState(EOnlinePlayState::Offline, TEXT("The server address must start with ws:// or wss://"));
		return;
	}
	CloseSocket();
	ServerUrl = Url;
	PlayerName = InPlayerName.TrimStartAndEnd();
	GConfig->SetString(ConfigSection, TEXT("ServerUrl"), *ServerUrl, GGameUserSettingsIni);
	GConfig->SetString(ConfigSection, TEXT("PlayerName"), *PlayerName, GGameUserSettingsIni);
	GConfig->Flush(false, GGameUserSettingsIni);
	bWantsOnline = true;
	NextConnectAttempt = 0.0;
	SetState(EOnlinePlayState::Connecting, TEXT("Connecting..."));
}

void UOnlinePlaySubsystem::Disconnect()
{
	bWantsOnline = false;
	CloseSocket();
	SetState(EOnlinePlayState::Offline, TEXT("Offline"));
}

void UOnlinePlaySubsystem::SetState(EOnlinePlayState NewState, const FString& Text)
{
	State = NewState;
	StatusText = Text;
	FProjectOnlinePlayModule::SetOwnsPlayerDeath(State == EOnlinePlayState::Online);
	OnChanged.Broadcast();
}

void UOnlinePlaySubsystem::OpenSocket(APawn* Pawn)
{
	SessionWorld = Pawn->GetWorld();
	FWebSocketsModule& Module = FModuleManager::LoadModuleChecked<FWebSocketsModule>(TEXT("WebSockets"));
	Socket = Module.CreateWebSocket(ServerUrl, FString());
	Socket->OnConnected().AddUObject(this, &UOnlinePlaySubsystem::HandleOpened);
	Socket->OnConnectionError().AddUObject(this, &UOnlinePlaySubsystem::HandleFailed);
	Socket->OnClosed().AddUObject(this, &UOnlinePlaySubsystem::HandleClosed);
	Socket->OnMessage().AddUObject(this, &UOnlinePlaySubsystem::HandleText);
	Socket->Connect();
}

void UOnlinePlaySubsystem::CloseSocket()
{
	if (Socket)
	{
		Socket->OnConnected().RemoveAll(this);
		Socket->OnConnectionError().RemoveAll(this);
		Socket->OnClosed().RemoveAll(this);
		Socket->OnMessage().RemoveAll(this);
		Socket->Close();
		Socket.Reset();
	}
	bSocketEnded = false;
	ClearSession();
}

FString UOnlinePlaySubsystem::LoadToken() const
{
	FString Token;
	GConfig->GetString(ConfigSection, *FMD5::HashAnsiString(*ServerUrl), Token, GGameUserSettingsIni);
	return Token;
}

void UOnlinePlaySubsystem::SaveToken(const FString& Token) const
{
	const FString Key = FMD5::HashAnsiString(*ServerUrl);
	if (Token.IsEmpty())
	{
		GConfig->RemoveKey(ConfigSection, *Key, GGameUserSettingsIni);
	}
	else
	{
		GConfig->SetString(ConfigSection, *Key, *Token, GGameUserSettingsIni);
	}
	GConfig->Flush(false, GGameUserSettingsIni);
}

void UOnlinePlaySubsystem::ClearSession()
{
	for (const auto& Pair : RemotePlayers)
	{
		if (AOnlineRemotePlayer* Player = Pair.Value.Get())
		{
			Player->Destroy();
		}
	}
	for (const auto& Pair : LootBags)
	{
		if (AOnlineMarker* Marker = Pair.Value.Marker.Get())
		{
			Marker->Destroy();
		}
	}
	RemotePlayers.Reset();
	LootBags.Reset();
	Friends.Reset();
	FriendRequests.Reset();
	TeleportRequests.Reset();
	OpenMatches.Reset();
	Match = FOnlineMatch();
	UpdateCheckpointMarker();
	BoardRows.Reset();
	ShownBoard = FOnlineBoard();
	Items.Reset();
	bHasItems = false;
	ItemReport = 0;
	Epoch = 0.0;
	bDead = false;
	LocalId = 0;
	if (PawnSync)
	{
		PawnSync->Release();
	}
}

void UOnlinePlaySubsystem::HandleOpened()
{
	const UWorld* World = SessionWorld.Get();
	const APlayerController* Controller = World ? World->GetFirstPlayerController() : nullptr;
	const APawn* Pawn = Controller ? Controller->GetPawn() : nullptr;
	if (!Pawn)
	{
		bSocketEnded = true;
		return;
	}

	const FString Token = LoadToken();
	const FString WorldName = UWorld::RemovePIEPrefix(World->GetOutermost()->GetName());
	const FVector Location = Pawn->GetActorLocation();
	const double Yaw = Controller->GetControlRotation().Yaw;
	Send(TEXT("hello"), [&](FJsonObject& Message)
	{
		if (!Token.IsEmpty())
		{
			Message.SetStringField(TEXT("token"), Token);
		}
		Message.SetStringField(TEXT("name"), PlayerName);
		Message.SetStringField(TEXT("world"), WorldName);
		Message.SetNumberField(TEXT("x"), Location.X);
		Message.SetNumberField(TEXT("y"), Location.Y);
		Message.SetNumberField(TEXT("z"), Location.Z);
		Message.SetNumberField(TEXT("yaw"), Yaw);
	});
}

void UOnlinePlaySubsystem::HandleFailed(const FString& Error)
{
	UE_LOG(LogProjectOnlinePlay, Warning, TEXT("Cannot reach %s: %s"), *ServerUrl, *Error);
	bSocketEnded = true;
	CloseCode = 0;
}

void UOnlinePlaySubsystem::HandleClosed(int32 Code, const FString& Reason, bool bClean)
{
	UE_LOG(LogProjectOnlinePlay, Log, TEXT("Connection closed (%d): %s"), Code, *Reason);
	bSocketEnded = true;
	CloseCode = Code;
}

void UOnlinePlaySubsystem::FinishClosedSocket()
{
	const bool bWasOnline = State == EOnlinePlayState::Online;
	CloseSocket();
	if (CloseCode == SignedInElsewhere)
	{
		bWantsOnline = false;
		SetState(EOnlinePlayState::Offline, TEXT("You signed in from another place."));
	}
	else if (bWantsOnline)
	{
		NextConnectAttempt = FPlatformTime::Seconds() + ReconnectSeconds;
		SetState(EOnlinePlayState::Connecting, bWasOnline
			? TEXT("Connection lost. Trying again...")
			: TEXT("Cannot reach the server. Trying again..."));
	}
}

bool UOnlinePlaySubsystem::Tick(float DeltaSeconds)
{
	if (bSocketEnded)
	{
		FinishClosedSocket();
	}
	if (!bWantsOnline)
	{
		return true;
	}
	const double Now = FPlatformTime::Seconds();
	UWorld* World = GetGameInstance()->GetWorld();
	APlayerController* Controller = World ? World->GetFirstPlayerController() : nullptr;
	APawn* Pawn = Controller ? Controller->GetPawn() : nullptr;

	// A session belongs to one world. Travelling starts a new one.
	if (Socket && SessionWorld.Get() != World)
	{
		CloseSocket();
		NextConnectAttempt = 0.0;
		SetState(EOnlinePlayState::Connecting, TEXT("Entering the world..."));
	}
	if (!Socket)
	{
		if (Pawn && Now >= NextConnectAttempt)
		{
			OpenSocket(Pawn);
		}
		return true;
	}
	if (State != EOnlinePlayState::Online || !Pawn)
	{
		return true;
	}

	FollowPawn(Pawn);
	const bool bInMatch = Match.Id != 0 && (Match.Phase == TEXT("countdown") || Match.Phase == TEXT("running"));
	PawnSync->HoldInput(bDead || Match.Phase == TEXT("countdown"));
	PawnSync->LimitFlightSpeed(bInMatch ? GroundSpeed * 0.9 : 0.0);
	if (Now >= NextReport)
	{
		NextReport = Now + ReportInterval;
		ReportLocalChanges();
	}
	if (Now >= NextMove)
	{
		NextMove = Now + SendInterval;
		SendMove(Now);
	}
	return true;
}

void UOnlinePlaySubsystem::FollowPawn(APawn* Pawn)
{
	// A new pawn starts with its own health and items. The server's replace them.
	if (PawnSync->Follow(Pawn))
	{
		PawnSync->ApplyHealth(Health, MaxHealth);
		if (bHasItems)
		{
			PawnSync->ApplyItems(Items);
		}
	}
}

void UOnlinePlaySubsystem::SendMove(double Now)
{
	const APawn* Pawn = PawnSync->GetPawn();
	if (!Pawn || bDead)
	{
		return;
	}
	const FVector Location = Pawn->GetActorLocation();
	const FVector Velocity = Pawn->GetVelocity();
	const float Yaw = static_cast<float>(Pawn->GetActorRotation().Yaw);
	const bool bMoved = FVector::DistSquared(Location, LastSentLocation) > 1.0
		|| FMath::Abs(FMath::FindDeltaAngleDegrees(Yaw, LastSentYaw)) > 1.0f;
	if (!bMoved && !bForceMove && Now - LastSentMove < IdleMoveInterval)
	{
		return;
	}
	bForceMove = false;
	LastSentMove = Now;
	LastSentLocation = Location;
	LastSentYaw = Yaw;
	Send(TEXT("move"), [&](FJsonObject& Message)
	{
		Message.SetNumberField(TEXT("e"), Epoch);
		Message.SetNumberField(TEXT("x"), Location.X);
		Message.SetNumberField(TEXT("y"), Location.Y);
		Message.SetNumberField(TEXT("z"), Location.Z);
		Message.SetNumberField(TEXT("yaw"), Yaw);
		Message.SetNumberField(TEXT("vx"), Velocity.X);
		Message.SetNumberField(TEXT("vy"), Velocity.Y);
		Message.SetNumberField(TEXT("vz"), Velocity.Z);
	});
}

void UOnlinePlaySubsystem::ReportLocalChanges()
{
	if (!PawnSync->GetPawn())
	{
		return;
	}
	const double Damage = PawnSync->TakeLocalDamage();
	if (Damage > 0.0 && !bDead)
	{
		Send(TEXT("hurt"), [&](FJsonObject& Message) { Message.SetNumberField(TEXT("amount"), Damage); });
	}

	// Until the server's list arrives there is nothing to compare with.
	if (!bHasItems)
	{
		return;
	}
	const FOnlineItemChanges Changes = PawnSync->TakeItemChanges();
	if (Changes.IsEmpty())
	{
		return;
	}
	++ItemReport;
	if (Changes.bUsed && Changes.Gained.IsEmpty() && Changes.Lost.Num() == 1 && Changes.Lost.CreateConstIterator().Value() == 1)
	{
		const FString Item = Changes.Lost.CreateConstIterator().Key();
		Send(TEXT("use_item"), [&](FJsonObject& Message)
		{
			Message.SetNumberField(TEXT("n"), ItemReport);
			Message.SetStringField(TEXT("item"), Item);
		});
		return;
	}
	const auto ToJson = [](const TMap<FString, int32>& Quantities)
	{
		TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
		for (const TPair<FString, int32>& Pair : Quantities)
		{
			Object->SetNumberField(Pair.Key, Pair.Value);
		}
		return Object;
	};
	Send(TEXT("items_changed"), [&](FJsonObject& Message)
	{
		Message.SetNumberField(TEXT("n"), ItemReport);
		Message.SetObjectField(TEXT("gained"), ToJson(Changes.Gained));
		Message.SetObjectField(TEXT("lost"), ToJson(Changes.Lost));
	});
}

void UOnlinePlaySubsystem::Notify(const FString& Text, float Seconds) const
{
	UE_LOG(LogProjectOnlinePlay, Log, TEXT("%s"), *Text);
	if (const TSharedPtr<IMindService> Mind = FProjectServiceLocator::Resolve<IMindService>())
	{
		Mind->PushSystemThought(FText::FromString(Text), Seconds);
	}
}

// Requests

void UOnlinePlaySubsystem::Send(const TCHAR* Type, TFunctionRef<void(FJsonObject&)> Fill)
{
	if (!Socket || !Socket->IsConnected())
	{
		return;
	}
	const TSharedRef<FJsonObject> Message = MakeShared<FJsonObject>();
	Message->SetStringField(TEXT("t"), Type);
	Fill(*Message);
	FString Text;
	const auto Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Text);
	FJsonSerializer::Serialize(Message, Writer);
	Socket->Send(Text);
}

void UOnlinePlaySubsystem::Send(const TCHAR* Type)
{
	Send(Type, [](FJsonObject&) {});
}

void UOnlinePlaySubsystem::SendNamed(const TCHAR* Type, const FString& Name)
{
	Send(Type, [&](FJsonObject& Message) { Message.SetStringField(TEXT("name"), Name); });
}

void UOnlinePlaySubsystem::Attack()
{
	const APawn* Pawn = PawnSync->GetPawn();
	if (State != EOnlinePlayState::Online || !Pawn || bDead)
	{
		return;
	}
	// The server aims from the last position it knows, so send the newest first.
	bForceMove = true;
	SendMove(FPlatformTime::Seconds());
	const double Yaw = Pawn->GetControlRotation().Yaw;
	const FString Weapon = PawnSync->GetHeldItem();
	Send(TEXT("attack"), [&](FJsonObject& Message)
	{
		Message.SetNumberField(TEXT("yaw"), Yaw);
		Message.SetStringField(TEXT("weapon"), Weapon);
	});
}

void UOnlinePlaySubsystem::LootNearest()
{
	const APawn* Pawn = PawnSync->GetPawn();
	if (State != EOnlinePlayState::Online || !Pawn)
	{
		return;
	}
	int32 Nearest = 0;
	double NearestDistance = TNumericLimits<double>::Max();
	for (const TPair<int32, FLootBag>& Pair : LootBags)
	{
		const double Distance = FVector::Dist(Pawn->GetActorLocation(), Pair.Value.Location);
		if (Distance < NearestDistance)
		{
			Nearest = Pair.Key;
			NearestDistance = Distance;
		}
	}
	if (Nearest != 0)
	{
		Send(TEXT("loot"), [&](FJsonObject& Message) { Message.SetNumberField(TEXT("bag"), Nearest); });
	}
}

void UOnlinePlaySubsystem::AddFriend(const FString& Name)
{
	SendNamed(TEXT("friend_add"), Name.TrimStartAndEnd());
}

void UOnlinePlaySubsystem::ReplyToFriend(const FString& Name, bool bAccept)
{
	Send(TEXT("friend_reply"), [&](FJsonObject& Message)
	{
		Message.SetStringField(TEXT("name"), Name);
		Message.SetBoolField(TEXT("accept"), bAccept);
	});
}

void UOnlinePlaySubsystem::RemoveFriend(const FString& Name)
{
	SendNamed(TEXT("friend_remove"), Name);
}

void UOnlinePlaySubsystem::RequestTeleport(const FString& Name)
{
	SendNamed(TEXT("tp_request"), Name);
}

void UOnlinePlaySubsystem::ReplyToTeleport(const FString& Name, bool bAccept)
{
	Send(TEXT("tp_reply"), [&](FJsonObject& Message)
	{
		Message.SetStringField(TEXT("name"), Name);
		Message.SetBoolField(TEXT("accept"), bAccept);
	});
}

bool UOnlinePlaySubsystem::ReplyToLatestTeleport(bool bAccept)
{
	if (TeleportRequests.IsEmpty())
	{
		return false;
	}
	ReplyToTeleport(TeleportRequests.Last(), bAccept);
	return true;
}

void UOnlinePlaySubsystem::CreateMatch(const FString& Kind, const FString& Course)
{
	Send(TEXT("match_create"), [&](FJsonObject& Message)
	{
		Message.SetStringField(TEXT("kind"), Kind);
		Message.SetStringField(TEXT("course"), Course);
	});
}

void UOnlinePlaySubsystem::JoinMatch(int32 Id)
{
	Send(TEXT("match_join"), [&](FJsonObject& Message) { Message.SetNumberField(TEXT("id"), Id); });
}

void UOnlinePlaySubsystem::StartMatch()
{
	Send(TEXT("match_start"));
}

void UOnlinePlaySubsystem::LeaveMatch()
{
	Send(TEXT("match_leave"));
}

void UOnlinePlaySubsystem::ClaimDailyBonus()
{
	Send(TEXT("daily_claim"));
}

void UOnlinePlaySubsystem::RequestLeaderboard(const FString& BoardId)
{
	Send(TEXT("leaderboard"), [&](FJsonObject& Message) { Message.SetStringField(TEXT("board"), BoardId); });
}
