// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "Malterlib_Perforce_Functions.h"

#include <Mib/Process/StdIn>
#include <Mib/Process/ProcessLaunch>

namespace
{
	// Workspace roots are usually on case insensitive file systems and on Windows can use either path separator. Replacing separators keeps the length, so the index is valid for _Root
	aint fg_FindStreamPathInRoot(CStr const &_Root, CStr const &_StreamPath)
	{
#ifdef DPlatformFamily_Windows
		return _Root.f_Replace("\\", "/").f_FindReverseNoCase(_StreamPath);
#else
		return _Root.f_FindReverseNoCase(_StreamPath);
#endif
	}
}

void CPerforceFunctions::COwnedStreams::f_AddStream(CStr const &_FromStream, CStr const &_ToStream)
{
	auto Created = m_StreamMap(_FromStream);
	if (Created.f_WasCreated())
	{
		m_Streams.f_InsertFirst(fg_Tuple(_FromStream, _ToStream));
		*Created = _ToStream;
	}
	else if (*Created != _ToStream)
		DError(fg_Format("Stream ownership error for '{}'. '{}' != '{}'", _FromStream, *Created, _ToStream));
}

CPerforceFunctions::COwnedStreams CPerforceFunctions::COwnedStreams::operator += (COwnedStreams const &_Other)
{
	for (auto iStream = _Other.m_Streams.f_GetIterator(); iStream; ++iStream)
		f_AddStream(fg_Get<0>(*iStream), fg_Get<1>(*iStream));
	return *this;
}

CPerforceFunctions::CPerforceFunctions(TCUniquePointer<CPerforceClientThrow> &_pClient)
	: m_pClient(_pClient)
{
}

CPerforceClient::CStream const &CPerforceFunctions::f_GetStreamCached(CStr const &_Stream)
{
	auto pStream = m_StreamCache.f_FindEqual(_Stream);
	if (pStream)
		return *pStream;

	auto &Stream = m_StreamCache[_Stream];

	Stream = m_pClient->f_GetStream(_Stream);

	return Stream;
}

CStr CPerforceFunctions::f_GetStreamRootParent(CStr const &_Stream)
{
	auto *pStream = &f_GetStreamCached(_Stream);

	CStr Parent = pStream->m_Parent;
	if (Parent == "none")
		Parent = CStr();

	while (!pStream->m_Parent.f_IsEmpty() && pStream->m_Parent != "none")
	{
		Parent = pStream->m_Parent;
		pStream = &f_GetStreamCached(Parent);
	}

	return Parent;
}

TCUniquePointer<CPerforceClientThrow> &CPerforceFunctions::f_GetClientPtr()
{
	return m_pClient;
}

CPerforceClientThrow &CPerforceFunctions::f_GetClient()
{
	return *m_pClient;
}

CStr CPerforceFunctions::fs_GetCommonPath(CStr const &_First, CStr const &_Second, CStr &o_FirstSuffix, CStr &o_SecondSuffix)
{
	ch8 const *pParse0 = _First;
	ch8 const *pParse1 = _Second;

	ch8 const *pParse0Start = pParse0;

	while (*pParse0 && *pParse1)
	{
		if (*pParse0 != *pParse1)
			break;
		++pParse0;
		++pParse1;
	}

	o_FirstSuffix = _First.f_Extract(pParse0 - pParse0Start);
	o_SecondSuffix = _Second.f_Extract(pParse0 - pParse0Start);
	return _First.f_Left(pParse0 - pParse0Start);
}

// Look up the effective workspace, which can come from p4 settings.
CStr CPerforceFunctions::f_GetCurrentStream() const
{
	CStr CurrentStream;
	m_pClient->f_GetClient
		(
			m_pClient->f_GetActiveClient()
			, [&](CStr const &_Key, CStr const &_Value)
			{
				if (_Key == "Stream")
					CurrentStream = _Value;
			}
		)
	;
	if (CurrentStream.f_IsEmpty())
		DError("Could not find a stream for the current workspace");
	return CurrentStream;
}

