// Copyright ALIS. All Rights Reserved.
// License terms: see repository root LICENSE.

#include "OnlineRemotePlayer.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/TextRenderComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Controller.h"
#include "GameFramework/PlayerController.h"
#include "HAL/PlatformTime.h"
#include "ProjectOnlinePlayModule.h"
#include "ProjectServiceLocator.h"
#include "Services/IObjectSpawnService.h"

namespace
{
constexpr double DrawDelay = 0.1;
constexpr double MaxExtrapolation = 0.1;
/** The server sends nothing for a player who stands still. */
constexpr double IdleGap = 0.15;
constexpr double ServerInterval = 0.05;
constexpr double TeleportDistance = 5000.0;
constexpr int32 MaxSamples = 40;
}

AOnlineRemotePlayer::AOnlineRemotePlayer()
{
	PrimaryActorTick.bCanEverTick = true;
	// The body reads its velocity during its own movement tick.
	PrimaryActorTick.TickGroup = TG_PrePhysics;

	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Label = CreateDefaultSubobject<UTextRenderComponent>(TEXT("Label"));
	Label->SetupAttachment(RootComponent);
	Label->SetRelativeLocation(FVector(0.0, 0.0, 120.0));
	Label->SetHorizontalAlignment(EHTA_Center);
	Label->SetWorldSize(18.0f);
	Label->SetCollisionEnabled(ECollisionEnabled::NoCollision);
}

void AOnlineRemotePlayer::Setup(const FString& InName, const FPrimaryAssetId& InCharacterId)
{
	PlayerName = InName;
	CharacterId = InCharacterId;
	UpdateLabel();
}

void AOnlineRemotePlayer::AddSample(const FOnlineSample& Sample, int32 InHealth, bool bInDead)
{
	ClockOffset = FMath::Min(ClockOffset, FPlatformTime::Seconds() - Sample.Time);

	if (Samples.Num() > 0)
	{
		FOnlineSample Hold = Samples.Last();
		if (Sample.Time <= Hold.Time)
		{
			return;
		}
		const bool bTeleported = FVector::Dist(Sample.Location, Hold.Location) > TeleportDistance;
		if (bTeleported)
		{
			Samples.Reset();
		}
		else if (Sample.Time - Hold.Time > IdleGap)
		{
			// Stand still until just before the move, not drift across the whole gap.
			Hold.Time = Sample.Time - ServerInterval;
			Hold.Velocity = FVector::ZeroVector;
			Samples.Add(Hold);
		}
	}
	Samples.Add(Sample);
	if (Samples.Num() > MaxSamples)
	{
		Samples.RemoveAt(0, Samples.Num() - MaxSamples);
	}

	if (Health != InHealth || bDead != bInDead)
	{
		Health = InHealth;
		bDead = bInDead;
		UpdateLabel();
	}
}

FOnlineSample AOnlineRemotePlayer::SampleAt(double Time) const
{
	if (Time <= Samples[0].Time)
	{
		return Samples[0];
	}
	for (int32 Index = 1; Index < Samples.Num(); ++Index)
	{
		const FOnlineSample& From = Samples[Index - 1];
		const FOnlineSample& To = Samples[Index];
		if (Time < To.Time)
		{
			const double Alpha = (Time - From.Time) / (To.Time - From.Time);
			FOnlineSample Result;
			Result.Time = Time;
			Result.Location = FMath::Lerp(From.Location, To.Location, Alpha);
			Result.Velocity = FMath::Lerp(From.Velocity, To.Velocity, Alpha);
			Result.Yaw = From.Yaw + FMath::FindDeltaAngleDegrees(From.Yaw, To.Yaw) * static_cast<float>(Alpha);
			return Result;
		}
	}

	// Past the newest update: carry on briefly, then stand still.
	FOnlineSample Result = Samples.Last();
	const double Ahead = Time - Result.Time;
	Result.Location += Result.Velocity * FMath::Min(Ahead, MaxExtrapolation);
	if (Ahead > IdleGap)
	{
		Result.Velocity = FVector::ZeroVector;
	}
	return Result;
}

void AOnlineRemotePlayer::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (Samples.IsEmpty())
	{
		return;
	}

	const FOnlineSample Now = SampleAt(FPlatformTime::Seconds() - ClockOffset - DrawDelay);
	SetActorLocation(Now.Location);
	TrySpawnBody();
	if (Body)
	{
		Body->SetActorHiddenInGame(bDead);
		Body->SetActorLocationAndRotation(Now.Location, FRotator(0.0, Now.Yaw, 0.0));
		if (const ACharacter* Character = Cast<ACharacter>(Body))
		{
			// Animation reads the movement component, so give it the real velocity.
			Character->GetCharacterMovement()->Velocity = Now.Velocity;
		}
	}

	if (const APlayerController* Viewer = GetWorld()->GetFirstPlayerController())
	{
		if (Viewer->PlayerCameraManager)
		{
			const FVector ToCamera = Viewer->PlayerCameraManager->GetCameraLocation() - Label->GetComponentLocation();
			Label->SetWorldRotation(ToCamera.Rotation());
		}
	}
}

void AOnlineRemotePlayer::TrySpawnBody()
{
	const double Now = FPlatformTime::Seconds();
	if (Body || !CharacterId.IsValid() || Now < NextSpawnAttempt)
	{
		return;
	}
	NextSpawnAttempt = Now + 1.0;

	const TSharedPtr<IObjectSpawnService> Spawner = FProjectServiceLocator::Resolve<IObjectSpawnService>();
	if (!Spawner)
	{
		return;
	}
	FText Error;
	Body = Spawner->SpawnFromDefinition(GetWorld(), CharacterId, GetActorTransform(), &Error);
	if (!Body)
	{
		UE_LOG(LogProjectOnlinePlay, Verbose, TEXT("No body for %s yet: %s"), *PlayerName, *Error.ToString());
		return;
	}
	Body->SetActorEnableCollision(false);
	if (const APawn* Pawn = Cast<APawn>(Body))
	{
		// Nothing in this game may drive the body except server updates.
		if (AController* Controller = Pawn->GetController())
		{
			Controller->UnPossess();
			Controller->Destroy();
		}
	}
}

void AOnlineRemotePlayer::UpdateLabel()
{
	Label->SetText(FText::FromString(bDead
		? FString::Printf(TEXT("%s (dead)"), *PlayerName)
		: FString::Printf(TEXT("%s  %d"), *PlayerName, Health)));
	Label->SetTextRenderColor(bDead ? FColor(150, 150, 150) : Health <= 30 ? FColor(230, 90, 70) : FColor::White);
}

void AOnlineRemotePlayer::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (Body)
	{
		Body->Destroy();
		Body = nullptr;
	}
	Super::EndPlay(EndPlayReason);
}
