//
//	ProbeLibraryTypes.cpp
//
//	型ごとのルーチンの実装（issue #335。調査の間だけ）。設計は ProbeLibraryTypes.h。
//

#include "PluginPrefix.h"

#include "ProbeLibraryTypes.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

namespace vwprobe
{
	namespace libtypes
	{
		namespace
		{
			enum class Family
			{
				None,
				Int16,	// intValue
				Long,	// longValue
				Real,	// realValue
				Bool,	// boolValue
				Char,	// charValue
				Str,	// strValue
				Pt2,	// ptValue
				Pt3,	// pt3Value
				Vec,	// vecValue
				Rgb,	// colorVar
				Handle, // handleValue
				Ptr,	// ptrValue
				Unknown
			};

			enum class Role
			{
				In,
				Out,
				InOut
			};

			Family FamilyOf(EPluginLibraryArgType t)
			{
				switch (t)
				{
				case kNullArgType:
					return Family::None;
				case kIntegerArgType:
				case kIntegerVarArgType:
				case kIntegerInOutArgType:
				case kColorArgType:
				case kColorVarArgType:
					return Family::Int16;
				case kLongArgType:
				case kLongVarArgType:
				case kLongInOutArgType:
					return Family::Long;
				case kRealArgType:
				case kRealVarArgType:
				case kRealInOutArgType:
				case kAngleArgType:
				case kDistanceArgType:
					return Family::Real;
				case kBooleanArgType:
				case kBooleanVarArgType:
				case kBooleanInOutArgType:
					return Family::Bool;
				case kCharArgType:
				case kCharVarArgType:
					return Family::Char;
				case kStringArgType:
				case kStringVarArgType:
				case kStringInOutArgType:
				case kCharDynarrayArgType:
				case kCharDynarrayVarArgType:
				case kCharDynarrayInOutArgType:
				case kCharArrayVarArgType:
					return Family::Str;
				case kPointArgType:
				case kGlobalPointArgType:
				case kGlobalPointVarArgType:
				case kGlobalPointInOutArgType:
				case kPointRecArgType:
				case kPointRecVarArgType:
					return Family::Pt2;
				case k3DPointArgType:
				case k3DPointVarArgType:
				case kPoint3DRecArgType:
				case kPoint3DRecVarArgType:
					return Family::Pt3;
				case kVectorArgType:
				case kVectorVarArgType:
				case kVectorInOutArgType:
					return Family::Vec;
				case kRGBColorRecArgType:
				case kRGBColorRecVarArgType:
					return Family::Rgb;
				case kHandleArgType:
				case kHandleVarArgType:
				case kHandleInOutArgType:
					return Family::Handle;
				case kPointerArgType:
				case kPointerVarArgType:
					return Family::Ptr;
				default:
					return Family::Unknown;
				}
			}

			Role RoleOf(EPluginLibraryArgType t)
			{
				switch (t)
				{
				case kIntegerVarArgType:
				case kLongVarArgType:
				case kRealVarArgType:
				case kGlobalPointVarArgType:
				case k3DPointVarArgType:
				case kVectorVarArgType:
				case kBooleanVarArgType:
				case kStringVarArgType:
				case kCharVarArgType:
				case kCharDynarrayVarArgType:
				case kCharArrayVarArgType:
				case kHandleVarArgType:
				case kColorVarArgType:
				case kPointRecVarArgType:
				case kPoint3DRecVarArgType:
				case kRGBColorRecVarArgType:
				case kPointerVarArgType:
					return Role::Out;
				case kIntegerInOutArgType:
				case kLongInOutArgType:
				case kBooleanInOutArgType:
				case kRealInOutArgType:
				case kHandleInOutArgType:
				case kStringInOutArgType:
				case kCharDynarrayInOutArgType:
				case kGlobalPointInOutArgType:
				case kVectorInOutArgType:
					return Role::InOut;
				default:
					return Role::In;
				}
			}

			std::string Real(double v)
			{
				char buf[64];
				std::snprintf(buf, sizeof(buf), "%.17g", v);
				std::uint64_t bits = 0;
				std::memcpy(&bits, &v, sizeof(bits));
				char hex[32];
				std::snprintf(hex, sizeof(hex), "[%016llx]", static_cast<unsigned long long>(bits));
				return std::string(buf) + hex;
			}

