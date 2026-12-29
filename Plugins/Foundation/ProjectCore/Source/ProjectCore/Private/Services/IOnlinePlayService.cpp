// Copyright ALIS. All Rights Reserved.
// License terms: see repository root LICENSE.

#include "Services/IOnlinePlayService.h"

IOnlinePlayService::IOnlinePlayService() = default;
IOnlinePlayService::~IOnlinePlayService() = default;

FName IOnlinePlayService::ServiceKey()
{
	static FName Key(TEXT("IOnlinePlayService"));
	return Key;
}