CPerforceFunctions::CStrippedRoot CPerforceFunctions::f_GetStrippedRoot()
{
	CStr Workspace = m_pClient->f_GetActiveClient();
	CStr CurrentHost;
	CStr CurrentRoot;
	CStr CurrentStream;
	m_pClient->f_GetClient
		(
			Workspace
			, [&](CStr const &_Key, CStr const &_Value)
			{
				if (_Key == "Host")
					CurrentHost = _Value;
				if (_Key == "Root")
					CurrentRoot = _Value;
				if (_Key == "Stream")
					CurrentStream = _Value;
			}
		)
	;

	if (CurrentHost.f_IsEmpty())
		DError(fg_Format("Failed to find host in old workspace: {}", Workspace));
	if (CurrentRoot.f_IsEmpty())
		DError(fg_Format("Failed to find root in old workspace: {}", Workspace));
	if (CurrentStream.f_IsEmpty())
		DError(fg_Format("Failed to find stream in old workspace: {}", Workspace));

	CPerforceClient::CStream StreamInfo = m_pClient->f_GetStream(CurrentStream);
	if (fs_UsesParentStreamPath(StreamInfo))
		StreamInfo = m_pClient->f_GetStream(StreamInfo.m_Parent);

	return fs_StripRoot(CurrentRoot, fs_GetStreamPaths(fs_GetDepot(CurrentStream), StreamInfo), !StreamInfo.m_Remapped.f_IsEmpty());
}

bool CPerforceFunctions::fs_UsesParentStreamPath(CPerforceClient::CStream const &_Stream)
{
	return _Stream.m_Type == "task" || !fs_GetRegistry(_Stream).f_GetValue("UniqueName", "").f_IsEmpty();
}

TCVector<CStr> CPerforceFunctions::fs_GetStreamPaths(CStr const &_Depot, CPerforceClient::CStream const &_Stream)
{
	TCVector<CStr> StreamPaths;
	StreamPaths.f_Insert("/" + _Depot + "/" + _Stream.m_Name);

	CRegistryPreserveAll Registry = fs_GetRegistry(_Stream);
	auto pOldNames = Registry.f_GetChildNoPath("OldNames");
	if (pOldNames)
	{
		for (auto iName = pOldNames->f_GetChildIterator("Name"); iName && iName->f_GetName() == "Name"; ++iName)
			StreamPaths.f_Insert("/" + _Depot + "/" + iName->f_GetThisValue());
	}

	return StreamPaths;
}

CPerforceFunctions::CStrippedRoot CPerforceFunctions::fs_StripRoot(CStr const &_Root, TCVector<CStr> const &_StreamPaths, bool _bRemapped)
{
	for (auto &StreamPath : _StreamPaths)
	{
		aint iFind = fg_FindStreamPathInRoot(_Root, StreamPath);
		if (iFind >= 0)
			return {_Root.f_Left(iFind), _StreamPaths, true};
	}

	// Workspaces for remapped streams are created at the base, without the stream path
	return {_Root, _StreamPaths, _bRemapped};
}

CStr CPerforceFunctions::fs_GetFullRoot(CStr const &_Client, CStrippedRoot const &_StrippedRoot, CStr const &_StreamPath)
{
	// Without a base the new root can only be guessed, which either nests the workspace or makes it share a directory with the current one
	if (!_StrippedRoot.m_bStripped)
	{
		CStr StreamPaths;
		for (auto &StreamPath : _StrippedRoot.m_StreamPaths)
			fg_AddStrSep(StreamPaths, StreamPath, ", ");

		DError
			(
				fg_Format
				(
					"The root '{}' of workspace '{}' does not contain its stream path ({}). Fix the root or switch the workspace back to its stream before initializing a stream from it"
					, _StrippedRoot.m_Root
					, _Client
					, StreamPaths
				)
			)
		;
	}

	return _StrippedRoot.m_Root + _StreamPath;
}

CStr CPerforceFunctions::fs_GetDepot(CStr const &_Stream)
{
	if (_Stream.f_IsEmpty())
		return CStr();
	CStr Ret;
	aint nParsed = 0;
	(CStr::CParse("//{}/") >> Ret).f_Parse(_Stream, nParsed);
	DRequire(nParsed == 1);

	return Ret;
}

