// Copyright ALIS. All Rights Reserved.
// License terms: see repository root LICENSE.

#include "OnlineMarker.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "UObject/ConstructorHelpers.h"

AOnlineMarker::AOnlineMarker()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));

	Shape = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Shape"));
	Shape->SetupAttachment(RootComponent);
	Shape->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Shape->SetCastShadow(false);
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cylinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	if (Cylinder.Succeeded())
	{
		Shape->SetStaticMesh(Cylinder.Object);
	}

	Label = CreateDefaultSubobject<UTextRenderComponent>(TEXT("Label"));
	Label->SetupAttachment(RootComponent);
	Label->SetHorizontalAlignment(EHTA_Center);
	Label->SetWorldSize(24.0f);
	Label->SetCollisionEnabled(ECollisionEnabled::NoCollision);
}

void AOnlineMarker::Setup(const FText& Text, const FVector2D& SizeCm)
{
	// The engine cylinder is 100 cm wide and high, centred on its origin.
	Shape->SetRelativeScale3D(FVector(SizeCm.X, SizeCm.X, SizeCm.Y) / 100.0);
	Label->SetText(Text);
	Label->SetRelativeLocation(FVector(0.0, 0.0, FMath::Min(SizeCm.Y * 0.5, 200.0) + 40.0));
}

void AOnlineMarker::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const APlayerController* Viewer = GetWorld()->GetFirstPlayerController();
	if (Viewer && Viewer->PlayerCameraManager)
	{
		const FVector ToCamera = Viewer->PlayerCameraManager->GetCameraLocation() - Label->GetComponentLocation();
		Label->SetWorldRotation(ToCamera.Rotation());
	}
}
