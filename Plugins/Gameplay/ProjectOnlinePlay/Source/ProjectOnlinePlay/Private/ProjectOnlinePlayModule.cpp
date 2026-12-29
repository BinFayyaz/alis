// Copyright ALIS. All Rights Reserved.
// License terms: see repository root LICENSE.

#include "ProjectOnlinePlayModule.h"

#include "ProjectServiceLocator.h"
#include "Services/IOnlinePlayService.h"

DEFINE_LOG_CATEGORY(LogProjectOnlinePlay);

class FOnlinePlayServiceImpl final : public IOnlinePlayService
{
public:
	virtual bool OwnsPlayerDeath() const override { return bOwnsPlayerDeath; }

	bool bOwnsPlayerDeath = false;
};

TSharedPtr<FOnlinePlayServiceImpl> FProjectOnlinePlayModule::Service;

void FProjectOnlinePlayModule::StartupModule()
{
	Service = MakeShared<FOnlinePlayServiceImpl>();
	FProjectServiceLocator::Register<IOnlinePlayService>(StaticCastSharedPtr<IOnlinePlayService>(Service));
}

void FProjectOnlinePlayModule::ShutdownModule()
{
	FProjectServiceLocator::Unregister<IOnlinePlayService>();
	Service.Reset();
}

void FProjectOnlinePlayModule::SetOwnsPlayerDeath(bool bOwns)
{
	if (Service)
	{
		Service->bOwnsPlayerDeath = bOwns;
	}
}

IMPLEMENT_MODULE(FProjectOnlinePlayModule, ProjectOnlinePlay)