CStr CPerforceFunctions::fs_GetStream(CStr const &_Stream)
{
	CStr Depot;
	CStr Stream;
	aint nParsed = 0;
	(CStr::CParse("//{}/{}/") >> Depot >> Stream).f_Parse(_Stream, nParsed);
	if (nParsed == 1)
		(CStr::CParse("//{}/{}") >> Depot >> Stream).f_Parse(_Stream, nParsed);

	DRequire(nParsed == 2);

	return fg_Format("//{}/{}", Depot, Stream);
}

CStr CPerforceFunctions::f_GetFullRoot(CStr const &_Stream)
{
	return f_GetFullRoot(_Stream, f_GetStrippedRoot());
}

CStr CPerforceFunctions::f_GetFullRoot(CStr const &_Stream, CStrippedRoot const &_StrippedRoot)
{
	CPerforceClient::CStream StreamInfo = m_pClient->f_GetStream(_Stream);
	if (fs_UsesParentStreamPath(StreamInfo))
		StreamInfo = m_pClient->f_GetStream(StreamInfo.m_Parent);

	return fs_GetFullRoot(m_pClient->f_GetActiveClient(), _StrippedRoot, "/" + fs_GetDepot(_Stream) + "/" + StreamInfo.m_Name);
}

CStr CPerforceFunctions::f_GetClientForStream(CStr const &_Stream, CSwitchResult &o_OldStream, bool _bQuiet)
{
	for (int iAttempt = 0; iAttempt < 2; ++iAttempt)
	{
		CStr CurrentHost = m_pClient->f_GetActiveHost();
		CStr CurrentUser = m_pClient->f_GetActiveUser();

		TCSet<CStr> MatchedClients;
		m_pClient->f_GetClients
			(
				CStr()
				, _Stream
				, CurrentUser
				, [&](CStr const &_Client, CStr const &_Key, CStr const &_Value)
				{
					if (_Key == "Host" && _Value == CurrentHost)
						MatchedClients[_Client];
				}
			)
		;

		if (MatchedClients.f_IsEmpty())
		{
			if (iAttempt == 0)
			{
				o_OldStream = CPerforceFunctions::fs_SwitchStream(*this, _Stream, false, _bQuiet);
				continue;
			}
			else
				DError(fg_Format("No matching destination workspace found for stream '{}'. Have you created a workspace for this stream, or do you need to switch task streams?", _Stream));
		}

		if (MatchedClients.f_HasMoreThanOneElement())
		{
			CStr Matching;

			for (auto iMatching = MatchedClients.f_GetIterator(); iMatching; ++iMatching)
				fg_AddStrSep(Matching, *iMatching, ", ");

			DError(fg_Format("Found multiple matching workspaces. This is not supported: {}", Matching));
		}

		return *MatchedClients.f_FindAny();
	}
	return CStr();
}

CRegistryPreserveAll CPerforceFunctions::fs_GetRegistry(CPerforceClient::CStream const &_Stream)
{
	CRegistryPreserveAll Registry;
	if (!_Stream.m_Description.f_IsEmpty() && !_Stream.m_Description.f_StartsWith("Created by"))
		Registry.f_ParseStr(_Stream.m_Description);
	return Registry;
}

