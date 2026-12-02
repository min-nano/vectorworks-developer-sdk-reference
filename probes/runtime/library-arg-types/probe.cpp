//
//	probes/runtime/library-arg-types/probe.cpp
//
//	[issue #335] CallPluginLibrary の型ごとの受け渡し・名前の重複・登録されたシグネチャの
//	読み取りを測る。呼ばれる側は殻（plugin/src/ProbeLibrary.cpp の VwSdkProbes_T_* ほか。
//	調査の間だけ）と twin（plugin/src/twin。手で Plug-ins へ置いたときだけ居る）。
//
//	呼ばれる側の書き戻しの決まり（plugin/src/ProbeLibraryTypes.h）:
//	  出力 = f(入力)、入出力 = g(自分)、戻り値 = 入力をそのまま（型も入力の argType）。
//	  f: 整数 +1 / 実数 ×2 / 真偽 否定 / 文字列 "out:"+ / 点 (x+1,y+2[,z+3]) / RGB 各 +1
//	  g: 整数 +10 / 実数 +0.5 / 真偽 否定 / 文字列 +"!" / 点 ×2 / RGB 各 +1
//	呼ばれる側が見たもの（型と値）は VwSdkProbes_Trace で読み戻し、`trace:` の行に出す。
//
//	**呼ばれる側の名前はここへ書き写す**（殻のヘッダは include できない。
//	probes/runtime/README.md）。
//

#include "Probe.h"

#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <limits>
#include <sstream>
#include <string>

namespace
{
	using VWFC::PluginSupport::VWPluginLibraryArgTable;
	using ArgSetup = std::function<void(PluginLibraryArgTable&)>;

	std::string LatRealText(double v)
	{
		char buf[64];
		std::snprintf(buf, sizeof(buf), "%.17g", v);
		std::uint64_t bits = 0;
		std::memcpy(&bits, &v, sizeof(bits));
		char hex[32];
		std::snprintf(hex, sizeof(hex), "[%016llx]", static_cast<unsigned long long>(bits));
		return std::string(buf) + hex;
	}

	std::string LatUtf8(const TXString& s)
	{
		const char* p = static_cast<const char*>(s);
		return p != nullptr ? std::string(p) : std::string();
	}

	std::uint64_t LatFnv(const std::string& s)
	{
		std::uint64_t h = 1469598103934665603ULL;
		for (unsigned char c : s)
		{
			h ^= c;
			h *= 1099511628211ULL;
		}
		return h;
	}

	std::string LatHex(std::uint64_t v)
	{
		char buf[32];
		std::snprintf(buf, sizeof(buf), "%016llx", static_cast<unsigned long long>(v));
		return buf;
	}

