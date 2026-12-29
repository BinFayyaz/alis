// Copyright ALIS. All Rights Reserved.
// License terms: see repository root LICENSE.
// Server messages for UOnlinePlaySubsystem.

#include "OnlinePlaySubsystem.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/PlatformTime.h"
#include "IWebSocket.h"
#include "Interfaces/IDefinitionIdProvider.h"
#include "OnlineMarker.h"
#include "OnlinePawnSync.h"
#include "OnlineRemotePlayer.h"
#include "ProjectOnlinePlayModule.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
int32 ReadInt(const FJsonObject& Object, const TCHAR* Key)
{
	int32 Value = 0;
	Object.TryGetNumberField(Key, Value);
	return Value;
}

double ReadNumber(const FJsonObject& Object, const TCHAR* Key)
{
	double Value = 0.0;
	Object.TryGetNumberField(Key, Value);
	return Value;
}

FString ReadText(const FJsonObject& Object, const TCHAR* Key)
{
	FString Value;
	Object.TryGetStringField(Key, Value);
	return Value;
}

bool ReadFlag(const FJsonObject& Object, const TCHAR* Key)
{
	bool bValue = false;
	Object.TryGetBoolField(Key, bValue);
	return bValue;
}

FVector ReadLocation(const FJsonObject& Object)
{
	return FVector(ReadNumber(Object, TEXT("x")), ReadNumber(Object, TEXT("y")), ReadNumber(Object, TEXT("z")));
}

TArray<FString> ReadTexts(const FJsonObject& Object, const TCHAR* Key)
{
	TArray<FString> Values;
	Object.TryGetStringArrayField(Key, Values);
	return Values;
}

/** Call Visit for each object in an array field. */
void ForEachObject(const FJsonObject& Object, const TCHAR* Key, TFunctionRef<void(const FJsonObject&)> Visit)
{
	const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
	if (Object.TryGetArrayField(Key, Values))
	{
		for (const TSharedPtr<FJsonValue>& Value : *Values)
		{
			const TSharedPtr<FJsonObject>* Entry = nullptr;
			if (Value && Value->TryGetObject(Entry))
			{
				Visit(**Entry);
			}
		}
	}
}

TMap<FString, int32> ReadQuantities(const FJsonObject& Object, const TCHAR* Key)
{
	TMap<FString, int32> Quantities;
	const TSharedPtr<FJsonObject>* Entries = nullptr;
	if (Object.TryGetObjectField(Key, Entries))
	{
		for (const auto& Pair : (*Entries)->Values)
		{
			int32 Quantity = 0;
			if (Pair.Value && Pair.Value->TryGetNumber(Quantity))
			{
				Quantities.Add(FString(*Pair.Key), Quantity);
			}
		}
	}
	return Quantities;
}

FString DescribeItems(const TMap<FString, int32>& Quantities)
{
	TArray<FString> Parts;
	for (const TPair<FString, int32>& Pair : Quantities)
	{
		// "BraisedBeans" reads as "Braised Beans".
		Parts.Add(FString::Printf(TEXT("%d x %s"), Pair.Value, *FName::NameToDisplayString(Pair.Key, false)));
	}
	return FString::Join(Parts, TEXT(", "));
}

FString DescribeTime(int32 Milliseconds)
{
	return FString::Printf(TEXT("%d:%06.3f"), Milliseconds / 60000, (Milliseconds % 60000) / 1000.0);
}
}

void UOnlinePlaySubsystem::HandleText(const FString& Text)
{
	TSharedPtr<FJsonObject> Message;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Message) || !Message)
	{
		UE_LOG(LogProjectOnlinePlay, Warning, TEXT("The server sent a message that is not JSON."));
		return;
	}
	// Unknown types are skipped so an older game can join a newer server.
	if (const FMessageHandler* Handler = Handlers.Find(ReadText(*Message, TEXT("t"))))
	{
		(this->**Handler)(*Message);
	}
}

// Session