void CPerforceFunctions::fs_InitializeStream(CStr const &_Stream, CPerforceFunctions &_Functions)
{
	auto &pClient = _Functions.f_GetClientPtr();
	CStr StreamName = _Stream;

	CStr P4Port = pClient->f_GetActiveServer();
	CStr P4User = pClient->f_GetActiveUser();
	CStr P4Client = pClient->f_GetActiveClient();
	CStr P4Host = pClient->f_GetActiveHost();

	CPerforceFunctions &Functions = _Functions;

	CStr CurrentHost;
	CStr CurrentStream;
	pClient->f_GetClient
		(
			P4Client
			, [&](CStr const &_Key, CStr const &_Value)
			{
				if (_Key == "Host")
					CurrentHost = _Value;
				if (_Key == "Stream")
					CurrentStream = _Value;
			}
		)
	;

	if (CurrentHost.f_IsEmpty())
		DError(fg_Format("Failed to find host in old workspace: {}", P4Client));
	if (CurrentStream.f_IsEmpty())
		DError(fg_Format("Failed to find stream in old workspace: {}", P4Client));

	CPerforceClient::CStream Stream = _Functions.f_GetStreamCached(StreamName);

	CPerforceClient::CClient SourceClientInfo = pClient->f_GetClientScruct(P4Client);

	CRegistryPreserveAll Registry = CPerforceFunctions::fs_GetRegistry(Stream);
	CStr ParentStream;
	if (Stream.m_Type == "task" || !Registry.f_GetValue("UniqueName", "").f_IsEmpty())
	{
		ParentStream = Stream.m_Parent;
		Stream = _Functions.f_GetStreamCached(Stream.m_Parent);
	}
	else
		ParentStream = StreamName;

	CStr CurrentRoot;
	if (Stream.m_Remapped.f_IsEmpty())
		CurrentRoot = Functions.f_GetFullRoot(StreamName);
	else
		CurrentRoot = Functions.f_GetStrippedRoot().m_Root;

	TCSet<CStr> ConsideredStreams;

	// Find all task streams
	TCVector<CStr> Streams = pClient->f_FindStreams(fg_Format("Parent={}", ParentStream));

	for (auto &Stream : Streams)
	{
		CPerforceClient::CStream StreamInfo = _Functions.f_GetStreamCached(Stream);

		CRegistryPreserveAll Registry = CPerforceFunctions::fs_GetRegistry(StreamInfo);

		if (StreamInfo.m_Type == "task" || !Registry.f_GetValue("UniqueName", "").f_IsEmpty())
			ConsideredStreams[Stream];
	}

	ConsideredStreams[ParentStream];

	TCSet<CStr> MatchedClientsHost;
	TCSet<CStr> MatchedClientsStream;
	pClient->f_GetClients
		(
			CStr()
			, CStr()
			, P4User
			, [&](CStr const &_Client, CStr const &_Key, CStr const &_Value)
			{
				if (_Key == "Host")
				{
					if (_Value == CurrentHost)
						MatchedClientsHost[_Client];
				}
				else if (_Key == "Stream")
				{
					if (ConsideredStreams.f_FindEqual(_Value))
						MatchedClientsStream[_Client];
				}
			}
		)
	;

	TCVector<CStr> MatchedClients;

	for (auto &Client : MatchedClientsHost)
	{
		if (MatchedClientsStream.f_FindEqual(Client))
			MatchedClients.f_Insert(Client);
	}

	CStr Clients;
	for (auto &Client : MatchedClients)
		fg_AddStrSep(Clients, Client, ", ");

	if (MatchedClients.f_GetLen() > 1)
		DError(fg_Format("Found more than one client that matches your host and stream(s): {}", Clients));

	DConOut("Workspace root: {}{\n}", CurrentRoot);

	CStr ClientName;
	{
		CStr Depot = fs_GetDepot(ParentStream);
		CStr ShortHost = fg_GetStrSep(CurrentHost, ".");
		CStr CleanStreamName = Stream.m_Name.f_Replace(" (", ".").f_Replace("(", "").f_Replace(")", "").f_Replace(" ", "_").f_Replace("/", ".");

		ClientName = fg_Format("{}_{}_{}_{}", P4User, ShortHost, Depot, CleanStreamName);
	}
	TCVector<CStr> Options = SourceClientInfo.m_Options;

	if (Registry.f_GetValueNoPath("AlwaysWritable", "") == "true")
	{
		auto iNoAllWrite = Options.f_Contains("noallwrite");
		if (iNoAllWrite >= 0)
			Options.f_Remove(iNoAllWrite);
		if (Options.f_Contains("allwrite") < 0)
			Options.f_Insert("allwrite");
	}
	CStr Client;
	if (MatchedClients.f_IsEmpty())
	{
		DConOut("Create new client: {}{\n}", ClientName);
		pClient->f_CreateStreamClient(ClientName, CurrentRoot, CStr(), P4Client, StreamName, &Options);
		Client = ClientName;
	}
	else
	{
		Client = MatchedClients[0];

		auto ClientInfo = pClient->f_GetClientScruct(Client);

		if (ClientInfo.m_Root != CurrentRoot || Client != ClientName || ClientInfo.m_Options != Options)
		{
			// We need to reconcile and check for checked out files

			TCUniquePointer<CPerforceClientThrow> pClient;

			CPerforceClient::CConnectionInfo ConnectionInfo;
			ConnectionInfo.m_Server = P4Port;
			ConnectionInfo.m_User = P4User;
			ConnectionInfo.m_Client = Client;
			ConnectionInfo.m_Host = P4Host;

			pClient = fg_Construct(ConnectionInfo);
			pClient->f_Login(CStr());

			CStr RootPath;
			try
			{
				RootPath = CFile::fs_GetPath(pClient->f_GetClientPath("//....BranchRoot"));
			}
			catch (CException const &)
			{
				RootPath = ClientInfo.m_Root;
			}

#ifdef DPlatformFamily_Windows
			CStr ReconcileScript = CFile::fs_AppendPath(RootPath, "_Reconcile.bat");
#else
			CStr ReconcileScript = CFile::fs_AppendPath(RootPath, "_Reconcile.sh");
#endif

			if (CFile::fs_FileExists(ReconcileScript))
			{
				DConOut("Running reconcile script{\n}", 0);

				CStr StdOut;
				CStr StdErr;
				uint32 ExitCode;
				CProcessLaunchParams Params;
				Params.m_Environment["P4PORT"] = P4Port;
				Params.m_Environment["P4USER"] = P4User;
				Params.m_Environment["P4CLIENT"] = Client;
				if (pClient->f_IsUTF8())
					Params.m_Environment["P4CHARSET"] = "utf8";
				else
					Params.m_Environment["P4CHARSET"] = "";
				Params.m_WorkingDirectory = RootPath;
				if (!CProcessLaunch::fs_LaunchBlock(ReconcileScript, CStr(), StdOut, StdErr, ExitCode, Params))
					ExitCode = 5;

				DConOutRaw(StdOut);
				DConErrOutRaw(StdErr);

				if (ExitCode != 0)
					DError("Reconcile script failed, aborting");
			}

			if (!pClient->f_GetOpened(CStr(), CStr()).f_IsEmpty())
				DError(fg_Format("Workspace {} has opened files, aborting", Client));

			TCVector<CPerforceClient::CChangeList> ShelvedChangelists = pClient->f_GetChangelists(CStr(), false, Client, "pending");

			if (Client != ClientName)
			{
				pClient->f_CreateStreamClient(ClientName, CurrentRoot, CStr(), P4Client, StreamName);

				// Move over shelved changelists to new client
				for (auto iShelved = ShelvedChangelists.f_GetIterator(); iShelved; ++iShelved)
					pClient->f_SetChangelistClient(iShelved->m_ChangeID, ClientName);

				// Desync old client
				pClient->f_NoThrow().f_Sync("//...@0");

				pClient->f_DeleteWorkspace(Client);
				Client = ClientName;
			}
			else
			{
				// Just desync old root
				pClient->f_NoThrow().f_Sync("//...@0");
			}
		}

		pClient->f_UpdateStreamClient(Client, CurrentRoot, CStr(), P4Client, StreamName, &Options);
		DConOut("Updated old client: {}{\n}", Client);
	}

	{
		TCUniquePointer<CPerforceClientThrow> pClient;

		CPerforceClient::CConnectionInfo ConnectionInfo;
		ConnectionInfo.m_Server = P4Port;
		ConnectionInfo.m_User = P4User;
		ConnectionInfo.m_Client = Client;
		ConnectionInfo.m_Host = P4Host;

		pClient = fg_Construct(ConnectionInfo);
		pClient->f_Login(CStr());

		CStr Charset;
		if (pClient->f_IsUTF8())
			Charset = "utf8";
		else
			Charset = "";

		CStr ConfigFile;
		try
		{
			pClient->f_Sync("//....BranchRoot", fg_Default(), true);
			CPerforceClient::CFileStats Stats = pClient->f_FileStats(CurrentRoot + "/....BranchRoot");

			if (Stats.m_ClientFile.f_IsEmpty())
				DError("Failed to find branch root file (.BranchRoot)");

			ConfigFile = CFile::fs_AppendPath(CFile::fs_GetPath(Stats.m_ClientFile), ".p4config");
		}
		catch (CException const &)
		{
			ConfigFile = CFile::fs_AppendPath(CurrentRoot, ".p4config");
		}

		DConOut("ConfigFile: {}{\n}", ConfigFile);

		CStr ConfigContents;

		fg_AppendFormat(ConfigContents, "P4PORT={}{\n}", P4Port);
		fg_AppendFormat(ConfigContents, "P4USER={}{\n}", P4User);
		fg_AppendFormat(ConfigContents, "P4CLIENT={}{\n}", Client);
		fg_AppendFormat(ConfigContents, "P4CHARSET={}{\n}", Charset);

		CByteVector FileContents;
		CFile::fs_WriteStringToVector(FileContents, ConfigContents, false);

		CFile::fs_CreateDirectory(CFile::fs_GetPath(ConfigFile));
		if (CFile::fs_CopyFileDiff(FileContents, ConfigFile, CTime::fs_NowUTC()))
			DConOut("Updated .p4config at '{}'{\n}", ConfigFile);
	}
}

