// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#pragma once

#include <Mib/Core/Core>
#include <Mib/Container/Map>
#include <Mib/Container/Set>
#include <Mib/Container/Vector>
#include <Mib/File/File>
#include <Mib/Storage/UniquePointer>

namespace NMib::NPerforce
{
	// Directories identified as the file system identifies them, by the file they are, so every spelling the file system takes for
	// one is that one. A path that doesn't exist is identified by its nearest existing ancestor and the rest of it, compared
	// exactly.
	struct CPerforcePathSet
	{
		void f_Insert(NStr::CStr const &_Path);
		bool f_Contains(NStr::CStr const &_Path) const;

	private:
		struct CKey
		{
			auto operator <=> (CKey const &_Right) const noexcept = default;

			NFile::CUniqueFileIdentifier m_Existing; // The path's, or its nearest existing ancestor's: the volume and the file on it
			NStr::CStr m_Rest;                       // The rest of the path below that ancestor, empty when the path exists
		};

		static bool fsp_GetKey(NStr::CStr const &_Path, CKey &o_Key);

		NContainer::TCSet<CKey> mp_Keys;
	};

	// The P4IGNORE matching of p4 add and reconcile, through the Perforce API's matcher, without a server. Thread safe.
	struct CPerforceIgnore
	{
		// A setting's value as p4 has it: text, which p4 takes in its file names' encoding, as it reads its environment, like
		// the environment's values and Malterlib's paths, or the bytes of a settings file, which p4 takes as they are in that
		// encoding. Which encoding that is the settings' charsets decide.
		struct CSettingValue
		{
			CSettingValue() = default;
			CSettingValue(NStr::CStr const &_Text);
			CSettingValue(ch8 const *_pText);

			auto operator <=> (CSettingValue const &_Right) const noexcept = default;

			template <typename tf_CStr>
			void f_Format(tf_CStr &o_Str) const;

			static CSettingValue fs_FromBytes(NStr::CAnsiStr const &_Bytes);

			bool f_IsEmpty() const;
			NStr::CStr f_GetDescription() const;

			NStr::CStr m_Text;      // The value when it is text
			NStr::CAnsiStr m_Bytes; // The value when it is bytes
			bool m_bBytes = false;
		};

		// Raw Windows registry data, including types other than strings.
		struct CRegistryValue
		{
			auto operator <=> (CRegistryValue const &_Right) const noexcept = default;

			static CRegistryValue fs_FromText(NStr::CStr const &_Text);

			bool f_IsString() const;
			NStr::CStr f_GetDescription() const;

			NContainer::CByteVector m_Data;
			uint32 m_Type = 1; // Defaults to REG_SZ. Windows code-page conversion applies to REG_SZ, REG_EXPAND_SZ and REG_MULTI_SZ
		};

		// Registry settings keyed by uppercase name because Windows registry lookup ignores case.
		struct CRegistrySettings
		{
			auto operator <=> (CRegistrySettings const &_Right) const noexcept = default;

			NStr::CStr f_GetDescription(NStr::CStr const &_Name) const;
			NStr::CStr f_GetState(NStr::CStr const &_Name) const;

			NContainer::TCMap<NStr::CStr, CRegistryValue> m_User;
			NContainer::TCMap<NStr::CStr, CRegistryValue> m_Machine; // p4 reads HKEY_LOCAL_MACHINE only if it can open the key for writing
		};

		// The settings files of a directory, for knowing whether it is a Perforce root and tracking what decides that.
		struct CSettingsFiles
		{
			NStr::CStr m_ConfigFile;                      // The local .p4config path, empty if it supplies no settings
			NContainer::TCSet<NStr::CStr> m_Dependencies; // Enviro and .p4config candidates, including missing files
		};

		struct CSettings
		{
			NStr::CStr f_GetConfigFile(NStr::CStr const &_Directory) const;
			NStr::CStr f_GetSettingsConfigFile(NStr::CStr const &_Directory) const;
			NStr::CStr f_FindSettingsConfigDirectory(NStr::CStr const &_Directory) const;
			CSettingsFiles f_GetSettingsFiles(NStr::CStr const &_Directory) const;
			NStr::CStr f_GetText(CSettingValue const &_Value) const;