void UOnlinePlaySubsystem::OnWelcome(const FJsonObject& Message)
{
	LocalId = ReadInt(Message, TEXT("id"));
	PlayerName = ReadText(Message, TEXT("name"));
	SendInterval = 1.0 / FMath::Clamp(ReadNumber(Message, TEXT("tick_rate")), 1.0, 60.0);
	GroundSpeed = ReadNumber(Message, TEXT("ground_speed"));
	Health = ReadNumber(Message, TEXT("health"));
	MaxHealth = ReadNumber(Message, TEXT("max_health"));
	Courses = ReadTexts(Message, TEXT("courses"));
	PawnSync->SetCatalog(TSet<FString>(ReadTexts(Message, TEXT("catalog"))));
	Boards.Reset();
	ForEachObject(Message, TEXT("boards"), [this](const FJsonObject& Entry)
	{
		Boards.Add({ReadText(Entry, TEXT("id")), ReadText(Entry, TEXT("title")), ReadFlag(Entry, TEXT("time"))});
	});

	const FString Token = ReadText(Message, TEXT("token"));
	if (!Token.IsEmpty())
	{
		SaveToken(Token);
	}
	bForceMove = true;
	SetState(EOnlinePlayState::Online, FString::Printf(TEXT("Online as %s"), *PlayerName));
	Notify(TEXT("You are online. Press O for friends, games and rewards."));
}

void UOnlinePlaySubsystem::OnError(const FJsonObject& Message)
{
	const FString Text = ReadText(Message, TEXT("text"));
	if (ReadText(Message, TEXT("for")) != TEXT("hello"))
	{
		Notify(Text);
		return;
	}
	// The server refused to let us in. Trying again would only repeat it.
	if (ReadText(Message, TEXT("code")) == TEXT("bad_token"))
	{
		SaveToken(FString());
	}
	bWantsOnline = false;
	SetState(EOnlinePlayState::Offline, Text);
}

void UOnlinePlaySubsystem::OnNotice(const FJsonObject& Message)
{
	Notify(ReadText(Message, TEXT("text")));
}

// Other players

void UOnlinePlaySubsystem::OnPlayer(const FJsonObject& Message)
{
	UWorld* World = SessionWorld.Get();
	const APawn* Pawn = PawnSync->GetPawn();
	if (!World)
	{
		return;
	}
	AOnlineRemotePlayer* Remote = World->SpawnActor<AOnlineRemotePlayer>();
	if (!Remote)
	{
		return;
	}
	FPrimaryAssetId CharacterId(FPrimaryAssetType(TEXT("ObjectDefinition")), FName(TEXT("Hero")));
	if (Pawn && Pawn->GetClass()->ImplementsInterface(UDefinitionIdProvider::StaticClass()))
	{
		const FPrimaryAssetId Own = IDefinitionIdProvider::Execute_GetObjectDefinitionId(Pawn);
		CharacterId = Own.IsValid() ? Own : CharacterId;
	}
	Remote->Setup(ReadText(Message, TEXT("name")), CharacterId);
	RemotePlayers.Add(ReadInt(Message, TEXT("id")), Remote);
}

void UOnlinePlaySubsystem::OnGone(const FJsonObject& Message)
{
	TWeakObjectPtr<AOnlineRemotePlayer> Remote;
	if (RemotePlayers.RemoveAndCopyValue(ReadInt(Message, TEXT("id")), Remote) && Remote.IsValid())
	{
		Remote->Destroy();
	}
}

void UOnlinePlaySubsystem::OnStateUpdate(const FJsonObject& Message)
{
	const TArray<TSharedPtr<FJsonValue>>* Rows = nullptr;
	if (!Message.TryGetArrayField(TEXT("p"), Rows))
	{
		return;
	}
	const double Time = ReadNumber(Message, TEXT("ms")) / 1000.0;
	for (const TSharedPtr<FJsonValue>& RowValue : *Rows)
	{
		// id, x, y, z, yaw, vx, vy, vz, health, dead
		const TArray<TSharedPtr<FJsonValue>>* Row = nullptr;
		if (!RowValue || !RowValue->TryGetArray(Row) || Row->Num() < 10)
		{
			continue;
		}
		const auto Number = [Row](int32 Index) { return (*Row)[Index]->AsNumber(); };
		const TWeakObjectPtr<AOnlineRemotePlayer>* Remote = RemotePlayers.Find(static_cast<int32>(Number(0)));
		if (Remote && Remote->IsValid())
		{
			FOnlineSample Sample;
			Sample.Time = Time;
			Sample.Location = FVector(Number(1), Number(2), Number(3));
			Sample.Yaw = static_cast<float>(Number(4));
			Sample.Velocity = FVector(Number(5), Number(6), Number(7));
			(*Remote)->AddSample(Sample, static_cast<int32>(Number(8)), Number(9) != 0.0);
		}
	}
}

// Local player