CPerforceFunctions::CSwitchResult CPerforceFunctions::fs_SwitchStream(CPerforceFunctions &_Functions, CStr const &_StreamName, bool _bDoSync, bool _bQuiet)
{
	CStr StreamName = _StreamName;
	auto &pClient = _Functions.f_GetClientPtr();

	CStr P4Port = pClient->f_GetActiveServer();
	CStr P4Client = pClient->f_GetActiveClient();
	CStr P4User = pClient->f_GetActiveUser();
	CStr P4Host = pClient->f_GetActiveHost();

	CStr CurrentHost;
	CStr CurrentRoot;
	pClient->f_GetClient
		(
			P4Client
			, [&](CStr const &_Key, CStr const &_Value)
			{
				if (_Key == "Host")
					CurrentHost = _Value;
				if (_Key == "Root")
					CurrentRoot = _Value;
			}
		)
	;

	if (CurrentHost.f_IsEmpty())
		DError(fg_Format("Failed to find host in old workspace: {}", P4Client));
	if (CurrentRoot.f_IsEmpty())
		DError(fg_Format("Failed to find root in old workspace: {}", P4Client));

	CPerforceClient::CStream Stream = _Functions.f_GetStreamCached(StreamName);

	CRegistryPreserveAll Registry = CPerforceFunctions::fs_GetRegistry(Stream);
	CStr ParentStream;
	if (Stream.m_Type == "task" || !Registry.f_GetValue("UniqueName", "").f_IsEmpty())
		ParentStream = Stream.m_Parent;
	else
		ParentStream = StreamName;

	TCSet<CStr> ConsideredStreams;

	// Find all task streams
	TCVector<CStr> Streams = pClient->f_FindStreams(fg_Format("Parent={}", ParentStream));

	for (auto &Stream : Streams)
	{
		CPerforceClient::CStream StreamInfo = _Functions.f_GetStreamCached(Stream);

		CRegistryPreserveAll Registry = CPerforceFunctions::fs_GetRegistry(StreamInfo);

		if (StreamInfo.m_Type == "task" || !Registry.f_GetValue("UniqueName", "").f_IsEmpty())
			ConsideredStreams[Stream];
	}

	ConsideredStreams[ParentStream];

	CStr Client;
	for (int iAttempt = 0; iAttempt < 2; ++iAttempt)
	{
		TCSet<CStr> MatchedClientsHost;
		TCSet<CStr> MatchedClientsStream;
		pClient->f_GetClients
			(
				CStr()
				, CStr()
				, P4User
				, [&](CStr const &_Client, CStr const &_Key, CStr const &_Value)
				{
					if (_Key == "Host")
					{
						if (_Value == CurrentHost)
							MatchedClientsHost[_Client];
					}
					else if (_Key == "Stream")
					{
						if (ConsideredStreams.f_FindEqual(_Value))
							MatchedClientsStream[_Client];
					}
				}
			)
		;

		TCVector<CStr> MatchedClients;

		for (auto &Client : MatchedClientsHost)
		{
			if (MatchedClientsStream.f_FindEqual(Client))
				MatchedClients.f_Insert(Client);
		}

		CStr Clients;
		for (auto &Client : MatchedClients)
			fg_AddStrSep(Clients, Client, ", ");

		if (MatchedClients.f_GetLen() > 1)
			DError(fg_Format("Found more than one client that matches your host and stream(s): {}", Clients));

		if (MatchedClients.f_IsEmpty())
		{
			if (iAttempt == 0)
			{
				CPerforceFunctions Functions(pClient);
				fs_InitializeStream(_StreamName, Functions);
				continue;
			}

			DError(fg_Format("No suitable workspace found to switch for stream {}", _StreamName));
		}

		Client = MatchedClients[0];
	}

	CStr CurrentStream;
	pClient->f_GetClient
		(
			Client
			, [&](CStr const &_Key, CStr const &_Value)
			{
				if (_Key == "Stream")
					CurrentStream = _Value;
			}
		)
	;

	if (CurrentStream == StreamName)
	{
		if (!_bQuiet)
			DConOut("Workspace: {} is already has the correct stream '{}' set{\n}", Client, StreamName);
		CSwitchResult Result;
		Result.m_Workspace = Client;
		return Result;
	}

	if (!_bQuiet)
		DConOut("Switching workspace: {}{\n}", Client);
	CPerforceClient::CStream CurrentStreamInfo = _Functions.f_GetStreamCached(CurrentStream);

	//DConOut("\tFrom\t{}{\n}", CurrentStream);
	if (!_bQuiet)
		DConOut("\tFrom\t//{}/{}{\n}", CPerforceFunctions::fs_GetDepot(CurrentStream), CurrentStreamInfo.m_Name);
	//DConOut("\tTo\t\t{}{\n}", StreamName);
	if (!_bQuiet)
		DConOut("\tTo\t\t//{}/{}{\n}", CPerforceFunctions::fs_GetDepot(StreamName), Stream.m_Name);

	pClient->f_SwitchWorkspaceStream(Client, StreamName);

	if (_bDoSync)
	{
		TCUniquePointer<CPerforceClientThrow> pClient;

		CPerforceClient::CConnectionInfo ConnectionInfo;
		ConnectionInfo.m_Server = P4Port;
		ConnectionInfo.m_User = P4User;
		ConnectionInfo.m_Client = Client;
		ConnectionInfo.m_Host = P4Host;

		pClient = fg_Construct(ConnectionInfo);
		pClient->f_Login(CStr());

		CStopwatch Stopwatch;
		Stopwatch.f_Start();
		fp64 NextUpdate = Stopwatch.f_GetTime() + 0.5;

		// The sync only needs standard input to accept cancellation commands.
		TCUniquePointer<CBlockingStdInReader> pStdInReader;
		try
		{
			pStdInReader = fg_Construct();
		}
		catch (CException const &)
		{
		}

		DConOut("Syncing workspace to new stream{\n}", 0);
		pClient->f_Sync
			(
				"//..."
				, [&](int64 _TotalBytes, int64 _SyncedBytes) -> bool
				{
					fp64 Now = Stopwatch.f_GetTime();

					if (Now > NextUpdate)
					{
						if (_TotalBytes > 0)
							DConOut("{sj12} bytes synced ({fe1} %){\n}", _SyncedBytes, (fp64(_SyncedBytes) / fp64(_TotalBytes)) * 100.0);
						else
							DConOut("{sj12} bytes synced{\n}", _SyncedBytes);

						NextUpdate = Now + 5.0;
					}

					if (!pStdInReader)
						return true;

					CStr Data;
					try
					{
						Data = pStdInReader->f_TryReadLine();
					}
					catch (CException const &)
					{
						pStdInReader.f_Clear();
					}

					if (Data.f_CmpNoCase("a") == 0 || Data.f_CmpNoCase("abort") == 0)
						return false;

					return true;
				}
			)
		;
	}

	CSwitchResult Result;
	Result.m_Workspace = Client;
	Result.m_OldStream = CurrentStream;
	return Result;
}

