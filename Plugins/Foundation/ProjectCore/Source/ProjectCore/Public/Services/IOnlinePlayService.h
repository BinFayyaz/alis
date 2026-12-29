// Copyright ALIS. All Rights Reserved.
// License terms: see repository root LICENSE.

#pragma once

#include "CoreMinimal.h"

/**
 * What offline game rules need to know about online play.
 * Registered by ProjectOnlinePlay while its module is loaded.
 */
class PROJECTCORE_API IOnlinePlayService
{
protected:
	IOnlinePlayService();

public:
	virtual ~IOnlinePlayService();

	static FName ServiceKey();

	/** True while the online server decides death and respawn, so the map must not reload. */
	virtual bool OwnsPlayerDeath() const = 0;
};