	// 呼ぶ側から見た 1 欄。呼ばれる側の Describe と同じ書式に寄せてある（見比べるため）。
	std::string LatDescribe(const PluginLibraryArg& a)
	{
		const short t = a.argType;
		std::string s = "t=" + std::to_string(t) + " ";
		switch (t)
		{
		case kNullArgType:
			return s + "(null)";
		case kIntegerArgType:
		case kIntegerVarArgType:
		case kIntegerInOutArgType:
			return s + "int=" + std::to_string(a.intValue);
		case kColorArgType:
		case kColorVarArgType:
			return s + "int=" + std::to_string(a.intValue) +
				   " rgb=" + std::to_string(a.colorVar.redValue) + "," +
				   std::to_string(a.colorVar.greenValue) + "," +
				   std::to_string(a.colorVar.blueValue);
		case kLongArgType:
		case kLongVarArgType:
		case kLongInOutArgType:
			return s + "long=" + std::to_string(a.longValue);
		case kRealArgType:
		case kRealVarArgType:
		case kRealInOutArgType:
		case kAngleArgType:
		case kDistanceArgType:
			return s + "real=" + LatRealText(a.realValue);
		case kBooleanArgType:
		case kBooleanVarArgType:
		case kBooleanInOutArgType:
			return s + "bool=" + std::to_string(int(a.boolValue));
		case kCharArgType:
		case kCharVarArgType:
			return s + "char=" + std::to_string(unsigned(a.charValue));
		case kStringArgType:
		case kStringVarArgType:
		case kStringInOutArgType:
		case kCharDynarrayArgType:
		case kCharDynarrayVarArgType:
		case kCharDynarrayInOutArgType:
		{
			const std::string u = LatUtf8(a.strValue);
			return s + "str.len16=" + std::to_string(a.strValue.GetLength()) +
				   " len8=" + std::to_string(u.size()) + " fnv=" + LatHex(LatFnv(u)) + " head=\"" +
				   u.substr(0, 24) + "\"";
		}
		case kPointArgType:
		case kGlobalPointArgType:
		case kGlobalPointVarArgType:
		case kGlobalPointInOutArgType:
		case kPointRecArgType:
		case kPointRecVarArgType:
			return s + "pt=" + LatRealText(a.ptValue.x) + "," + LatRealText(a.ptValue.y);
		case k3DPointArgType:
		case k3DPointVarArgType:
		case kPoint3DRecArgType:
		case kPoint3DRecVarArgType:
			return s + "pt3=" + LatRealText(a.pt3Value.x) + "," + LatRealText(a.pt3Value.y) + "," +
				   LatRealText(a.pt3Value.z);
		case kVectorArgType:
		case kVectorVarArgType:
		case kVectorInOutArgType:
			return s + "vec=" + LatRealText(a.vecValue.x) + "," + LatRealText(a.vecValue.y) + "," +
				   LatRealText(a.vecValue.z);
		case kRGBColorRecArgType:
		case kRGBColorRecVarArgType:
			return s + "rgb=" + std::to_string(a.colorVar.redValue) + "," +
				   std::to_string(a.colorVar.greenValue) + "," +
				   std::to_string(a.colorVar.blueValue);
		case kHandleArgType:
		case kHandleVarArgType:
		case kHandleInOutArgType:
		{
			char p[32];
			std::snprintf(p, sizeof(p), "%p", static_cast<void*>(a.handleValue));
			return s + "handle=" + p;
		}
		default:
			return s + "(?)";
		}
	}

	std::string LatTrace()
	{
		VWPluginLibraryArgTable t;
		if (!gSDK->CallPluginLibrary(TXString("VwSdkProbes_Trace"), t, 0))
			return "(Trace を呼べなかった)";
		return LatUtf8(static_cast<PluginLibraryArgTable*>(t)->functionResult.strValue);
	}

	// 1 回呼んで、戻り値・各欄（呼んだ後）・結果欄・呼ばれた側の記録を出す。
	bool LatCall(vwprobe::Report& probe, const std::string& label, const char* routine,
				 const ArgSetup& setup, bool withTrace = true)
	{
		VWPluginLibraryArgTable table;
		PluginLibraryArgTable* raw = table;
		setup(*raw);
		char head[64];
		std::snprintf(head, sizeof(head), " table=%p", static_cast<void*>(raw));
		const auto t0 = std::chrono::steady_clock::now();
		const bool ok = gSDK->CallPluginLibrary(TXString(routine), raw, 0);
		const auto us = std::chrono::duration_cast<std::chrono::microseconds>(
							std::chrono::steady_clock::now() - t0)
							.count();
		probe.log("[" + label + "] " + routine + " ok=" + (ok ? "true" : "false") +
				  " us=" + std::to_string(us) + head);
		for (int i = 0; i < kMaxPluginLibraryArgs; ++i)
			if (raw->args[i].argType != kNullArgType)
				probe.log("  a" + std::to_string(i) + " " + LatDescribe(raw->args[i]));
		probe.log("  r  " + LatDescribe(raw->functionResult));
		if (withTrace)
			probe.log("  trace: " + LatTrace());
		return ok;
	}

	// 名前だけを呼んで結果の文字列を出す（引数なし）。
	void LatName(vwprobe::Report& probe, const std::string& label, const std::string& routine)
	{
		VWPluginLibraryArgTable table;
		PluginLibraryArgTable* raw = table;
		const bool ok = gSDK->CallPluginLibrary(TXString(routine.c_str()), raw, 0);
		probe.log("[" + label + "] len=" + std::to_string(routine.size()) +
				  " ok=" + (ok ? "true" : "false") + " r " + LatDescribe(raw->functionResult));
	}

	std::string LatAscii(size_t n)
	{
		std::string s;
		s.reserve(n);
		for (size_t i = 0; i < n; ++i)
			s.push_back(static_cast<char>('a' + (i % 26)));
		return s;
	}