TCSet<CStr> CPerforceFunctions::f_GetDisabledCreate(CPerforceClient::CStream const &_Stream)
{
	TCSet<CStr> Ret;

	auto fAddRegistry = [&](CRegistryPreserveAll const &_Registry, CStr const &_Property)
		{
			auto pDisableCreate = _Registry.f_GetChildNoPath(_Property);
			if (pDisableCreate)
			{
				for (auto iDisable = pDisableCreate->f_GetChildIterator("Stream"); iDisable && iDisable->f_GetName() == "Stream"; ++iDisable)
					Ret[iDisable->f_GetThisValue()];
			}
		}
	;

	CRegistryPreserveAll Registry = CPerforceFunctions::fs_GetRegistry(_Stream);
	fAddRegistry(Registry, "DisableCreate");
	fAddRegistry(Registry, "DisableCreateInherit");

	CStr Parent = _Stream.m_Parent;

	while (!Parent.f_IsEmpty() && Parent != "none")
	{
		CPerforceClient::CStream Stream = f_GetStreamCached(Parent);

		CRegistryPreserveAll ParentRegistry = fs_GetRegistry(Stream);
		fAddRegistry(ParentRegistry, "DisableCreateInherit");
		Parent = Stream.m_Parent;
	}

	return Ret;
}

