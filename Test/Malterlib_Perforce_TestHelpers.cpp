// Copyright © Unbroken AB
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

#include "Malterlib_Perforce_TestHelpers.h"

#ifdef DPlatformFamily_Windows
#	include <Mib/Core/PlatformSpecific/WindowsString>
#endif

namespace NMib::NPerforce
{
	// A Windows path sent to a non-Unicode server must be representable in the active code page. Other platforms accept
	// any input here.
	bool fg_CodePageRepresents(NStr::CStr const &_Text)
	{
#ifdef DPlatformFamily_Windows
		NStr::CAnsiStr Encoded;
		NStr::NPlatform::fg_SystemEncodeAnsiStr(_Text, Encoded, '?');
		NStr::CStr Decoded;
		NStr::NPlatform::fg_SystemDecodeAnsiStr(Encoded, Decoded);

		return Decoded == _Text;
#else
		return true;
#endif
	}

	// Return a non-ASCII character supported by the active code page, or empty if no candidate fits. Try different
	// scripts because code pages vary.
	NStr::CStr fg_CodePageCharacter()
	{
		for (NStr::CStr Character : {"é", "ж", "λ", "א", "ع", "ก", "あ", "中", "가"})
		{
			if (fg_CodePageRepresents(Character))
				return Character;
		}

		return {};
	}
}