			std::string Utf8(const TXString& s)
			{
				const char* p = static_cast<const char*>(s);
				return p != nullptr ? std::string(p) : std::string();
			}

			// FNV-1a（64 ビット）。長い文字列を「同じものが届いたか」で比べるため。
			std::uint64_t Fnv(const std::string& s)
			{
				std::uint64_t h = 1469598103934665603ULL;
				for (unsigned char c : s)
				{
					h ^= c;
					h *= 1099511628211ULL;
				}
				return h;
			}

			// 直前の Typed の記録。
			std::string& LastTrace()
			{
				static std::string trace;
				return trace;
			}

			void CopyValue(const PluginLibraryArg& from, PluginLibraryArg& to)
			{
				// 共用体はまるごと写す（どの族でも同じ）。文字列だけは外にある。
				to.argType = from.argType;
				std::memcpy(static_cast<void*>(&to.realValue) /*共用体の先頭*/,
							static_cast<const void*>(&from.realValue), sizeof(from.arrayVar));
				to.strValue = from.strValue;
			}

			// 出力（f）: 入力 in の値を変えて out へ。族が違えば何もしない。
			void WriteOut(const PluginLibraryArg& in, PluginLibraryArg& out)
			{
				const Family fam = FamilyOf(out.argType);
				if (FamilyOf(in.argType) != fam)
					return;
				switch (fam)
				{
				case Family::Int16:
					out.intValue = static_cast<short>(in.intValue + 1);
					break;
				case Family::Long:
					out.longValue = in.longValue + 1;
					break;
				case Family::Real:
					out.realValue = in.realValue * 2;
					break;
				case Family::Bool:
					out.boolValue = !in.boolValue;
					break;
				case Family::Char:
					out.charValue = static_cast<UCChar>(in.charValue + 1);
					break;
				case Family::Str:
					out.strValue = TXString("out:") + in.strValue;
					break;
				case Family::Pt2:
					out.ptValue.x = in.ptValue.x + 1;
					out.ptValue.y = in.ptValue.y + 2;
					break;
				case Family::Pt3:
					out.pt3Value.x = in.pt3Value.x + 1;
					out.pt3Value.y = in.pt3Value.y + 2;
					out.pt3Value.z = in.pt3Value.z + 3;
					break;
				case Family::Vec:
					out.vecValue.x = in.vecValue.x + 1;
					out.vecValue.y = in.vecValue.y + 2;
					out.vecValue.z = in.vecValue.z + 3;
					break;
				case Family::Rgb:
					out.colorVar.redValue = in.colorVar.redValue + 1;
					out.colorVar.greenValue = in.colorVar.greenValue + 1;
					out.colorVar.blueValue = in.colorVar.blueValue + 1;
					break;
				case Family::Handle:
					out.handleValue = in.handleValue;
					break;
				case Family::Ptr:
					out.ptrValue = in.ptrValue;
					break;
				default:
					break;
				}
			}

			// 入出力（g）: 自分の値を変える。
			void WriteInOut(PluginLibraryArg& io)
			{
				switch (FamilyOf(io.argType))
				{
				case Family::Int16:
					io.intValue = static_cast<short>(io.intValue + 10);
					break;
				case Family::Long:
					io.longValue += 10;
					break;
				case Family::Real:
					io.realValue += 0.5;
					break;
				case Family::Bool:
					io.boolValue = !io.boolValue;
					break;
				case Family::Char:
					io.charValue = static_cast<UCChar>(io.charValue + 1);
					break;
				case Family::Str:
					io.strValue += TXString("!");
					break;
				case Family::Pt2:
					io.ptValue.x *= 2;
					io.ptValue.y *= 2;
					break;
				case Family::Pt3:
					io.pt3Value.x *= 2;
					io.pt3Value.y *= 2;
					io.pt3Value.z *= 2;
					break;
				case Family::Vec:
					io.vecValue.x *= 2;
					io.vecValue.y *= 2;
					io.vecValue.z *= 2;
					break;
				case Family::Rgb:
					io.colorVar.redValue += 1;
					io.colorVar.greenValue += 1;
					io.colorVar.blueValue += 1;
					break;
				default:
					break;
				}
			}
		} // namespace