void UOnlinePlaySubsystem::OnPlace(const FJsonObject& Message)
{
	Epoch = ReadNumber(Message, TEXT("e"));
	const FString Reason = ReadText(Message, TEXT("reason"));
	if (!PawnSync->GetPawn())
	{
		if (const UWorld* World = SessionWorld.Get())
		{
			const APlayerController* Controller = World->GetFirstPlayerController();
			FollowPawn(Controller ? Controller->GetPawn() : nullptr);
		}
	}
	PawnSync->Place(ReadLocation(Message), static_cast<float>(ReadNumber(Message, TEXT("yaw"))), ReadFlag(Message, TEXT("ground")));
	if (Reason == TEXT("respawn"))
	{
		bDead = false;
		PawnSync->RestoreVitals();
	}
	bForceMove = true;
}

void UOnlinePlaySubsystem::OnHealth(const FJsonObject& Message)
{
	// Keep damage that happened here since the last report from being erased.
	ReportLocalChanges();
	Health = ReadNumber(Message, TEXT("health"));
	PawnSync->ApplyHealth(Health, MaxHealth);
}

void UOnlinePlaySubsystem::OnDeath(const FJsonObject& Message)
{
	const FString Victim = ReadText(Message, TEXT("victim"));
	const FString Killer = ReadText(Message, TEXT("killer"));
	if (ReadInt(Message, TEXT("id")) == LocalId)
	{
		bDead = true;
		const int32 Seconds = ReadInt(Message, TEXT("respawn_in"));
		Notify(Killer.IsEmpty()
			? FString::Printf(TEXT("You died. Back in %d seconds."), Seconds)
			: FString::Printf(TEXT("%s killed you. Back in %d seconds."), *Killer, Seconds));
	}
	else if (!Killer.IsEmpty())
	{
		Notify(FString::Printf(TEXT("%s killed %s."), *Killer, *Victim));
	}
}

void UOnlinePlaySubsystem::OnItems(const FJsonObject& Message)
{
	if (bHasItems)
	{
		ReportLocalChanges();
	}
	// A list older than our newest report would undo it. Its successor is on the way.
	if (ReadInt(Message, TEXT("ack")) != ItemReport)
	{
		return;
	}
	Items = ReadQuantities(Message, TEXT("items"));
	bHasItems = true;
	PawnSync->ApplyItems(Items);
}

void UOnlinePlaySubsystem::OnBag(const FJsonObject& Message)
{
	const int32 Id = ReadInt(Message, TEXT("id"));
	FLootBag& Bag = LootBags.FindOrAdd(Id);
	Bag.Location = ReadLocation(Message);
	UWorld* World = SessionWorld.Get();
	if (!Bag.Marker.IsValid() && World)
	{
		Bag.Marker = World->SpawnActor<AOnlineMarker>(Bag.Location - FVector(0.0, 0.0, 70.0), FRotator::ZeroRotator);
		if (Bag.Marker.IsValid())
		{
			Bag.Marker->Setup(FText::FromString(FString::Printf(
				TEXT("%s's items - press G"), *ReadText(Message, TEXT("owner")))), FVector2D(60.0, 40.0));
		}
	}
}

void UOnlinePlaySubsystem::OnBagGone(const FJsonObject& Message)
{
	FLootBag Bag;
	if (LootBags.RemoveAndCopyValue(ReadInt(Message, TEXT("id")), Bag) && Bag.Marker.IsValid())
	{
		Bag.Marker->Destroy();
	}
}

void UOnlinePlaySubsystem::OnLooted(const FJsonObject& Message)
{
	Notify(FString::Printf(TEXT("You took %s from %s."),
		*DescribeItems(ReadQuantities(Message, TEXT("items"))), *ReadText(Message, TEXT("owner"))));
}

// Friends and teleport

void UOnlinePlaySubsystem::OnFriends(const FJsonObject& Message)
{
	Friends.Reset();
	ForEachObject(Message, TEXT("friends"), [this](const FJsonObject& Entry)
	{
		Friends.Add({ReadText(Entry, TEXT("name")), ReadFlag(Entry, TEXT("online")), ReadFlag(Entry, TEXT("same_world"))});
	});
	const TArray<FString> Incoming = ReadTexts(Message, TEXT("incoming"));
	for (const FString& Name : Incoming)
	{
		if (!FriendRequests.Contains(Name))
		{
			Notify(FString::Printf(TEXT("%s wants to be your friend. Press O to answer."), *Name));
		}
	}
	FriendRequests = Incoming;
	OnChanged.Broadcast();
}

