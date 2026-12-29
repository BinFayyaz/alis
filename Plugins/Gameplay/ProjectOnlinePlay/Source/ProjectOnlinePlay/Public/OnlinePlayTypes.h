// Copyright ALIS. All Rights Reserved.
// License terms: see repository root LICENSE.

#pragma once

#include "CoreMinimal.h"

enum class EOnlinePlayState : uint8
{
	Offline,
	Connecting,
	Online
};

struct FOnlineFriend
{
	FString Name;
	bool bOnline = false;
	bool bSameWorld = false;
};

struct FOnlineMatchListing
{
	int32 Id = 0;
	FString Kind;
	FString Course;
	FString Host;
	int32 Players = 0;
};

/** The match the player is in. Id is zero when there is none. */
struct FOnlineMatch
{
	int32 Id = 0;
	FString Kind;
	FString Course;
	FString Phase;
	FString Host;
	double EndsAtSeconds = 0.0;
	TArray<FString> Players;
	TArray<FVector> Checkpoints;
	int32 PassedCheckpoints = 0;
	/** Score lines while playing and result lines afterwards. */
	TArray<FString> Lines;
};

struct FOnlineBoard
{
	FString Id;
	FString Title;
	bool bTime = false;
};

struct FOnlineBoardRow
{
	int32 Rank = 0;
	FString Name;
	int64 Value = 0;
};

/** One received position of another player. Time is the server clock in seconds. */
struct FOnlineSample
{
	double Time = 0.0;
	FVector Location = FVector::ZeroVector;
	FVector Velocity = FVector::ZeroVector;
	float Yaw = 0.0f;
};