		std::string Describe(const PluginLibraryArg& arg)
		{
			std::string s = "t=" + std::to_string(arg.argType) + " ";
			switch (FamilyOf(arg.argType))
			{
			case Family::None:
				s += "(null)";
				break;
			case Family::Int16:
				s += "int=" + std::to_string(arg.intValue);
				// 色の Var は共用体のコメントでは colorVar とあるので、両方を見せる。
				if (arg.argType == kColorArgType || arg.argType == kColorVarArgType)
					s += " rgb=" + std::to_string(arg.colorVar.redValue) + "," +
						 std::to_string(arg.colorVar.greenValue) + "," +
						 std::to_string(arg.colorVar.blueValue);
				break;
			case Family::Long:
				s += "long=" + std::to_string(arg.longValue);
				break;
			case Family::Real:
				s += "real=" + Real(arg.realValue);
				break;
			case Family::Bool:
				s += "bool=" + std::to_string(static_cast<int>(arg.boolValue));
				break;
			case Family::Char:
				s += "char=" + std::to_string(static_cast<unsigned>(arg.charValue));
				break;
			case Family::Str:
			{
				const std::string u = Utf8(arg.strValue);
				char hash[32];
				std::snprintf(hash, sizeof(hash), "%016llx",
							  static_cast<unsigned long long>(Fnv(u)));
				s += "str.len16=" + std::to_string(arg.strValue.GetLength()) +
					 " len8=" + std::to_string(u.size()) + " fnv=" + hash + " head=\"" +
					 u.substr(0, 24) + "\"";
				break;
			}
			case Family::Pt2:
				s += "pt=" + Real(arg.ptValue.x) + "," + Real(arg.ptValue.y);
				break;
			case Family::Pt3:
				s += "pt3=" + Real(arg.pt3Value.x) + "," + Real(arg.pt3Value.y) + "," +
					 Real(arg.pt3Value.z);
				break;
			case Family::Vec:
				s += "vec=" + Real(arg.vecValue.x) + "," + Real(arg.vecValue.y) + "," +
					 Real(arg.vecValue.z);
				break;
			case Family::Rgb:
				s += "rgb=" + std::to_string(arg.colorVar.redValue) + "," +
					 std::to_string(arg.colorVar.greenValue) + "," +
					 std::to_string(arg.colorVar.blueValue);
				break;
			case Family::Handle:
			{
				char p[32];
				std::snprintf(p, sizeof(p), "%p", static_cast<void*>(arg.handleValue));
				s += std::string("handle=") + p;
				break;
			}
			case Family::Ptr:
			{
				char p[32];
				std::snprintf(p, sizeof(p), "%p", arg.ptrValue);
				s += std::string("ptr=") + p;
				break;
			}
			case Family::Unknown:
				s += "(?)";
				break;
			}
			return s;
		}

		void Typed(VWPluginLibraryArgTable& argTable)
		{
			PluginLibraryArgTable* raw = argTable;
			std::string& trace = LastTrace();
			char head[64];
			std::snprintf(head, sizeof(head), "table=%p", static_cast<void*>(raw));
			trace = head;
			for (size_t i = 0; i < static_cast<size_t>(kMaxPluginLibraryArgs); ++i)
			{
				if (raw->args[i].argType == kNullArgType)
					continue;
				trace += " | a" + std::to_string(i) + " " + Describe(raw->args[i]);
			}
			trace += " | r " + Describe(raw->functionResult);

			const PluginLibraryArg& in = raw->args[0];
			for (size_t i = 1; i < static_cast<size_t>(kMaxPluginLibraryArgs); ++i)
			{
				PluginLibraryArg& a = raw->args[i];
				if (a.argType == kNullArgType)
					continue;
				const Role role = RoleOf(a.argType);
				if (role == Role::Out)
					WriteOut(in, a);
				else if (role == Role::InOut)
					WriteInOut(a);
			}
			CopyValue(in, raw->functionResult);
		}

		void Trace(VWPluginLibraryArgTable& argTable)
		{
			argTable.GetResult().SetArgDynArrayChar(TXString(LastTrace().c_str()));
		}
	} // namespace libtypes
} // namespace vwprobe
