//
//	ProbeLibrary.cpp
//
//	「呼ばれる側」の実装。設計の理由は ProbeLibrary.h に書いてある。
//

#include "PluginPrefix.h"

#include "BuildConfig.h"
#include "ProbeLibrary.h"
#include "ProbeLibraryTypes.h"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace vwprobe
{
	// issue #335: 長さ 255 / 300 の名前。表（kFunctions）より**前**に定義する（同じ翻訳単位の
	// 静的初期化は定義の順）。
	namespace
	{
		const std::string kLong255Storage = "VwSdkProbes_L255" + std::string(255 - 16, 'x');
		const std::string kLong300Storage = "VwSdkProbes_L300" + std::string(300 - 16, 'x');
	} // namespace
	const char* const kLibLong255 = kLong255Storage.c_str();
	const char* const kLibLong300 = kLong300Storage.c_str();

	namespace
	{
		// TXString → std::string（UTF-8）。`operator const char*` が UTF-8 を返す。
		std::string ToUtf8(const TXString& s)
		{
			const char* p = static_cast<const char*>(s);
			return p != nullptr ? std::string(p) : std::string();
		}

		// 登録する関数の表。**最後の要素は `fName == nullptr`**（終端）。
		// **`fHasReturnValue = true` の関数は、`fParams` の最後の欄が戻り値の型になる**
		// ——`IExtensionVSFunctions` には戻り値の型を渡す口が無く、VW は最後の欄を
		// 戻り値として読む（Plug-ins 直下に書き出す VWPluginLibraryRoutines.h / .p で実測。
		// issue #233）。以前はこの欄を足しておらず、最後の引数が戻り値に化けていた。
		// 実装（下の Echo / Sum / Out）が読む `GetArgument(i)` の添字は変わらない。
		// fParams は 11 個の固定長なので、使う分だけ書けば残りは {} で埋まる
		// （= fName が nullptr になり、引数の数の数え方と揃う）。
		const SFunctionDef kFunctions[] = {
			{kLibEchoName,
			 "VwSdkProbes",
			 "引数の文字列に echo: を付けて返す（#217）",
			 1,
			 kVLIBScopeUniversal,
			 true,
			 {{"input", kStringArgType}, {"result", kStringArgType}}},
			{kLibSumName,
			 "VwSdkProbes",
			 "2 つの整数の和を返す（#217）",
			 1,
			 kVLIBScopeUniversal,
			 true,
			 {{"a", kLongArgType}, {"b", kLongArgType}, {"result", kLongArgType}}},
			{kLibOutName,
			 "VwSdkProbes",
			 "VAR 引数へ書き戻して true を返す（#217）",
			 1,
			 kVLIBScopeUniversal,
			 true,
			 {{"input", kStringArgType},
			  {"outText", kStringVarArgType},
			  {"outCount", kLongVarArgType},
			  {"result", kBooleanArgType}}},

		// ---- issue #335（調査の間だけ。マージの前に外す）---------------------
		// 型ごとの往復。どれも Typed が受ける（ProbeLibraryTypes.h）。**scope は
		// kVLIBScopeUniversal**——cli の提供者と同じ登録の仕方で測る。
#define VWPROBE_T(name, ...)                                                                       \
	{                                                                                              \
		"VwSdkProbes_T_" name, "VwSdkProbes", "型の往復（#335）", 1, kVLIBScopeUniversal, true,    \
		{                                                                                          \
			__VA_ARGS__                                                                            \
		}                                                                                          \
	}
			VWPROBE_T("Integer", {"in", kIntegerArgType}, {"out", kIntegerVarArgType},
					  {"io", kIntegerInOutArgType}, {"result", kIntegerArgType}),
			VWPROBE_T("Long", {"in", kLongArgType}, {"out", kLongVarArgType},
					  {"io", kLongInOutArgType}, {"result", kLongArgType}),
			VWPROBE_T("Real", {"in", kRealArgType}, {"out", kRealVarArgType},
					  {"io", kRealInOutArgType}, {"result", kRealArgType}),
			VWPROBE_T("Boolean", {"in", kBooleanArgType}, {"out", kBooleanVarArgType},
					  {"io", kBooleanInOutArgType}, {"result", kBooleanArgType}),
			VWPROBE_T("String", {"in", kStringArgType}, {"out", kStringVarArgType},
					  {"io", kStringInOutArgType}, {"result", kStringArgType}),
			VWPROBE_T("DynChar", {"in", kCharDynarrayArgType}, {"out", kCharDynarrayVarArgType},
					  {"io", kCharDynarrayInOutArgType}, {"result", kCharDynarrayArgType}),
			VWPROBE_T("Angle", {"in", kAngleArgType}, {"result", kAngleArgType}),
			VWPROBE_T("Distance", {"in", kDistanceArgType}, {"result", kDistanceArgType}),
			VWPROBE_T("Point", {"in", kPointArgType}, {"out", kGlobalPointVarArgType},
					  {"io", kGlobalPointInOutArgType}, {"result", kPointArgType}),
			VWPROBE_T("GlobalPoint", {"in", kGlobalPointArgType}, {"out", kGlobalPointVarArgType},
					  {"io", kGlobalPointInOutArgType}, {"result", kGlobalPointArgType}),
			VWPROBE_T("3DPoint", {"in", k3DPointArgType}, {"out", k3DPointVarArgType},
					  {"result", k3DPointArgType}),
			VWPROBE_T("Vector", {"in", kVectorArgType}, {"out", kVectorVarArgType},
					  {"io", kVectorInOutArgType}, {"result", kVectorArgType}),
			VWPROBE_T("Color", {"in", kColorArgType}, {"out", kColorVarArgType},
					  {"result", kColorArgType}),
			VWPROBE_T("RGBColor", {"in", kRGBColorRecArgType}, {"out", kRGBColorRecVarArgType},
					  {"result", kRGBColorRecArgType}),
			VWPROBE_T("PointRec", {"in", kPointRecArgType}, {"out", kPointRecVarArgType},
					  {"result", kPointRecArgType}),
			VWPROBE_T("Point3DRec", {"in", kPoint3DRecArgType}, {"out", kPoint3DRecVarArgType},
					  {"result", kPoint3DRecArgType}),
			VWPROBE_T("Char", {"in", kCharArgType}, {"out", kCharVarArgType},
					  {"result", kCharArgType}),
			VWPROBE_T("Handle", {"in", kHandleArgType}, {"out", kHandleVarArgType},
					  {"io", kHandleInOutArgType}, {"result", kHandleArgType}),
#undef VWPROBE_T
			{kLibTraceName,
			 "VwSdkProbes",
			 "直前の型の往復の記録（#335）",
			 1,
			 kVLIBScopeUniversal,
			 true,
			 {{"result", kCharDynarrayArgType}}},
			// 宣言と違う型を VWFC の getter で読む（呼ばれた側が型を確かめない場合）。
			{kLibGetLongName,
			 "VwSdkProbes",
			 "GetArgLong で読んで返す（#335）",
			 1,
			 kVLIBScopeUniversal,
			 true,
			 {{"a", kLongArgType}, {"result", kLongArgType}}},
			{kLibGetRealName,
			 "VwSdkProbes",
			 "GetArgReal で読んで返す（#335）",
			 1,
			 kVLIBScopeUniversal,
			 true,
			 {{"a", kRealArgType}, {"result", kRealArgType}}},
			{kLibGetStringName,
			 "VwSdkProbes",
			 "GetArgString で読んで返す（#335）",
			 1,
			 kVLIBScopeUniversal,
			 true,
			 {{"s", kStringArgType}, {"result", kStringArgType}}},
			// 呼ばれた拡張機能の実体（GS_VWQueryInterface で得たものと比べる）。
			{kLibInstanceName,
			 "VwSdkProbes",
			 "拡張機能の実体の番地と作られた数（#335）",
			 1,
			 kVLIBScopeUniversal,
			 true,
			 {{"result", kStringArgType}}},
			// 名前の重複。Who は twin（plugin/src/twin）も同じ名前で登録する。
			{kLibWhoName,
			 "VwSdkProbes",
			 "どのモジュールが呼ばれたか（#335）",
			 1,
			 kVLIBScopeUniversal,
			 true,
			 {{"result", kStringArgType}}},
			{kLibDupSameName,
			 "VwSdkProbes",
			 "同じモジュールで 2 回登録（1 本目。#335）",
			 1,
			 kVLIBScopeUniversal,
			 true,
			 {{"result", kStringArgType}}},
			{kLibDupSameName,
			 "VwSdkProbes",
			 "同じモジュールで 2 回登録（2 本目。#335）",
			 1,
			 kVLIBScopeUniversal,
			 true,
			 {{"result", kStringArgType}}},
			// 内蔵の VectorScript 関数と同じ名前（SDKOnly なので VS からは見えないはず）。
			{"Concat",
			 "VwSdkProbes",
			 "内蔵の VS 関数と同じ名前（#335）",
			 1,
			 kVLIBScopeUniversal,
			 true,
			 {{"result", kStringArgType}}},
			// 内蔵のライブラリルーチンと同じ名前（VWPluginLibraryRoutines.p に載っているもの）。
			{"CC_GetSignalData",
			 "VwSdkProbes",
			 "内蔵のライブラリルーチンと同じ名前（#335）",
			 1,
			 kVLIBScopeUniversal,
			 true,
			 {{"signal", kStringArgType},
			  {"col_index", kIntegerArgType},
			  {"result", kStringArgType}}},
			// scope ごと（同じ中身。呼べるかだけを見る）。
			{"VwSdkProbes_Scope0",
			 "VwSdkProbes",
			 "kVLIBScopeUniversal（#335）",
			 1,
			 kVLIBScopeUniversal,
			 true,
			 {{"result", kStringArgType}}},
			{"VwSdkProbes_Scope1",
			 "VwSdkProbes",
			 "kVLIBScopeVSOnly（#335）",
			 1,
			 kVLIBScopeVSOnly,
			 true,
			 {{"result", kStringArgType}}},
			{"VwSdkProbes_Scope2",
			 "VwSdkProbes",
			 "kVLIBScopeSDKOnly（#335）",
			 1,
			 kVLIBScopeSDKOnly,
			 true,
			 {{"result", kStringArgType}}},
			{"VwSdkProbes_Scope255",
			 "VwSdkProbes",
			 "kVLIBScopeNemetschekOnly（#335）",
			 1,
			 static_cast<Sint8>(kVLIBScopeNemetschekOnly) /* fScope は Sint8 */,
			 true,
			 {{"result", kStringArgType}}},
			// 名前に使える文字・長さ。
			{"VwSdkProbes.Dot",
			 "VwSdkProbes",
			 "名前にドット（#335）",
			 1,
			 kVLIBScopeUniversal,
			 true,
			 {{"result", kStringArgType}}},
			{"VwSdkProbes Space",
			 "VwSdkProbes",
			 "名前に空白（#335）",
			 1,
			 kVLIBScopeUniversal,
			 true,
			 {{"result", kStringArgType}}},
			{"VwSdkProbes_日本語",
			 "VwSdkProbes",
			 "名前に日本語（#335）",
			 1,
			 kVLIBScopeUniversal,
			 true,
			 {{"result", kStringArgType}}},
			{"VwSdkProbes-Hyphen",
			 "VwSdkProbes",
			 "名前にハイフン（#335）",
			 1,
			 kVLIBScopeUniversal,
			 true,
			 {{"result", kStringArgType}}},
			{kLibLong63,
			 "VwSdkProbes",
			 "63 文字の名前（#335）",
			 1,
			 kVLIBScopeUniversal,
			 true,
			 {{"result", kStringArgType}}},
			{kLibLong64,
			 "VwSdkProbes",
			 "64 文字の名前（#335）",
			 1,
			 kVLIBScopeUniversal,
			 true,
			 {{"result", kStringArgType}}},
			{kLibLong255,
			 "VwSdkProbes",
			 "255 文字の名前（#335）",
			 1,
			 kVLIBScopeUniversal,
			 true,
			 {{"result", kStringArgType}}},
			{kLibLong300,
			 "VwSdkProbes",
			 "300 文字の名前（#335）",
			 1,
			 kVLIBScopeUniversal,
			 true,
			 {{"result", kStringArgType}}},

			{nullptr, nullptr, nullptr, 0, kVLIBScopeUniversal, false, {}},
		};

		// 終端を含まない本数。DispatchRoutine の範囲検査に使う。
		constexpr size_t kFunctionCount = (sizeof(kFunctions) / sizeof(kFunctions[0])) - 1;

		// issue #339（調査の間だけ）: 殻の隣の `VwSdkProbes.omit.txt` に 1 行 1 名で書いた名前を
		// **登録しない**。#335・#338 は周ごとに殻を作り直して名前を外したが、Windows は CI で
		// しか組めないので、1 本のビルドのまま、置くファイルだけで周を切り替える。
		std::vector<SFunctionDef> BuildActiveTable()
		{
			std::vector<std::string> omit;
			const std::filesystem::path list =
				std::filesystem::path(ThisModulePath()).parent_path() / "VwSdkProbes.omit.txt";
			std::ifstream in(list);
			for (std::string line; std::getline(in, line);)
			{
				while (!line.empty() && (line.back() == '\r' || line.back() == ' '))
					line.pop_back();
				if (!line.empty())
					omit.push_back(line);
			}
			std::vector<SFunctionDef> t;
			for (size_t i = 0; i < kFunctionCount; ++i)
			{
				bool skip = false;
				for (const std::string& o : omit)
					skip = skip || o == kFunctions[i].fName;
				if (!skip)
					t.push_back(kFunctions[i]);
			}
			t.push_back(kFunctions[kFunctionCount]); // 終端
			return t;
		}

		const std::vector<SFunctionDef>& ActiveTable()
		{
			static const std::vector<SFunctionDef> table = BuildActiveTable();
			return table;
		}
	} // namespace

	const SFunctionDef* libraryDef()
	{
		return ActiveTable().data();
	}

	// -----------------------------------------------------------------------
	void CProbeLibraryRoutine::DispatchRoutine(Sint32 routineSelector,
											   VWPluginLibraryArgTable& argTable)
	{
		// **選択子は表の添字**（SDK の BEGIN_LIB_DISPATCH_MAP_Ex と同じ）。範囲の外は
		// 黙って捨てる——ここで表の外を読むと、呼ばれ方が想定と違った瞬間に落ちる。
		if (routineSelector < 0 || static_cast<size_t>(routineSelector) >= ActiveTable().size() - 1)
			return;

		const char* name = ActiveTable()[static_cast<size_t>(routineSelector)].fName;
		if (name == nullptr)
			return;

		if (std::strcmp(name, kLibEchoName) == 0)
			Echo(argTable);
		else if (std::strcmp(name, kLibSumName) == 0)
			Sum(argTable);
		else if (std::strcmp(name, kLibOutName) == 0)
			Out(argTable);
		// ---- issue #335（調査の間だけ）----
		else if (std::strncmp(name, "VwSdkProbes_T_", 14) == 0)
			libtypes::Typed(argTable);
		else if (std::strcmp(name, kLibTraceName) == 0)
			libtypes::Trace(argTable);
		else if (std::strcmp(name, kLibGetLongName) == 0)
			argTable.GetResult().SetArgLong(argTable.GetArgument(0).GetArgLong());
		else if (std::strcmp(name, kLibGetRealName) == 0)
			argTable.GetResult().SetArgReal(argTable.GetArgument(0).GetArgReal());
		else if (std::strcmp(name, kLibGetStringName) == 0)
			argTable.GetResult().SetArgString(argTable.GetArgument(0).GetArgString());
		else if (std::strcmp(name, kLibInstanceName) == 0)
			argTable.GetResult().SetArgString(TXString(InstanceReport().c_str()));
		else if (std::strcmp(name, kLibWhoName) == 0)
			argTable.GetResult().SetArgString(TXString(("shell:" + ThisModulePath()).c_str()));
		else if (std::strcmp(name, kLibDupSameName) == 0)
			argTable.GetResult().SetArgString(
				TXString(("dup-same selector=" + std::to_string(routineSelector)).c_str()));
		else
			// 名前の文字・長さ・内蔵と重ねたもの: 自分の名前（と選択子）を返す。
			argTable.GetResult().SetArgString(
				TXString(("VwSdkProbes:" + std::string(name) +
						  " selector=" + std::to_string(routineSelector))
							 .c_str()));
	}

	void CProbeLibraryRoutine::Echo(VWPluginLibraryArgTable& argTable)
	{
		const std::string input = ToUtf8(argTable.GetArgument(0).GetArgString());
		const std::string out = "echo:" + input;
		argTable.GetResult().SetArgString(TXString(out.c_str()));
	}

	void CProbeLibraryRoutine::Sum(VWPluginLibraryArgTable& argTable)
	{
		const Sint32 a = argTable.GetArgument(0).GetArgLong();
		const Sint32 b = argTable.GetArgument(1).GetArgLong();
		argTable.GetResult().SetArgLong(a + b);
	}

	void CProbeLibraryRoutine::Out(VWPluginLibraryArgTable& argTable)
	{
		const std::string input = ToUtf8(argTable.GetArgument(0).GetArgString());
		const std::string out = "out:" + input;

		argTable.GetArgument(1).SetArgString(TXString(out.c_str()));
		argTable.GetArgument(2).GetArgLongVar() = static_cast<Sint32>(input.size());
		argTable.GetResult().SetArgBoolean(true);
	}

	// -----------------------------------------------------------------------
	CProbeLibrary_EventSink::CProbeLibrary_EventSink(IVWUnknown* parent)
		: VWVSFunctions_EventSink(parent)
	{
		// isLocalMemory = true: この受け口の始末と一緒に delete される。
		this->AddRoutine(SDK_NEW CProbeLibraryRoutine, true);
	}

	CProbeLibrary_EventSink::~CProbeLibrary_EventSink() = default;

	// -----------------------------------------------------------------------
	// issue #335: 拡張機能の実体がいくつ作られ、どれが呼ばれているか。
	namespace
	{
		int gInstanceCount = 0;
		int gDestroyedCount = 0;
		const void* gLastThis = nullptr;
		const void* gLastAsInterface = nullptr;
	} // namespace

	std::string InstanceReport()
	{
		char buf[160];
		std::snprintf(buf, sizeof(buf), "count=%d destroyed=%d this=%p as_iface=%p", gInstanceCount,
					  gDestroyedCount, gLastThis, gLastAsInterface);
		return buf;
	}

	CExtProbeLibrary::CExtProbeLibrary(CallBackPtr cbp)
		: VWExtensionVSFunctions(cbp, vwprobe::libraryDef())
	{
		++gInstanceCount;
		gLastThis = this;
		gLastAsInterface = static_cast<IVWUnknown*>(
			static_cast<VectorWorks::Extension::IExtensionVSFunctions*>(this));
	}

	CExtProbeLibrary::~CExtProbeLibrary()
	{
		++gDestroyedCount;
	}

	Uint32 CExtProbeLibrary::Initialize()
	{
		return VectorWorks::Extension::kExtensionVSFunctionsInitFlag_DontOpenResource;
	}

	void CExtProbeLibrary::InitRoutines() {}
} // namespace vwprobe

// ---------------------------------------------------------------------------
// 拡張機能の一意な ID とユニバーサル名。メニュー拡張（ProbeMenu.cpp）とは**別の
// UUID・別のユニバーサル名**でなければならない（1 モジュールが 2 つの拡張機能を
// 登録する形）。
//
// NOLINT: IMPLEMENT_VWVSFunctionsExtension は SDK のマクロで、展開の中に clang-tidy が
// const を求める `static VWIID iid` がある（マクロ側のコード）。
// NOLINTBEGIN(misc-const-correctness)
// UUID: 6f1a9c84-2d57-4c1b-9f30-7ab5c6e21d48
IMPLEMENT_VWVSFunctionsExtension(
	/*Extension class*/ vwprobe::CExtProbeLibrary,
	/*Event sink*/ vwprobe::CProbeLibrary_EventSink,
	/*Universal name*/ PLUGIN_LIBRARY_UNIVERSAL_NAME,
	/*Version*/ 1,
	/*UUID*/ 0x6f1a9c84, 0x2d57, 0x4c1b, 0x9f, 0x30, 0x7a, 0xb5, 0xc6, 0xe2, 0x1d, 0x48);
// NOLINTEND(misc-const-correctness)