void UOnlinePlaySubsystem::OnTeleportRequest(const FJsonObject& Message)
{
	const FString From = ReadText(Message, TEXT("from"));
	TeleportRequests.Remove(From);
	TeleportRequests.Add(From);
	Notify(FString::Printf(TEXT("%s wants to teleport to you. Y - accept, N - refuse."), *From), 10.0f);
	OnChanged.Broadcast();
}

void UOnlinePlaySubsystem::OnTeleportClosed(const FJsonObject& Message)
{
	const FString Name = ReadText(Message, TEXT("name"));
	const FString Result = ReadText(Message, TEXT("result"));
	const bool bIncoming = TeleportRequests.Remove(Name) > 0;
	if (!bIncoming && Result == TEXT("declined"))
	{
		Notify(FString::Printf(TEXT("%s refused your teleport."), *Name));
	}
	else if (!bIncoming && Result == TEXT("expired"))
	{
		Notify(FString::Printf(TEXT("%s did not answer your teleport."), *Name));
	}
	OnChanged.Broadcast();
}

// Minigames

void UOnlinePlaySubsystem::OnMatches(const FJsonObject& Message)
{
	OpenMatches.Reset();
	ForEachObject(Message, TEXT("matches"), [this](const FJsonObject& Entry)
	{
		OpenMatches.Add({ReadInt(Entry, TEXT("id")), ReadText(Entry, TEXT("kind")), ReadText(Entry, TEXT("course")),
			ReadText(Entry, TEXT("host")), ReadInt(Entry, TEXT("players"))});
	});
	OnChanged.Broadcast();
}

void UOnlinePlaySubsystem::OnMatch(const FJsonObject& Message)
{
	const int32 Id = ReadInt(Message, TEXT("id"));
	const FString Phase = ReadText(Message, TEXT("phase"));
	if (Match.Id != Id)
	{
		Match = FOnlineMatch();
		Match.Id = Id;
	}
	const bool bNewPhase = Match.Phase != Phase;
	Match.Kind = ReadText(Message, TEXT("kind"));
	Match.Course = ReadText(Message, TEXT("course"));
	Match.Phase = Phase;
	Match.Host = ReadText(Message, TEXT("host"));
	Match.EndsAtSeconds = FPlatformTime::Seconds() + ReadInt(Message, TEXT("seconds"));
	Match.Players = ReadTexts(Message, TEXT("players"));

	Match.Checkpoints.Reset();
	const TArray<TSharedPtr<FJsonValue>>* Points = nullptr;
	if (Message.TryGetArrayField(TEXT("checkpoints"), Points))
	{
		for (const TSharedPtr<FJsonValue>& PointValue : *Points)
		{
			const TArray<TSharedPtr<FJsonValue>>* Point = nullptr;
			if (PointValue && PointValue->TryGetArray(Point) && Point->Num() == 3)
			{
				Match.Checkpoints.Add(FVector((*Point)[0]->AsNumber(), (*Point)[1]->AsNumber(), (*Point)[2]->AsNumber()));
			}
		}
	}
	if (bNewPhase && Phase == TEXT("countdown"))
	{
		Notify(FString::Printf(TEXT("The %s starts in %d seconds."), *Match.Kind, ReadInt(Message, TEXT("seconds"))));
	}
	else if (bNewPhase && Phase == TEXT("running"))
	{
		Notify(TEXT("Go!"));
	}
	UpdateCheckpointMarker();
	OnChanged.Broadcast();
}

void UOnlinePlaySubsystem::OnMatchLeft(const FJsonObject& Message)
{
	Match = FOnlineMatch();
	bDead = false;
	UpdateCheckpointMarker();
	OnChanged.Broadcast();
}

void UOnlinePlaySubsystem::OnMatchOver(const FJsonObject& Message)
{
	// Id zero means no longer in a match; the result lines stay on the panel.
	FOnlineMatch Finished;
	Finished.Kind = ReadText(Message, TEXT("kind"));
	Finished.Course = ReadText(Message, TEXT("course"));
	ForEachObject(Message, TEXT("results"), [&](const FJsonObject& Entry)
	{
		const int32 Place = ReadInt(Entry, TEXT("place"));
		const FString Name = ReadText(Entry, TEXT("name"));
		FString Line;
		if (Finished.Kind == TEXT("race"))
		{
			Line = Place > 0
				? FString::Printf(TEXT("%d. %s  %s"), Place, *Name, *DescribeTime(ReadInt(Entry, TEXT("ms"))))
				: FString::Printf(TEXT("-  %s  did not finish"), *Name);
		}
		else
		{
			Line = FString::Printf(TEXT("%d. %s  %d kills, %d deaths"),
				Place, *Name, ReadInt(Entry, TEXT("kills")), ReadInt(Entry, TEXT("deaths")));
		}
		if (Name == PlayerName)
		{
			Notify(FString::Printf(TEXT("The %s is over: %s"), *Finished.Kind, *Line), 6.0f);
		}
		Finished.Lines.Add(Line);
	});
	Match = Finished;
	bDead = false;
	UpdateCheckpointMarker();
	OnChanged.Broadcast();
}