void CPerforceFunctions::fp_GetStreamOwned(CStr const &_Stream, COwnedStreams &o_Owned, bool _bReversed)
{
	CPerforceClient::CStream Stream = f_GetStreamCached(_Stream);

	auto Registry = fs_GetRegistry(Stream);

	auto pOwned = Registry.f_GetChildNoPath("OwnedStreams");
	if (pOwned)
	{
		for (auto iOwned = pOwned->f_GetChildIterator(); iOwned; ++iOwned)
		{
			CStr From;
			CStr To;
			if (_bReversed)
			{
				From = iOwned->f_GetThisValue();
				To = iOwned->f_GetName();
			}
			else
			{
				From = iOwned->f_GetName();
				To = iOwned->f_GetThisValue();
			}

			if (From.f_IsEmpty())
				From = To;

			CStr RecurseValue = iOwned->f_GetThisValue();
			fp_GetStreamOwned(RecurseValue, o_Owned, _bReversed);
			o_Owned.f_AddStream(From, To);
		}
	}
}

CPerforceFunctions::COwnedStreams CPerforceFunctions::f_GetStreamOwned(CStr const &_Stream, bool _bReversed)
{
	COwnedStreams Ret;
	fp_GetStreamOwned(_Stream, Ret, _bReversed);

	return Ret;
}