			NContainer::TCVector<CSettingValue> m_IgnoreNames; // File names, looked for in every directory above a path, and paths; none for P4IGNORE=unset
			NStr::CStr m_EnviroFile;                           // The enviro file the settings were read with, also while missing, or empty
			NStr::CStr m_Charset;                              // P4CHARSET, or empty; the charsets decide on Windows how names and paths are encoded
			NStr::CStr m_CommandCharset;                       // P4COMMANDCHARSET, or empty
			NStr::CStr m_LearnedCharset;                       // Without P4CHARSET the charset p4 learned for P4PORT, P4_<port>_CHARSET, or empty
			NStr::CStr m_LearnedCharsetVariable;               // Without P4CHARSET the name of P4_<port>_CHARSET for P4PORT, or empty
			NStr::CStr m_ConfigRoot;                           // Highest directory eligible to supply .p4config settings, or empty for no limit
		};

		CPerforceIgnore(CSettings const &_Settings);
		~CPerforceIgnore();

		CPerforceIgnore(CPerforceIgnore const &_Other) = delete;
		CPerforceIgnore &operator = (CPerforceIgnore const &_Other) = delete;

		static NContainer::TCVector<NStr::CStr> fs_GetEnvironmentVariables();
		static NContainer::TCVector<NStr::CStr> fs_GetRegistryVariables();
		static NContainer::TCMap<NStr::CStr, NStr::CStr> fs_GetProcessEnvironment();
		static int fs_FilterSettingsFile(char const *_pPath, int _Charset, NStr::CStr const &_ConfigRoot);
		static bool fs_IsLearnedCharsetVariable(NStr::CStr const &_Name);
		static CRegistrySettings fs_ReadRegistry(NContainer::TCMap<NStr::CStr, NStr::CStr> const &_Environment);
		static auto fs_GetSettings
			(
				NStr::CStr const &_Directory
				, NContainer::TCMap<NStr::CStr, NStr::CStr> const &_Environment
				, CRegistrySettings const &_Registry
				, NStr::CStr const &_ConfigRoot
			)
			-> CSettings
		;
		static NContainer::TCVector<CSettingValue> fs_ResolveIgnoreNames(NStr::CStr const &_IgnoreNames, NStr::CStr const &_Directory);
		static NStr::CStr fs_ResolveDirectory(NStr::CStr const &_Path);

		bool f_IsIgnored(NStr::CStr const &_Path, bool _bDirectory) const;

	private:
		struct CInternal;
		NStorage::TCUniquePointer<CInternal> mp_pInternal;
	};

	// The files of a Perforce root without git, as `git ls-files --cached --others --exclude-standard` gives a repository's.
	// Thread safe, without a server.
	struct CPerforceRootFiles
	{
		CPerforceRootFiles(NStr::CStr const &_Root, NContainer::TCSet<NStr::CStr> const &_OtherRepositories, CPerforceIgnore::CSettings const &_Settings);
		~CPerforceRootFiles();

		CPerforceRootFiles(CPerforceRootFiles const &_Other) = delete;
		CPerforceRootFiles &operator = (CPerforceRootFiles const &_Other) = delete;

		DMibReturnsPart() CPerforceIgnore::CSettings const &f_GetSettings() const;
		bool f_Contains(NStr::CStr const &_Path) const;
		bool f_IsOfRoot(NStr::CStr const &_Path) const;
		NContainer::TCVector<NStr::CStr> f_List() const;
		NContainer::TCVector<NStr::CStr> f_ListExcluded(NContainer::TCVector<NStr::CStr> *o_pRuleFiles = nullptr) const;

	private:
		struct CInternal;
		NStorage::TCUniquePointer<CInternal> mp_pInternal;
	};
}

#include "Malterlib_Perforce_Ignore.hpp"