	void LatStrings(vwprobe::Report& probe, const char* routine, EPluginLibraryArgType tin,
					EPluginLibraryArgType tout, EPluginLibraryArgType tio)
	{
		const std::string jp =
			"日本語テキスト・半角ｶﾅ・絵文字😀👨‍👩‍👧";
		struct Sample
		{
			const char* label;
			std::string text;
		};
		const Sample samples[] = {
			{"ascii0", ""},
			{"ascii255", LatAscii(255)},
			{"ascii256", LatAscii(256)},
			{"ascii4096", LatAscii(4096)},
			{"ascii65536", LatAscii(65536)},
			{"ascii1MiB", LatAscii(1024 * 1024)},
			{"utf8-jp", jp},
			{"utf8-jp300",
			 [&]
			 {
				 std::string s;
				 while (s.size() < 900)
					 s += jp;
				 return s;
			 }()},
		};
		for (const Sample& sm : samples)
		{
			probe.log("  input " + std::string(sm.label) + " len8=" +
					  std::to_string(sm.text.size()) + " fnv=" + LatHex(LatFnv(sm.text)) +
					  " out.expect.fnv=" + LatHex(LatFnv("out:" + sm.text)) +
					  " io.expect.fnv=" + LatHex(LatFnv("io:" + sm.text + "!")));
			LatCall(probe, std::string(routine) + "/" + sm.label, routine,
					[&](PluginLibraryArgTable& t)
					{
						t.args[0].argType = tin;
						t.args[0].strValue = TXString(sm.text.c_str());
						t.args[1].argType = tout;
						t.args[2].argType = tio;
						t.args[2].strValue = TXString(("io:" + sm.text).c_str());
					});
		}
	}

	void LatReals(vwprobe::Report& probe)
	{
		const double values[] = {1.25,
								 0.0,
								 -0.0,
								 -3.5,
								 1e308,
								 std::numeric_limits<double>::max(),
								 5e-324,
								 1e-300,
								 std::numeric_limits<double>::infinity(),
								 std::numeric_limits<double>::quiet_NaN()};
		for (double v : values)
			LatCall(probe, "Real " + LatRealText(v), "VwSdkProbes_T_Real",
					[&](PluginLibraryArgTable& t)
					{
						t.args[0].argType = kRealArgType;
						t.args[0].realValue = v;
						t.args[1].argType = kRealVarArgType;
						t.args[1].realValue = 111;
						t.args[2].argType = kRealInOutArgType;
						t.args[2].realValue = v;
					});
	}

	// 角度・距離・点を 1 周。
	void LatGeometry(vwprobe::Report& probe, const std::string& tag)
	{
		LatCall(probe, tag + " Angle", "VwSdkProbes_T_Angle",
				[](PluginLibraryArgTable& t)
				{
					t.args[0].argType = kAngleArgType;
					t.args[0].realValue = 30.0;
				});
		LatCall(probe, tag + " Distance", "VwSdkProbes_T_Distance",
				[](PluginLibraryArgTable& t)
				{
					t.args[0].argType = kDistanceArgType;
					t.args[0].realValue = 1000.0;
				});
		LatCall(probe, tag + " Point", "VwSdkProbes_T_Point",
				[](PluginLibraryArgTable& t)
				{
					t.args[0].argType = kPointArgType;
					t.args[0].ptValue.x = 100;
					t.args[0].ptValue.y = 200;
					t.args[1].argType = kGlobalPointVarArgType;
					t.args[2].argType = kGlobalPointInOutArgType;
					t.args[2].ptValue.x = 3;
					t.args[2].ptValue.y = 4;
				});
		LatCall(probe, tag + " GlobalPoint", "VwSdkProbes_T_GlobalPoint",
				[](PluginLibraryArgTable& t)
				{
					t.args[0].argType = kGlobalPointArgType;
					t.args[0].ptValue.x = 100;
					t.args[0].ptValue.y = 200;
					t.args[1].argType = kGlobalPointVarArgType;
					t.args[2].argType = kGlobalPointInOutArgType;
					t.args[2].ptValue.x = 3;
					t.args[2].ptValue.y = 4;
				});
		LatCall(probe, tag + " 3DPoint", "VwSdkProbes_T_3DPoint",
				[](PluginLibraryArgTable& t)
				{
					t.args[0].argType = k3DPointArgType;
					t.args[0].pt3Value.x = 10;
					t.args[0].pt3Value.y = 20;
					t.args[0].pt3Value.z = 30;
					t.args[1].argType = k3DPointVarArgType;
				});
		LatCall(probe, tag + " PointRec", "VwSdkProbes_T_PointRec",
				[](PluginLibraryArgTable& t)
				{
					t.args[0].argType = kPointRecArgType;
					t.args[0].ptValue.x = 100;
					t.args[0].ptValue.y = 200;
					t.args[1].argType = kPointRecVarArgType;
				});
		LatCall(probe, tag + " Point3DRec", "VwSdkProbes_T_Point3DRec",
				[](PluginLibraryArgTable& t)
				{
					t.args[0].argType = kPoint3DRecArgType;
					t.args[0].pt3Value.x = 10;
					t.args[0].pt3Value.y = 20;
					t.args[0].pt3Value.z = 30;
					t.args[1].argType = kPoint3DRecVarArgType;
				});
	}

