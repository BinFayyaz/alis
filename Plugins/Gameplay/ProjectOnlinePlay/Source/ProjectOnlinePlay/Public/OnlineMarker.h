// Copyright ALIS. All Rights Reserved.
// License terms: see repository root LICENSE.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "OnlineMarker.generated.h"

class UStaticMeshComponent;
class UTextRenderComponent;

/** A labelled shape for dropped loot and race checkpoints. Purely visual. */
UCLASS(NotPlaceable, Transient)
class PROJECTONLINEPLAY_API AOnlineMarker : public AActor
{
	GENERATED_BODY()

public:
	AOnlineMarker();

	/** SizeCm is the width and height of the shape. */
	void Setup(const FText& Text, const FVector2D& SizeCm);

	virtual void Tick(float DeltaSeconds) override;

private:
	UPROPERTY(VisibleAnywhere, Category = "Online")
	TObjectPtr<UStaticMeshComponent> Shape;

	UPROPERTY(VisibleAnywhere, Category = "Online")
	TObjectPtr<UTextRenderComponent> Label;
};
