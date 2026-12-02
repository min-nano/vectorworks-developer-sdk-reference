//
//	twin/TwinMain.cpp
//
//	**調査の間だけ**作る 2 つ目のモジュール（VwSdkProbesTwin。issue #335）。殻
//	（VwSdkProbes）と**同じ名前のプラグインライブラリルーチン**（`VwSdkProbes_Who`）を
//	登録し、2 つのモジュールが同じ `fName` を登録したときにどちらが呼ばれるかを測る。
//	同じ twin を 2 つのフォルダに置けば「同じプラグインを 2 か所に置いた場合」も測れる。
//
//	メニューもブリッジも持たない（殻と重ならないように、拡張機能はこの 1 つだけ）。
//	既定のビルドには入らない（CMake の VW_BUILD_TWIN）。**マージの前に外す。**
//

#include "PluginPrefix.h"

#include "ProbeLibraryTypes.h"

#include <cstring>
#include <string>

const char* DefaultPluginVWRIdentifier()
{
	return "VwSdkProbesTwin";
}

namespace vwprobetwin
{
	using namespace VWFC::PluginSupport;

	const SFunctionDef kFunctions[] = {
		{"VwSdkProbes_Who",
		 "VwSdkProbesTwin",
		 "どのモジュールが呼ばれたか（twin。#335）",
		 1,
		 kVLIBScopeUniversal,
		 true,
		 {{"result", kStringArgType}}},
		{"VwSdkProbesTwin_Hello",
		 "VwSdkProbesTwin",
		 "twin だけが持つ名前（#335）",
		 1,
		 kVLIBScopeUniversal,
		 true,
		 {{"result", kStringArgType}}},
		{nullptr, nullptr, nullptr, 0, kVLIBScopeUniversal, false, {}},
	};
	constexpr size_t kFunctionCount = (sizeof(kFunctions) / sizeof(kFunctions[0])) - 1;

	class CTwinRoutine : public VWPluginLibraryRoutine
	{
	public:
		void DispatchRoutine(Sint32 routineSelector, VWPluginLibraryArgTable& argTable) override
		{
			if (routineSelector < 0 || static_cast<size_t>(routineSelector) >= kFunctionCount)
				return;
			const std::string reply =
				"twin:" + vwprobe::ThisModulePath() + " name=" + kFunctions[routineSelector].fName;
			argTable.GetResult().SetArgString(TXString(reply.c_str()));
		}
	};

	class CTwin_EventSink : public VWVSFunctions_EventSink
	{
	public:
		explicit CTwin_EventSink(IVWUnknown* parent) : VWVSFunctions_EventSink(parent)
		{
			this->AddRoutine(SDK_NEW CTwinRoutine, true);
		}
		~CTwin_EventSink() override = default;
	};

	class CExtTwinLibrary : public VWExtensionVSFunctions
	{
		DEFINE_VWVSFunctionsExtension;

	public:
		explicit CExtTwinLibrary(CallBackPtr cbp) : VWExtensionVSFunctions(cbp, kFunctions) {}
		~CExtTwinLibrary() override = default;

	protected:
		Uint32 Initialize() override
		{
			return VectorWorks::Extension::kExtensionVSFunctionsInitFlag_DontOpenResource;
		}
		void InitRoutines() override {}
	};
} // namespace vwprobetwin

// NOLINTBEGIN(misc-const-correctness)
// UUID: 3c0e9a51-7b42-4f6d-a8e1-5d2b9c47f013
IMPLEMENT_VWVSFunctionsExtension(
	/*Extension class*/ vwprobetwin::CExtTwinLibrary,
	/*Event sink*/ vwprobetwin::CTwin_EventSink,
	/*Universal name*/ "CExtVSFuncVwSdkProbesTwin",
	/*Version*/ 1,
	/*UUID*/ 0x3c0e9a51, 0x7b42, 0x4f6d, 0xa8, 0xe1, 0x5d, 0x2b, 0x9c, 0x47, 0xf0, 0x13);
// NOLINTEND(misc-const-correctness)

extern "C" Sint32 GS_EXTERNAL_ENTRY plugin_module_ver()
{
	return SDK_VERSION;
}

extern "C" Sint32 GS_EXTERNAL_ENTRY plugin_module_main(Sint32 action, void* moduleInfo,
													   const VWIID& iid,
													   IVWUnknown*& inOutInterface, CallBackPtr cbp)
{
	::GS_InitializeVCOM(cbp);
	Sint32 reply = 0L;
	using namespace VWFC::PluginSupport;
	REGISTER_Extension<vwprobetwin::CExtTwinLibrary>(
		VectorWorks::Extension::GROUPID_ExtensionVSFunctions, action, moduleInfo, iid,
		inOutInterface, cbp, reply);
	return reply;
}
