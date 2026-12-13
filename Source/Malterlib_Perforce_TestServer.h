// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#include <Mib/Concurrency/ConcurrencyManager>
#include <Mib/Encoding/Json>
#include <Mib/Process/ProcessLaunchActor>

#include "Malterlib_Perforce_Wrapper.h"

namespace NMib::NPerforce
{
	// A throwaway p4d on 127.0.0.1 over a fixture directory. Its sessions set their port, user, client, host, charset, tickets,
	// enviro and ignore files and P4CLIENTPATH, read no P4CONFIG files and no P4PASSWD, so ambient P4 settings don't change them.
	struct CPerforceTestServer : public NConcurrency::CActor
	{
		struct CFile
		{
			NStr::CStr m_Path; // Relative to the stream
			NStr::CStr m_Contents;
		};

		static NStr::CStr fs_FindServerExecutable(NStr::CStr const &_Name = "p4d");
		static NStr::CStr fs_WorkspaceText(NStr::CStr const &_Text);

		NConcurrency::TCFuture<void> f_Start(NStr::CStr _Root, NStr::CStr _User);
		NConcurrency::TCFuture<void> f_StartUnicode(NStr::CStr _Root, NStr::CStr _User);
		NConcurrency::TCFuture<void> f_StartCaseInsensitive(NStr::CStr _Root, NStr::CStr _User);
		NConcurrency::TCFuture<NStr::CStr> f_GetPort();

		NConcurrency::TCFuture<void> f_CreateStreamDepot(NStr::CStr _Depot);
		NConcurrency::TCFuture<void> f_CreateMainlineStream(NStr::CStr _Stream);
		NConcurrency::TCFuture<void> f_CreateTemplateClient(NStr::CStr _Name, NStr::CStr _Stream);
		NConcurrency::TCFuture<void> f_CreateClient(NStr::CStr _Name, NStr::CStr _Stream, NStr::CStr _Root);
		NConcurrency::TCFuture<int64> f_SubmitFiles(NStr::CStr _Stream, NContainer::TCVector<CFile> _Files, NStr::CStr _Description);
		NConcurrency::TCFuture<void> f_SetUserPassword(NStr::CStr _Password);
		NConcurrency::TCFuture<void> f_SetConfigurable(NStr::CStr _Name, NStr::CStr _Value);
		NConcurrency::TCFuture<void> f_SetCounter(NStr::CStr _Name, NStr::CStr _Value);
		NConcurrency::TCFuture<CPerforceClient::CConnectionInfo> f_GetConnectionInfo(NStr::CStr _Client);
		NConcurrency::TCFuture<NEncoding::CJsonSorted> f_GetClientSpec(NStr::CStr _ClientName);

	private:
		NConcurrency::TCFuture<void> fp_Destroy() override;

		NConcurrency::TCFuture<void> fp_Start(NStr::CStr _Root, NStr::CStr _User, bool _bUnicode, bool _bCaseInsensitive);
		NConcurrency::TCFuture<bool> fp_LaunchServer(NStr::CStr _Port);
		NConcurrency::TCFuture<bool> fp_LaunchServerOnFreePort(uint32 _Hash);
		NConcurrency::TCFuture<void> fp_StopServer();

		NStr::CStr mp_FixtureRoot;
		NStr::CStr mp_ServerRoot;
		NStr::CStr mp_ServerID;
		NStr::CStr mp_ServerExecutable;
		NContainer::TCVector<NStr::CStr> mp_ServerOptions; // Options passed to each p4d launch, including restarts
		NStr::CStr mp_Port;
		NStr::CStr mp_User;
		NStr::CStr mp_Password;
		umint mp_nSubmitWorkspaces = 0;
		NConcurrency::TCActor<NProcess::CProcessLaunchActor> mp_LaunchActor;
		NConcurrency::CActorSubscription mp_LaunchSubscription;
	};
}