void UOnlinePlaySubsystem::OnCheckpoint(const FJsonObject& Message)
{
	const FString Line = FString::Printf(TEXT("%s  %d/%d  %s"), *ReadText(Message, TEXT("name")),
		ReadInt(Message, TEXT("passed")), ReadInt(Message, TEXT("total")), *DescribeTime(ReadInt(Message, TEXT("ms"))));
	if (ReadInt(Message, TEXT("id")) == LocalId)
	{
		Match.PassedCheckpoints = ReadInt(Message, TEXT("passed"));
		Notify(Line, 2.0f);
		UpdateCheckpointMarker();
	}
	Match.Lines.Add(Line);
	OnChanged.Broadcast();
}

void UOnlinePlaySubsystem::OnScore(const FJsonObject& Message)
{
	Match.Lines.Reset();
	ForEachObject(Message, TEXT("rows"), [this](const FJsonObject& Entry)
	{
		Match.Lines.Add(FString::Printf(TEXT("%s  %d kills, %d deaths"), *ReadText(Entry, TEXT("name")),
			ReadInt(Entry, TEXT("kills")), ReadInt(Entry, TEXT("deaths"))));
	});
	OnChanged.Broadcast();
}

void UOnlinePlaySubsystem::UpdateCheckpointMarker()
{
	if (AOnlineMarker* Old = CheckpointMarker.Get())
	{
		Old->Destroy();
	}
	CheckpointMarker.Reset();
	UWorld* World = SessionWorld.Get();
	if (World && Match.Id != 0 && Match.Phase != TEXT("lobby") && Match.Checkpoints.IsValidIndex(Match.PassedCheckpoints))
	{
		CheckpointMarker = World->SpawnActor<AOnlineMarker>(Match.Checkpoints[Match.PassedCheckpoints], FRotator::ZeroRotator);
		if (CheckpointMarker.IsValid())
		{
			// Tall, because the ground there may be higher or lower than the start.
			CheckpointMarker->Setup(FText::FromString(FString::Printf(TEXT("Checkpoint %d of %d"),
				Match.PassedCheckpoints + 1, Match.Checkpoints.Num())), FVector2D(100.0, 8000.0));
		}
	}
}

// Rewards

void UOnlinePlaySubsystem::OnLeaderboard(const FJsonObject& Message)
{
	ShownBoard = {ReadText(Message, TEXT("id")), ReadText(Message, TEXT("title")), ReadFlag(Message, TEXT("time"))};
	BoardRows.Reset();
	ForEachObject(Message, TEXT("rows"), [this](const FJsonObject& Entry)
	{
		BoardRows.Add({ReadInt(Entry, TEXT("rank")), ReadText(Entry, TEXT("name")),
			static_cast<int64>(ReadNumber(Entry, TEXT("value")))});
	});
	OnChanged.Broadcast();
}

void UOnlinePlaySubsystem::OnDaily(const FJsonObject& Message)
{
	bDailyAvailable = ReadFlag(Message, TEXT("available"));
	DailyStreak = ReadInt(Message, TEXT("streak"));
	if (bDailyAvailable)
	{
		Notify(TEXT("Your daily bonus is ready. Press O to take it."), 6.0f);
	}
	OnChanged.Broadcast();
}

void UOnlinePlaySubsystem::OnReward(const FJsonObject& Message)
{
	LastReward = DescribeItems(ReadQuantities(Message, TEXT("items")));
	const FString Rare = ReadText(Message, TEXT("rare"));
	if (!Rare.IsEmpty())
	{
		LastReward += FString::Printf(TEXT(" - rare drop: %s!"), *FName::NameToDisplayString(Rare, false));
	}
	Notify(FString::Printf(TEXT("You received %s"), *LastReward), 6.0f);
	OnChanged.Broadcast();
}
