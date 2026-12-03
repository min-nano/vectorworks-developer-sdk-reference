//
//	ProbeLibraryTypes.h
//
//	**調査の間だけ**殻に載せる「呼ばれる側」（issue #335）。`ISDK::CallPluginLibrary` で
//	型ごとに値が往復するか・名前が重なったらどうなるかを測るためのルーチン群。
//	**PR をマージする前に外す**（ModuleMain.cpp の冒頭の方針と同じ）。
//
//	型ごとのルーチン（`VwSdkProbes_T_<型>`）は**どれも同じ実装**（`Typed`）で、
//	VWFC の getter を使わず生の `PluginLibraryArgTable` を `argType` で読み分ける——
//	呼ぶ側がどの型を立てて来ても落ちずに、**届いたもの（型と値）をそのまま記録**できる
//	ように。記録は `VwSdkProbes_Trace` で読み出す。
//
//	書き戻しの決まり（呼ぶ側はこれで期待値を計算する）:
//	  出力（…Var…）  第 1 引数（入力）の値を f で変えて書く
//	  入出力（…InOut…）自分の値を g で変えて書く
//	  戻り値          第 1 引数をそのまま写す（型も第 1 引数の argType）
//
//	| 族 | f（出力） | g（入出力） |
//	| --- | --- | --- |
//	| 整数・長整数・色番号 | +1 | +10 |
//	| 実数・角度・距離 | ×2 | +0.5 |
//	| 真偽 | 否定 | 否定 |
//	| 文字（UCChar） | +1 | +1 |
//	| 文字列 | "out:" を前に | "!" を後ろに |
//	| 2 次元の点 | (x+1, y+2) | (x×2, y×2) |
//	| 3 次元の点・ベクトル | (x+1, y+2, z+3) | (x×2, y×2, z×2) |
//	| RGB（colorVar） | 各成分 +1 | 各成分 +1 |
//	| ハンドル・ポインタ | そのまま | そのまま |
//

#pragma once

#include "VectorworksSDK.h"

#include <string>

#if GS_MAC
#	include <dlfcn.h>
#endif

namespace vwprobe
{
	namespace libtypes
	{
		using VWFC::PluginSupport::VWPluginLibraryArgTable;

		// 型ごとのルーチンの実装（全部同じ）。
		void Typed(VWPluginLibraryArgTable& argTable);

		// 直前の Typed の記録を戻り値（kCharDynarrayArgType）で返す。
		void Trace(VWPluginLibraryArgTable& argTable);

		// 1 引数の型と値を 1 行に書く（呼ぶ側のログと同じ書式にしたいので公開）。
		std::string Describe(const PluginLibraryArg& arg);
	} // namespace libtypes

	// このモジュール（殻 / twin）のファイルのパス。「どちらのモジュールが呼ばれたか」を
	// 呼ぶ側に返すのに使う。
	inline std::string ThisModulePath()
	{
#if GS_MAC
		Dl_info info = {};
		if (dladdr(reinterpret_cast<const void*>(&ThisModulePath), &info) == 0 ||
			info.dli_fname == nullptr)
			return "?";
		return info.dli_fname;
#else
		constexpr DWORD kLookUp =
			GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT;
		HMODULE self = nullptr;
		if (!GetModuleHandleExA(kLookUp, reinterpret_cast<LPCSTR>(&ThisModulePath), &self))
			return "?";
		char path[MAX_PATH] = {};
		const DWORD n = GetModuleFileNameA(self, path, MAX_PATH);
		return std::string(path, n);
#endif
	}
} // namespace vwprobe