	// 拡張機能の実体を引く（3. 登録されたシグネチャの読み取り）。
	void LatDumpExtension(vwprobe::Report& probe,
						  VectorWorks::Extension::IExtensionVSFunctions* ext, bool all)
	{
		const size_t n = ext->GetFunctionsCount();
		probe.log("    universal=\"" + LatUtf8(ext->GetUniversalName()) +
				  "\" functions=" + std::to_string(n));
		for (size_t f = 0; f < n; ++f)
		{
			const std::string name = LatUtf8(ext->GetFunctionName(f));
			if (!all && f >= 3 && name.rfind("VwSdkProbes", 0) != 0)
				continue;
			std::string line = "    [" + std::to_string(f) + "] " + name +
							   " scope=" + std::to_string(int(ext->GetFunctionScope(f))) +
							   " ret=" + (ext->GetFunctionHasReturnValue(f) ? "true" : "false") +
							   " params=" + std::to_string(ext->GetFunctionParamsCount(f)) + " (";
			for (size_t p = 0; p < ext->GetFunctionParamsCount(f); ++p)
				line += (p ? ", " : "") + LatUtf8(ext->GetFunctionParamName(f, p)) + ":" +
						std::to_string(ext->GetFunctionParamType(f, p));
			probe.log(line + ")");
		}
	}

	std::string LatIid(const VWIID& iid)
	{
		char buf[64];
		std::snprintf(buf, sizeof(buf), "%08x-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x",
					  unsigned(iid.data1), unsigned(iid.data2), unsigned(iid.data3), iid.data4[0],
					  iid.data4[1], iid.data4[2], iid.data4[3], iid.data4[4], iid.data4[5],
					  iid.data4[6], iid.data4[7]);
		return buf;
	}
} // namespace