CStr CPerforceFunctions::f_GetPatchPrefix(CPerforceClient::CStream const &_Stream)
{
	CRegistryPreserveAll Registry = CPerforceFunctions::fs_GetRegistry(_Stream);

	CStr Parent = _Stream.m_Parent;

	CStr Prefix = Registry.f_GetValue("PatchPrefix", "");

	if (!Prefix.f_IsEmpty())
		return Prefix;

	while (!Parent.f_IsEmpty() && Parent != "none")
	{
		CPerforceClient::CStream Stream = f_GetStreamCached(Parent);

		CRegistryPreserveAll ParentRegistry = fs_GetRegistry(Stream);
		CStr Prefix = ParentRegistry.f_GetValue("PatchPrefix", "");
		if (!Prefix.f_IsEmpty())
			return Prefix;
		Parent = Stream.m_Parent;
	}

	return CStr();
}

CPerforce_TemporaryStreamSwitcher::CPerforce_TemporaryStreamSwitcher(CPerforceFunctions &_Functions)
	: mp_Functions(_Functions)
{
}

CPerforce_TemporaryStreamSwitcher::~CPerforce_TemporaryStreamSwitcher()
{
	for (auto &Stream : mp_OriginalStreams)
	{
		try
		{
			CPerforceFunctions::fs_SwitchStream(mp_Functions, Stream, false);
		}
		catch (NException::CException const &_Exception)
		{
			DConOut("Failed to switch back original stream ({}): {}", Stream, _Exception.f_GetErrorStr());
		}
	}
}

CStr CPerforce_TemporaryStreamSwitcher::f_GetClientForStream(CStr const &_StreamName, bool _bQuite)
{
	CPerforceFunctions::CSwitchResult SwitchResult;
	CStr DestinationWorkspace = mp_Functions.f_GetClientForStream(_StreamName, SwitchResult, _bQuite);

	if (!SwitchResult.m_OldStream.f_IsEmpty())
	{
		if (!mp_OriginalStreams.f_FindEqual(SwitchResult.m_Workspace))
			mp_OriginalStreams[SwitchResult.m_Workspace] = SwitchResult.m_OldStream;
	}
	return DestinationWorkspace;
}

