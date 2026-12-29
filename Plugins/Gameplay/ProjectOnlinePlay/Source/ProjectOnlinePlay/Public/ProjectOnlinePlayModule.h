// Copyright ALIS. All Rights Reserved.
// License terms: see repository root LICENSE.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"

class FOnlinePlayServiceImpl;

PROJECTONLINEPLAY_API DECLARE_LOG_CATEGORY_EXTERN(LogProjectOnlinePlay, Log, All);

class FProjectOnlinePlayModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

	/** Written by the online subsystem, read by game modes through IOnlinePlayService. */
	static void SetOwnsPlayerDeath(bool bOwns);

private:
	static TSharedPtr<FOnlinePlayServiceImpl> Service;
};