VW_PROBE("library-arg-types", "ライブラリ呼び出しの型と名前", "型・名前の重複・署名を測る")
{
	using namespace VectorWorks::Extension;

	// ------------------------------------------------------------------ 1. 型ごと
	probe.log("== 1. 型ごとの往復 ==");
	LatCall(probe, "Integer", "VwSdkProbes_T_Integer",
			[](PluginLibraryArgTable& t)
			{
				t.args[0].argType = kIntegerArgType;
				t.args[0].intValue = -32768;
				t.args[1].argType = kIntegerVarArgType;
				t.args[1].intValue = -1;
				t.args[2].argType = kIntegerInOutArgType;
				t.args[2].intValue = 7;
			});
	LatCall(probe, "Long", "VwSdkProbes_T_Long",
			[](PluginLibraryArgTable& t)
			{
				t.args[0].argType = kLongArgType;
				t.args[0].longValue = 2147483646;
				t.args[1].argType = kLongVarArgType;
				t.args[2].argType = kLongInOutArgType;
				t.args[2].longValue = -1000;
			});
	LatReals(probe);
	for (int b = 0; b < 2; ++b)
		LatCall(probe, "Boolean", "VwSdkProbes_T_Boolean",
				[&](PluginLibraryArgTable& t)
				{
					t.args[0].argType = kBooleanArgType;
					t.args[0].boolValue = b != 0;
					t.args[1].argType = kBooleanVarArgType;
					t.args[2].argType = kBooleanInOutArgType;
					t.args[2].boolValue = b == 0;
				});
	// 真偽に 0/1 以外を入れたら（呼ぶ側が bool 以外の値を詰めたら）。
	LatCall(probe, "Boolean raw=2", "VwSdkProbes_T_Boolean",
			[](PluginLibraryArgTable& t)
			{
				t.args[0].argType = kBooleanArgType;
				t.args[0].boolValue = 2;
				t.args[1].argType = kBooleanVarArgType;
				t.args[2].argType = kBooleanInOutArgType;
				t.args[2].boolValue = 2;
			});

	probe.log("== 1. 文字列（kStringArgType 系） ==");
	LatStrings(probe, "VwSdkProbes_T_String", kStringArgType, kStringVarArgType,
			   kStringInOutArgType);
	probe.log("== 1. 文字列（kCharDynarrayArgType 系） ==");
	LatStrings(probe, "VwSdkProbes_T_DynChar", kCharDynarrayArgType, kCharDynarrayVarArgType,
			   kCharDynarrayInOutArgType);
	// 呼ぶ側が setter を使ったら（SetArgString / SetArgDynArrayChar の立てる型）。
	{
		VWPluginLibraryArgTable t;
		t.GetArgument(0).SetArgString(TXString("abc"));
		t.GetArgument(1).SetArgDynArrayChar(TXString("abc"));
		t.GetArgument(2).SetArgDynArrayCharVar(TXString("abc"));
		probe.log(
			"setter: SetArgString→" + LatDescribe(static_cast<PluginLibraryArgTable*>(t)->args[0]) +
			" SetArgDynArrayChar→" + LatDescribe(static_cast<PluginLibraryArgTable*>(t)->args[1]) +
			" SetArgDynArrayCharVar→" +
			LatDescribe(static_cast<PluginLibraryArgTable*>(t)->args[2]));
	}

	probe.log("== 1. 角度・距離・点（既定の図面） ==");
	WorldPt origin0;
	gSDK->GetUserOrigin(origin0);
	UnitsType units0;
	gSDK->GetUnits(units0);
	probe.log("user origin=" + LatRealText(origin0.x) + "," + LatRealText(origin0.y) +
			  " unitsPerInch=" + LatRealText(units0.unitsPerInch));
	LatGeometry(probe, "default");

	probe.log("== 1. 角度・距離・点（ユーザー原点を (1000, 2000) へずらして） ==");
	gSDK->SetUserOrigin(WorldPt(1000, 2000));
	{
		WorldPt o;
		gSDK->GetUserOrigin(o);
		probe.log("user origin=" + LatRealText(o.x) + "," + LatRealText(o.y));
	}
	LatGeometry(probe, "origin");
	gSDK->SetUserOrigin(origin0);

	probe.log("== 1. ベクトル・色・文字・ハンドル ==");
	LatCall(probe, "Vector", "VwSdkProbes_T_Vector",
			[](PluginLibraryArgTable& t)
			{
				t.args[0].argType = kVectorArgType;
				t.args[0].vecValue.x = 0.6;
				t.args[0].vecValue.y = 0.8;
				t.args[0].vecValue.z = 0;
				t.args[1].argType = kVectorVarArgType;
				t.args[2].argType = kVectorInOutArgType;
				t.args[2].vecValue.x = 1;
				t.args[2].vecValue.y = 2;
				t.args[2].vecValue.z = 3;
			});
	LatCall(probe, "Color", "VwSdkProbes_T_Color",
			[](PluginLibraryArgTable& t)
			{
				t.args[0].argType = kColorArgType;
				t.args[0].intValue = 5;
				t.args[1].argType = kColorVarArgType;
			});
	LatCall(probe, "RGBColor", "VwSdkProbes_T_RGBColor",
			[](PluginLibraryArgTable& t)
			{
				t.args[0].argType = kRGBColorRecArgType;
				t.args[0].colorVar.redValue = 65535;
				t.args[0].colorVar.greenValue = 32768;
				t.args[0].colorVar.blueValue = 0;
				t.args[1].argType = kRGBColorRecVarArgType;
			});
	LatCall(probe, "Char", "VwSdkProbes_T_Char",
			[](PluginLibraryArgTable& t)
			{
				t.args[0].argType = kCharArgType;
				t.args[0].charValue = 0x3042; // あ
				t.args[1].argType = kCharVarArgType;
			});
	{
		MCObjectHandle h = gSDK->CreateLocus(WorldPt(0, 0));
		char hp[32];
		std::snprintf(hp, sizeof(hp), "%p", static_cast<void*>(h));
		probe.log(std::string("locus handle=") + hp);
		LatCall(probe, "Handle", "VwSdkProbes_T_Handle",
				[&](PluginLibraryArgTable& t)
				{
					t.args[0].argType = kHandleArgType;
					t.args[0].handleValue = reinterpret_cast<GSHandle>(h);
					t.args[1].argType = kHandleVarArgType;
					t.args[2].argType = kHandleInOutArgType;
					t.args[2].handleValue = reinterpret_cast<GSHandle>(h);
				});
	}

	probe.log("== 1. 登録と違う型・本数で呼ぶ ==");
	LatCall(probe, "Real に Long", "VwSdkProbes_T_Real",
			[](PluginLibraryArgTable& t)
			{
				t.args[0].argType = kLongArgType;
				t.args[0].longValue = 7;
			});
	LatCall(probe, "Long に引数なし", "VwSdkProbes_T_Long", [](PluginLibraryArgTable&) {});
	LatCall(probe, "Long に 6 本", "VwSdkProbes_T_Long",
			[](PluginLibraryArgTable& t)
			{
				for (int i = 0; i < 6; ++i)
				{
					t.args[i].argType = kLongArgType;
					t.args[i].longValue = i;
				}
			});
	LatCall(probe, "String に DynChar 1000 文字", "VwSdkProbes_T_String",
			[](PluginLibraryArgTable& t)
			{
				t.args[0].argType = kCharDynarrayArgType;
				t.args[0].strValue = TXString(LatAscii(1000).c_str());
			});
	probe.log("-- 呼ばれた側が VWFC の getter で読む --");
	LatCall(
		probe, "GetLong に Real 1.5", "VwSdkProbes_GetLong",
		[](PluginLibraryArgTable& t)
		{
			t.args[0].argType = kRealArgType;
			t.args[0].realValue = 1.5;
		},
		false);
	LatCall(
		probe, "GetLong に Integer 9", "VwSdkProbes_GetLong",
		[](PluginLibraryArgTable& t)
		{
			t.args[0].argType = kIntegerArgType;
			t.args[0].intValue = 9;
		},
		false);
	LatCall(
		probe, "GetReal に Long 7", "VwSdkProbes_GetReal",
		[](PluginLibraryArgTable& t)
		{
			t.args[0].argType = kLongArgType;
			t.args[0].longValue = 7;
		},
		false);
	LatCall(
		probe, "GetString に Long 7", "VwSdkProbes_GetString",
		[](PluginLibraryArgTable& t)
		{
			t.args[0].argType = kLongArgType;
			t.args[0].longValue = 7;
			t.args[0].strValue = TXString("hidden");
		},
		false);

	// ------------------------------------------------------------------ 2. 名前
	probe.log("== 2. 名前 ==");
	for (const char* n : {"VwSdkProbes_Echo", "vwsdkprobes_echo", "VWSDKPROBES_ECHO"})
		LatCall(
			probe, "大小", n,
			[](PluginLibraryArgTable& t)
			{
				t.args[0].argType = kStringArgType;
				t.args[0].strValue = TXString("x");
			},
			false);
	LatName(probe, "同じモジュールで 2 回", "VwSdkProbes_DupSame");
	LatName(probe, "殻と twin が同じ名前", "VwSdkProbes_Who");
	LatName(probe, "twin だけ", "VwSdkProbesTwin_Hello");
	LatName(probe, "内蔵の VS 関数と同じ名前", "Concat");
	LatCall(
		probe, "内蔵のライブラリルーチンと同じ名前", "CC_GetSignalData",
		[](PluginLibraryArgTable& t)
		{
			t.args[0].argType = kStringArgType;
			t.args[0].strValue = TXString("VwSdkProbesNoSuchSignal");
			t.args[1].argType = kIntegerArgType;
			t.args[1].intValue = 1;
		},
		false);
	// CallPluginLibrary の第 3 引数 status を変えて scope 2 / 255 を呼ぶ。
	for (const char* n : {"VwSdkProbes_Scope2", "VwSdkProbes_Scope255"})
		for (Sint32 status : {1, 2, 3, 255, -1})
		{
			VWPluginLibraryArgTable table;
			PluginLibraryArgTable* raw = table;
			const bool ok = gSDK->CallPluginLibrary(TXString(n), raw, status);
			probe.log(std::string("[status] ") + n + " status=" + std::to_string(status) +
					  " ok=" + (ok ? "true" : "false") + " r " + LatDescribe(raw->functionResult));
		}
	for (const char* n :
		 {"VwSdkProbes_Scope0", "VwSdkProbes_Scope1", "VwSdkProbes_Scope2", "VwSdkProbes_Scope255"})
		LatName(probe, "scope", n);
	for (const char* n :
		 {"VwSdkProbes.Dot", "VwSdkProbes Space", "VwSdkProbes_日本語", "VwSdkProbes-Hyphen"})
		LatName(probe, "文字", n);
	LatName(probe, "長さ", "VwSdkProbes_L63" + std::string(63 - 15, 'x'));
	LatName(probe, "長さ", "VwSdkProbes_L64" + std::string(64 - 15, 'x'));
	LatName(probe, "長さ", "VwSdkProbes_L255" + std::string(255 - 16, 'x'));
	LatName(probe, "長さ", "VwSdkProbes_L300" + std::string(300 - 16, 'x'));
	LatName(probe, "長さ（L255 の先頭 63 文字）",
			("VwSdkProbes_L255" + std::string(255 - 16, 'x')).substr(0, 63));

	// ------------------------------------------------------------------ 4. VerifyLibraryRoutine
	probe.log("== 4. VerifyLibraryRoutine（Python の vs 経由） ==");
	{
		std::error_code ec;
		const std::filesystem::path out =
			std::filesystem::temp_directory_path(ec) / "VwSdkProbes-verify-335.txt";
		std::filesystem::remove(out, ec);
		std::string script =
			"import vs\n"
			"names = ['VwSdkProbes_Echo','VwSdkProbes_T_Long','VwSdkProbes_VSOnly','Concat',"
			"'CC_GetSignalData','VwSdkProbes_Who','vwsdkprobes_echo','VwSdkProbes.Dot',"
			"'VwSdkProbes_NoSuch_335','Layer','VwSdkProbes_Scope0','VwSdkProbes_Scope1',"
			"'VwSdkProbes_Scope2','VwSdkProbes_Scope255']\n"
			"with open(r'" +
			out.string() +
			"', 'w') as f:\n"
			"    for n in names:\n"
			"        try:\n"
			"            f.write(n + '=' + str(vs.VerifyLibraryRoutine(n)) + '\\n')\n"
			"        except Exception as e:\n"
			"            f.write(n + '=EXC ' + repr(e) + '\\n')\n"
			"    for n in ['VwSdkProbes_Echo', 'VwSdkProbes_Scope1', 'VwSdkProbes_T_Long']:\n"
			"        f.write('hasattr ' + n + '=' + str(hasattr(vs, n)) + '\\n')\n"
			"    try:\n"
			"        f.write('vs.VwSdkProbes_Echo=' + repr(vs.VwSdkProbes_Echo('py')) + '\\n')\n"
			"    except Exception as e:\n"
			"        f.write('vs.VwSdkProbes_Echo=EXC ' + repr(e) + '\\n')\n"
			"    try:\n"
			"        f.write('vs.Concat=' + repr(vs.Concat('a', 'b')) + '\\n')\n"
			"    except Exception as e:\n"
			"        f.write('vs.Concat=EXC ' + repr(e) + '\\n')\n";
		VCOMPtr<VectorWorks::Scripting::IPythonScriptEngine> py(
			VectorWorks::Scripting::IID_PythonScriptEngine);
		if (!py)
			probe.log("IPythonScriptEngine を引けなかった");
		else
		{
			const VCOMError e1 = py->ScriptContext_Begin(TXString(script.c_str()));
			const VCOMError e2 = py->ScriptContext_Run();
			probe.log("ScriptContext_Begin=" + std::to_string(e1) + " Run=" + std::to_string(e2));
			std::ifstream in(out);
			std::string line;
			bool any = false;
			while (std::getline(in, line))
			{
				probe.log("  " + line);
				any = true;
			}
			if (!any)
				probe.log("  （結果ファイルが空 / 無い）");
		}
	}

	// ------------------------------------------------------------------ 3. 署名の読み取り
	probe.log("== 3. 登録されたシグネチャの読み取り ==");
	LatName(probe, "実体（前）", "VwSdkProbes_Instance");
	{
		// 3-1. UUID を知っていれば GS_VWQueryInterface で引ける。
		const VWIID shellIid = {
			0x6f1a9c84, 0x2d57, 0x4c1b, {0x9f, 0x30, 0x7a, 0xb5, 0xc6, 0xe2, 0x1d, 0x48}};
		IVWUnknown* unk = nullptr;
		const VCOMError err = ::GS_VWQueryInterface(shellIid, &unk);
		char p[32];
		std::snprintf(p, sizeof(p), "%p", static_cast<void*>(unk));
		probe.log("3-1 GS_VWQueryInterface(殻の UUID) err=" + std::to_string(err) + " ptr=" + p);
		if (err == kVCOMError_NoError && unk != nullptr)
		{
			auto* ext = static_cast<IExtensionVSFunctions*>(unk);
			LatDumpExtension(probe, ext, true);
			LatName(probe, "実体（引いている間）", "VwSdkProbes_Instance");
			unk->Release();
		}
		char path[1024] = {};
		const size_t n = ::GS_VWGetInterfaceModulePath(shellIid, path, sizeof(path));
		probe.log("3-1 GS_VWGetInterfaceModulePath n=" + std::to_string(n) + " \"" + path + "\"");
	}
	LatName(probe, "実体（Release の後）", "VwSdkProbes_Instance");
	{
		// 3-2. ユニバーサル名から。
		VCOMPtr<IExtendedProps> props(IID_ExtendedProps);
		if (!props)
			probe.log("3-2 IExtendedProps を引けなかった");
		else
		{
			for (const char* un : {"CExtVSFuncVwSdkProbes", "CExtVSFuncVwSdkProbesTwin",
								   "CExtMenuVwSdkProbes", "NoSuchUniversalName335"})
			{
				IExtension* ext = props->GetExtensionByName(TXString(un));
				char p[32];
				std::snprintf(p, sizeof(p), "%p", static_cast<void*>(ext));
				probe.log(std::string("3-2 GetExtensionByName(\"") + un + "\") = " + p);
				if (ext != nullptr && std::strstr(un, "VSFunc") != nullptr)
					LatDumpExtension(probe, static_cast<IExtensionVSFunctions*>(ext), false);
			}
		}
	}
	{
		// 3-3. 群（GROUPID_ExtensionVSFunctions）の中を全部並べる——名前から引けるか。
		const size_t count = ::GS_VWGetContainerInterfacesCount(GROUPID_ExtensionVSFunctions);
		probe.log("3-3 GS_VWGetContainerInterfacesCount(VSFunctions) = " + std::to_string(count));
		size_t totalFunctions = 0;
		for (size_t i = 0; i < count; ++i)
		{
			const VWIID iid = ::GS_VWGetContainerInterface(GROUPID_ExtensionVSFunctions, i);
			char path[1024] = {};
			::GS_VWGetInterfaceModulePath(iid, path, sizeof(path));
			const std::string sp = path;
			const bool ours = sp.find("VwSdkProbes") != std::string::npos;
			if (ours || i < 3)
				probe.log("  #" + std::to_string(i) + " " + LatIid(iid) + " " + sp);
			IVWUnknown* unk = nullptr;
			if (::GS_VWQueryInterface(iid, &unk) != kVCOMError_NoError || unk == nullptr)
			{
				probe.log("  #" + std::to_string(i) + " 引けなかった");
				continue;
			}
			auto* ext = static_cast<IExtensionVSFunctions*>(unk);
			const size_t nf = ext->GetFunctionsCount();
			totalFunctions += nf;
			for (size_t f = 0; f < nf; ++f)
			{
				const std::string name = LatUtf8(ext->GetFunctionName(f));
				if (name == "CC_GetSignalData" || name == "Concat" || name == "VwSdkProbes_Who" ||
					name == "VwSdkProbes_T_Real")
				{
					std::string line = "  found " + name + " in #" + std::to_string(i) + " " +
									   LatUtf8(ext->GetUniversalName()) +
									   " scope=" + std::to_string(int(ext->GetFunctionScope(f))) +
									   " (";
					for (size_t q = 0; q < ext->GetFunctionParamsCount(f); ++q)
						line += (q ? ", " : "") + LatUtf8(ext->GetFunctionParamName(f, q)) + ":" +
								std::to_string(ext->GetFunctionParamType(f, q));
					probe.log(line + ")");
				}
			}
			unk->Release();
		}
		probe.log("3-3 関数の総数 = " + std::to_string(totalFunctions));
	}
	LatName(probe, "実体（最後）", "VwSdkProbes_Instance");

	// 自動で開いた undo イベントを閉じる（CreateLocus。probes/runtime/README.md）。
	gSDK->EndUndoEvent();
}
