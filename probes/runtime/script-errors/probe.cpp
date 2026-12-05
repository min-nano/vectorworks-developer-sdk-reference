//
//	probes/runtime/script-errors/probe.cpp
//
//	[issue #350] 呼ぶ側が渡した任意の Python / VectorScript のソースを OS タイマーの刻みの中から
//	走らせ、成否・出力・失敗の内容（種類・行番号・本文）を、人を止めるダイアログを出さずに受け取れるか。
//
//	**MCP ブリッジ（vw_run_probe）で走らせる**——ブリッジの受け付けは殻の OS タイマーの刻みの中なので、
//	それがそのまま「刻みから呼べるか」の答えになる。メニューから走らせたときは DoInterface の中なので、
//	ログの先頭に出る「文脈」で見分ける（ブリッジは刻み・メニューはコマンド）。
//
//	**ダイアログは人を待たない。** スクリプトを走らせる呼び出しの間だけ「見張り」のタイマー（mac は
//	共通モードの CFRunLoopTimer、Windows は SetTimer）を仕掛け、新しく出た窓の題・文字・ボタンをログへ
//	書き、1 秒見せてから「OK」（無ければ「キャンセル」、5 秒経っても無ければ最後のボタン）を押す。
//	**ダイアログが出たかは「新しい窓=」と所要で機械的に分かる**（目視を頼まない）。見張りは呼び出しから
//	戻る前に必ず外す（戻った後に本体の関数を呼ばせない）。
//
//	**落ちる見込みのある節は後ろへ回し、足跡簿で飛ばす。** 節に入る前と出た後をログの隣の
//	ファイル（<ログ>.steps）へ書き、前回「入ったのに出ていない」節は次の走行で飛ばす。最後の節まで
//	通った走行は足跡簿に done を書き、その次の走行は足跡簿を消して頭からやり直す。落ちたら
//	「もう一度走らせる」だけで続きが進む。
//
//	節（ログの見出しと同じ）:
//	  P  Python を素のまま（ScriptContext_Begin → AddVariable → ScriptContext_RunEx(logger)）
//	  C  CompileScript（Python・VectorScript）——成功のダイアログ・行番号と本文
//	  W  Python をプローブの包み（compile / exec / traceback を Python の中で）で走らせる
//	  A  ScriptContext_AddVariable / AddVariableDef が値をそのまま渡すか
//	  U  undo の記録を開いてスクリプトを走らせ、閉じ、取り消しで何が戻るか
//	  V  VectorScript（IVectorScriptEngine::ExecuteScript）
//	  X  落ちる見込みのあるもの（素の sys.exit・無効なハンドル）
//
//	U の節だけは、取り消しで何が戻るかが問いなので、undo の記録を自分で開いて閉じる
//	（probes/runtime/README.md の例外）。それ以外の節も、スクリプトが開いたまま残した記録は
//	戻る前に EndUndoEvent で閉じる（同 README「自動で開いた undo イベントは閉じる」）。
//

#include "Probe.h"

#include "Interfaces/VectorWorks/Filing/IApplicationFolders.h"
#include "Interfaces/VectorWorks/Scripting/IPythonScriptEngine.h"
#include "Interfaces/VectorWorks/Scripting/IVectorScriptEngine.h"
#include "VWFC/VWObjects/VWDocument.h"
#include "VWFC/VWObjects/VWLayerObj.h"

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <set>
#include <string>
#include <vector>

#if GS_MAC
#	include <CoreFoundation/CoreFoundation.h>
#	include <objc/message.h>
#	include <objc/runtime.h>
#else
#	ifndef NOMINMAX
#		define NOMINMAX
#	endif
#	include <windows.h>
#endif

namespace
{
	using namespace VectorWorks::Scripting;

#if GS_MAC
	const char* const kSxOs = "mac";
#else
	const char* const kSxOs = "windows";
#endif

	std::string SxFlag(bool b)
	{
		return b ? "yes" : "no";
	}

	std::string SxHas(bool b)
	{
		return b ? "有" : "無";
	}

	long long SxMs(std::chrono::steady_clock::time_point t0)
	{
		const auto d = std::chrono::steady_clock::now() - t0;
		return std::chrono::duration_cast<std::chrono::milliseconds>(d).count();
	}

	// ログに長い文字列をそのまま流さない。先頭だけを見せ、全体の長さを添える。
	std::string SxClip(const std::string& s, std::size_t limit = 1500)
	{
		if (s.size() <= limit)
			return s;
		// UTF-8 の文字の途中で切らない（続きのバイトは 10xxxxxx）。
		while (limit > 0 && (static_cast<unsigned char>(s[limit]) & 0xC0) == 0x80)
			--limit;
		return s.substr(0, limit) + "…（全 " + std::to_string(s.size()) + " バイト）";
	}

	// 改行を見える形にして 1 行に収める（ダイアログの文言・ロガーの出力をログの 1 行に出すため）。
	std::string SxOneLine(const std::string& s)
	{
		std::string out;
		for (char c : s)
		{
			if (c == '\n')
				out += "\\n";
			else if (c == '\r')
				out += "\\r";
			else if (c == '\t')
				out += "\\t";
			else
				out += c;
		}
		return out;
	}

	std::string SxHex(const std::string& s)
	{
		static const char* digits = "0123456789abcdef";
		std::string out;
		for (unsigned char c : s)
		{
			out += digits[c >> 4];
			out += digits[c & 0x0f];
		}
		return out;
	}

	std::string SxBase64(const std::string& s)
	{
		static const char* table =
			"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
		std::string out;
		std::size_t i = 0;
		while (i + 2 < s.size())
		{
			const unsigned v = (static_cast<unsigned char>(s[i]) << 16) |
							   (static_cast<unsigned char>(s[i + 1]) << 8) |
							   static_cast<unsigned char>(s[i + 2]);
			out += table[(v >> 18) & 63];
			out += table[(v >> 12) & 63];
			out += table[(v >> 6) & 63];
			out += table[v & 63];
			i += 3;
		}
		const std::size_t rest = s.size() - i;
		if (rest == 1)
		{
			const unsigned v = static_cast<unsigned char>(s[i]) << 16;
			out += table[(v >> 18) & 63];
			out += table[(v >> 12) & 63];
			out += "==";
		}
		else if (rest == 2)
		{
			const unsigned v = (static_cast<unsigned char>(s[i]) << 16) |
							   (static_cast<unsigned char>(s[i + 1]) << 8);
			out += table[(v >> 18) & 63];
			out += table[(v >> 12) & 63];
			out += table[(v >> 6) & 63];
			out += '=';
		}
		return out;
	}

	// -----------------------------------------------------------------------
	// 足跡簿。落ちた節を次の走行で飛ばす（#39 の script-engine-undo と同じ形）。

	class SxLedger
	{
	public:
		explicit SxLedger(const std::string& logPath)
		{
			if (logPath.empty())
				return;
			fPath = logPath + ".steps";
			read();
			if (has("done"))
			{
				// 前回は最後まで通った。今回は頭からやり直す。
				std::remove(fPath.c_str());
				fPrevious.clear();
				fRestarted = true;
			}
		}

		bool restarted() const
		{
			return fRestarted;
		}

		bool crashedBefore(const std::string& step) const
		{
			return has(step + " begin") && !has(step + " end");
		}

		bool doneBefore(const std::string& step) const
		{
			return has(step + " end");
		}

		void append(const std::string& line)
		{
			if (fPath.empty())
				return;
			if (std::FILE* f = std::fopen(fPath.c_str(), "a"))
			{
				std::fputs(line.c_str(), f);
				std::fputc('\n', f);
				std::fclose(f);
			}
		}

	private:
		void read()
		{
			std::FILE* f = std::fopen(fPath.c_str(), "r");
			if (f == nullptr)
				return;
			char line[256];
			while (std::fgets(line, sizeof(line), f) != nullptr)
			{
				std::string s(line);
				while (!s.empty() && (s.back() == '\n' || s.back() == '\r'))
					s.pop_back();
				if (!s.empty())
					fPrevious.push_back(s);
			}
			std::fclose(f);
		}

		bool has(const std::string& line) const
		{
			for (const std::string& s : fPrevious)
			{
				if (s == line)
					return true;
			}
			return false;
		}

		std::string fPath;
		std::vector<std::string> fPrevious;
		bool fRestarted = false;
	};

	// 節 1 つ分の入り／出を必ず対にする。前回落ちた節は飛ばす。
	// -----------------------------------------------------------------------
	// ユーザーフォルダの「Error Output」（VectorScript がエラーの行と理由を書く。mac・VW 2026 で
	// 見つけた）。各節の前後で更新時刻と中身を比べ、変わっていれば中身をログへ出す。

	std::filesystem::path SxErrorOutputPath()
	{
		static bool done = false;
		static std::filesystem::path path;
		if (done)
			return path;
		done = true;
		VectorWorks::Filing::IApplicationFoldersPtr folders(
			VectorWorks::Filing::IID_ApplicationFolders);
		VectorWorks::Filing::IFolderIdentifierPtr dir;
		TXString full;
		if (!folders || folders->GetUserFolder(&dir) != kVCOMError_NoError || !dir ||
			dir->GetFullPath(full) != kVCOMError_NoError)
			return path;
		const std::string utf8 = static_cast<const char*>(full);
		// Windows（VW 2026）は「ErrorOut.txt」へ、最後の 1 件だけを書き直す（実測）。
#if GS_WIN
		const char8_t* leaf = u8"ErrorOut.txt";
#else
		const char8_t* leaf = u8"Error Output";
#endif
		path = std::filesystem::path(std::u8string(utf8.begin(), utf8.end())) / leaf;
		return path;
	}

	struct SxErrorOutputState
	{
		bool exists = false;
		std::filesystem::file_time_type time{};
		std::string text;
	};

	SxErrorOutputState SxReadErrorOutput()
	{
		SxErrorOutputState st;
		const std::filesystem::path path = SxErrorOutputPath();
		std::error_code ec;
		if (path.empty() || !std::filesystem::exists(path, ec))
			return st;
		st.exists = true;
		st.time = std::filesystem::last_write_time(path, ec);
		std::ifstream in(path, std::ios::binary);
		std::ostringstream buf;
		buf << in.rdbuf();
		st.text = buf.str();
		return st;
	}

	class SxStep
	{
	public:
		SxStep(vwprobe::Report& probe, SxLedger& ledger, const std::string& name,
			   const std::string& title)
			: fProbe(probe), fLedger(ledger), fName(name)
		{
			fSkip = ledger.crashedBefore(name);
			if (fSkip)
			{
				probe.log("=== " + name +
						  ") 飛ばす——前回の走行はここで落ちた（足跡簿に begin だけ）: " + title +
						  " ===");
				return;
			}
			probe.log("=== " + name + ") " + title + " ===");
			// 落ちてもログに残るように、呼ぶ前に印を出す。
			ledger.append(name + " begin");
			fErrorOutput = SxReadErrorOutput();
		}

		~SxStep()
		{
			if (fSkip)
				return;
			const SxErrorOutputState after = SxReadErrorOutput();
			const bool changed = after.exists != fErrorOutput.exists ||
								 after.time != fErrorOutput.time || after.text != fErrorOutput.text;
			if (changed)
				fProbe.log(fName + ": Error Output 更新=yes 中身=\"" + SxOneLine(after.text) +
						   "\"");
			else
				fProbe.log(fName + ": Error Output 更新=no");
			fLedger.append(fName + " end");
		}

		SxStep(const SxStep&) = delete;
		SxStep& operator=(const SxStep&) = delete;

		bool skip() const
		{
			return fSkip;
		}

	private:
		vwprobe::Report& fProbe;
		SxLedger& fLedger;
		std::string fName;
		bool fSkip = false;
		SxErrorOutputState fErrorOutput;
	};

	// -----------------------------------------------------------------------
	// 窓と部品を読む（save-dialogs（#288 / #291）の見張りを写したもの）。

	struct SxControl
	{
		std::string cls;
		std::string text;
		bool isButton = false;
		int id = 0;
		void* handle = nullptr;
	};

#if GS_MAC
	id SxSend(id o, const char* sel)
	{
		return reinterpret_cast<id (*)(id, SEL)>(objc_msgSend)(o, sel_registerName(sel));
	}

	long SxSendLong(id o, const char* sel)
	{
		return reinterpret_cast<long (*)(id, SEL)>(objc_msgSend)(o, sel_registerName(sel));
	}

	bool SxSendBool(id o, const char* sel)
	{
		return reinterpret_cast<signed char (*)(id, SEL)>(objc_msgSend)(o, sel_registerName(sel)) !=
			   0;
	}

	id SxAt(id array, long i)
	{
		SEL sel = sel_registerName("objectAtIndex:");
		return reinterpret_cast<id (*)(id, SEL, long)>(objc_msgSend)(array, sel, i);
	}

	bool SxIsKind(id o, const char* className)
	{
		SEL sel = sel_registerName("isKindOfClass:");
		Class cls = objc_getClass(className);
		if (cls == nullptr)
			return false;
		return reinterpret_cast<signed char (*)(id, SEL, Class)>(objc_msgSend)(o, sel, cls) != 0;
	}

	std::string SxNsString(id s)
	{
		if (s == nullptr)
			return std::string();
		const char* utf8 = reinterpret_cast<const char* (*)(id, SEL)>(objc_msgSend)(
			s, sel_registerName("UTF8String"));
		return utf8 != nullptr ? std::string(utf8) : std::string();
	}

	id SxApp()
	{
		return SxSend(reinterpret_cast<id>(objc_getClass("NSApplication")), "sharedApplication");
	}

	std::vector<void*> SxTopWindows()
	{
		std::vector<void*> out;
		id windows = SxSend(SxApp(), "windows");
		const long n = SxSendLong(windows, "count");
		for (long i = 0; i < n; ++i)
		{
			id w = SxAt(windows, i);
			if (SxSendBool(w, "isVisible"))
				out.push_back(w);
		}
		return out;
	}

	void SxWalkView(id view, std::vector<SxControl>& out)
	{
		if (SxIsKind(view, "NSButton"))
		{
			SxControl c;
			c.cls = object_getClassName(view);
			c.text = SxNsString(SxSend(view, "title"));
			c.isButton = true;
			c.handle = view;
			out.push_back(c);
		}
		else if (SxIsKind(view, "NSTextField"))
		{
			SxControl c;
			c.cls = object_getClassName(view);
			c.text = SxNsString(SxSend(view, "stringValue"));
			out.push_back(c);
		}
		else if (SxIsKind(view, "NSTextView"))
		{
			// スクリプトエラーの本文（行番号と理由）は複数行の文字の欄に入っている見込み。
			SxControl c;
			c.cls = object_getClassName(view);
			c.text = SxNsString(SxSend(view, "string"));
			out.push_back(c);
		}
		id subviews = SxSend(view, "subviews");
		const long n = SxSendLong(subviews, "count");
		for (long i = 0; i < n; ++i)
			SxWalkView(SxAt(subviews, i), out);
	}

	std::vector<SxControl> SxControlsOf(void* window)
	{
		std::vector<SxControl> out;
		id content = SxSend(static_cast<id>(window), "contentView");
		if (content != nullptr)
			SxWalkView(content, out);
		return out;
	}

	std::string SxWindowText(void* window)
	{
		id w = static_cast<id>(window);
		return std::string("\"") + SxNsString(SxSend(w, "title")) +
			   "\" class=" + object_getClassName(w) + " sheet=" + SxFlag(SxSendBool(w, "isSheet"));
	}

	void SxPressControl(const SxControl& c)
	{
		SEL sel = sel_registerName("performClick:");
		reinterpret_cast<void (*)(id, SEL, id)>(objc_msgSend)(static_cast<id>(c.handle), sel,
															  nullptr);
	}
#else
	std::string SxWide(const wchar_t* w)
	{
		if (w == nullptr || *w == 0)
			return std::string();
		const int n = ::WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
		if (n <= 1)
			return std::string();
		std::string out(static_cast<std::size_t>(n), '\0');
		::WideCharToMultiByte(CP_UTF8, 0, w, -1, &out[0], n, nullptr, nullptr);
		out.resize(static_cast<std::size_t>(n) - 1);
		return out;
	}

	BOOL CALLBACK SxCollectTop(HWND h, LPARAM param)
	{
		DWORD pid = 0;
		::GetWindowThreadProcessId(h, &pid);
		if (pid == ::GetCurrentProcessId() && ::IsWindowVisible(h))
			reinterpret_cast<std::vector<void*>*>(param)->push_back(h);
		return TRUE;
	}

	std::vector<void*> SxTopWindows()
	{
		std::vector<void*> out;
		::EnumWindows(&SxCollectTop, reinterpret_cast<LPARAM>(&out));
		return out;
	}

	BOOL CALLBACK SxCollectChild(HWND h, LPARAM param)
	{
		if (!::IsWindowVisible(h))
			return TRUE;
		SxControl c;
		wchar_t cls[128] = {0};
		::GetClassNameW(h, cls, 128);
		// 複数行の欄（スクリプトエラーの本文）が長くても切らないように、長さを聞いてから読む。
		const int len = ::GetWindowTextLengthW(h);
		std::wstring text(static_cast<std::size_t>(len) + 1, L'\0');
		::GetWindowTextW(h, &text[0], len + 1);
		c.cls = SxWide(cls);
		c.text = SxWide(text.c_str());
		c.id = ::GetDlgCtrlID(h);
		c.isButton = c.cls == "Button";
		c.handle = h;
		reinterpret_cast<std::vector<SxControl>*>(param)->push_back(c);
		return TRUE;
	}

	std::vector<SxControl> SxControlsOf(void* window)
	{
		std::vector<SxControl> out;
		::EnumChildWindows(static_cast<HWND>(window), &SxCollectChild,
						   reinterpret_cast<LPARAM>(&out));
		return out;
	}

	std::string SxWindowText(void* window)
	{
		wchar_t title[256] = {0};
		wchar_t cls[128] = {0};
		::GetWindowTextW(static_cast<HWND>(window), title, 256);
		::GetClassNameW(static_cast<HWND>(window), cls, 128);
		return "\"" + SxWide(title) + "\" class=" + SxWide(cls);
	}

	void SxPressControl(const SxControl& c)
	{
		::SendMessageW(static_cast<HWND>(c.handle), BM_CLICK, 0, 0);
	}
#endif

	// -----------------------------------------------------------------------
	// 見張り

	struct SxWatch
	{
		vwprobe::Report* probe = nullptr;
		std::string tag;
		std::chrono::steady_clock::time_point t0;
		std::set<void*> before;
		std::set<void*> logged;
		void* dialog = nullptr;
		long long seenAt = -1;
		long long ticks = 0;
		int presses = 0;
		std::string texts;
	};

	SxWatch* gSxWatch = nullptr;

	bool SxPick(const std::vector<SxControl>& controls, bool lastResort, SxControl& out)
	{
		for (const SxControl& c : controls)
		{
			if (c.isButton && (c.text == "OK" || c.text == "&OK" || c.text == "ＯＫ"))
			{
				out = c;
				return true;
			}
		}
		for (const SxControl& c : controls)
		{
			if (c.isButton && (c.text.find("キャンセル") != std::string::npos ||
							   c.text.find("Cancel") != std::string::npos))
			{
				out = c;
				return true;
			}
		}
		if (!lastResort)
			return false;
		for (const SxControl& c : controls)
		{
			if (c.isButton)
				out = c;
		}
		return out.handle != nullptr;
	}

	void SxWatchTick()
	{
		SxWatch* w = gSxWatch;
		if (w == nullptr)
			return;
		++w->ticks;
		const long long now = SxMs(w->t0);
		const std::vector<void*> windows = SxTopWindows();
		for (void* h : windows)
		{
			if (w->before.count(h) != 0 || w->logged.count(h) != 0)
				continue;
			w->logged.insert(h);
			w->dialog = h;
			w->seenAt = now;
			w->probe->log(w->tag + ":   [" + std::to_string(now) + "ms] 新しい窓 " +
						  SxWindowText(h));
			for (const SxControl& c : SxControlsOf(h))
			{
				if (!c.isButton && !c.text.empty())
					w->texts += c.text + "\n";
				w->probe->log(w->tag + ":     " + (c.isButton ? "ボタン" : "文字") +
							  " class=" + c.cls + " id=" + std::to_string(c.id) + " text=\"" +
							  SxOneLine(c.text) + "\"");
			}
		}
		if (w->dialog == nullptr || now - w->seenAt < 1000)
			return;
		bool stillThere = false;
		for (void* h : windows)
		{
			if (h == w->dialog)
				stillThere = true;
		}
		if (!stillThere)
		{
			w->dialog = nullptr;
			return;
		}
		SxControl button;
		if (!SxPick(SxControlsOf(w->dialog), now - w->seenAt >= 5000, button))
			return;
		++w->presses;
		w->probe->log(w->tag + ":   [" + std::to_string(now) + "ms] 見張りが押す: \"" +
					  button.text + "\"");
		w->dialog = nullptr;
		SxPressControl(button);
	}

#if GS_MAC
	void SxTimerFired(CFRunLoopTimerRef, void*)
	{
		SxWatchTick();
	}
#else
	VOID CALLBACK SxTimerFired(HWND, UINT, UINT_PTR, DWORD)
	{
		SxWatchTick();
	}
#endif

	// 呼び出しの間だけ見張る。作った範囲を抜けるときに必ず外す。
	class SxWatchScope
	{
	public:
		SxWatchScope(vwprobe::Report& probe, const std::string& tag)
		{
			fWatch.probe = &probe;
			fWatch.tag = tag;
			for (void* h : SxTopWindows())
				fWatch.before.insert(h);
			fWatch.t0 = std::chrono::steady_clock::now();
			gSxWatch = &fWatch;
#if GS_MAC
			fTimer = CFRunLoopTimerCreate(kCFAllocatorDefault, CFAbsoluteTimeGetCurrent() + 0.1,
										  0.1, 0, 0, &SxTimerFired, nullptr);
			CFRunLoopAddTimer(CFRunLoopGetCurrent(), fTimer, kCFRunLoopCommonModes);
#else
			fTimer = ::SetTimer(nullptr, 0, 100, &SxTimerFired);
#endif
		}

		~SxWatchScope()
		{
#if GS_MAC
			CFRunLoopTimerInvalidate(fTimer);
			CFRelease(fTimer);
#else
			if (fTimer != 0)
				::KillTimer(nullptr, fTimer);
#endif
			gSxWatch = nullptr;
		}

		// 呼び出しが戻った直後に呼ぶ。ダイアログが出たか・所要を 1 行で。
		void report(const std::string& result)
		{
			fWatch.probe->log(fWatch.tag + ": " + result +
							  " 所要=" + std::to_string(SxMs(fWatch.t0)) +
							  "ms 見張りの刻み=" + std::to_string(fWatch.ticks) +
							  " 新しい窓=" + std::to_string(fWatch.logged.size()) +
							  " 押した=" + std::to_string(fWatch.presses));
		}

		std::size_t windows() const
		{
			return fWatch.logged.size();
		}

		const std::string& texts() const
		{
			return fWatch.texts;
		}

		SxWatchScope(const SxWatchScope&) = delete;
		SxWatchScope& operator=(const SxWatchScope&) = delete;

	private:
		SxWatch fWatch;
#if GS_MAC
		CFRunLoopTimerRef fTimer = nullptr;
#else
		UINT_PTR fTimer = 0;
#endif
	};

	// -----------------------------------------------------------------------
	// 図面と undo

	bool SxLayerExists(const std::string& name)
	{
		const TXString wanted(name.c_str());
		for (MCObjectHandle h = VWDocument::GetDrawingHeaderFristMember(); h != nil;
			 h = gSDK->NextObject(h))
		{
			if (!VWLayerObj::IsLayerObject(h))
				continue;
			VWLayerObj layer(h);
			if (layer.GetObjectName() == wanted)
				return true;
		}
		return false;
	}

	// スクリプトが開いたまま残した undo の記録を閉じる（閉じないとブリッジが受け付けを見送る）。
	void SxCloseLeftoverUndo(vwprobe::Report& probe, const std::string& tag)
	{
		const bool building = gSDK->IsCurrentlyBuildingAnUndoEvent();
		if (!building)
		{
			probe.log(tag + ": 戻った後の undo の記録=閉じている");
			return;
		}
		const Boolean ended = gSDK->EndUndoEvent();
		probe.log(tag + ": 戻った後の undo の記録=開いている → EndUndoEvent=" + SxFlag(ended) +
				  " その後=" + SxFlag(gSDK->IsCurrentlyBuildingAnUndoEvent()));
	}

	// -----------------------------------------------------------------------
	// Python

	// 呼ばれた回数と中身をそのまま溜める。1 回の print が何回に割れて届くかも見る。
	class SxLogger : public IPythonLogger
	{
	public:
		void LogStdOut(const char* msg) override
		{
			++outCalls;
			out += msg != nullptr ? msg : "";
		}

		void LogStdErr(const char* msg) override
		{
			++errCalls;
			err += msg != nullptr ? msg : "";
		}

		std::string out;
		std::string err;
		int outCalls = 0;
		int errCalls = 0;
	};

	struct SxVar
	{
		std::string name;
		std::string value;
		// true なら AddVariableDef（右辺の式の文字列）、false なら AddVariable（文字列の値）。
		bool def = false;
	};

	struct SxPyResult
	{
		VCOMError begin = 0;
		VCOMError run = 0;
		std::vector<VCOMError> vars;
		SxLogger beginLogger;
		SxLogger runLogger;
		std::size_t windows = 0;
		std::string dialogTexts;
	};

	void SxLogLogger(vwprobe::Report& probe, const std::string& tag, const char* which,
					 const SxLogger& l)
	{
		probe.log(tag + ": " + which + " stdout 呼ばれた=" + std::to_string(l.outCalls) +
				  " バイト=" + std::to_string(l.out.size()) + " stderr 呼ばれた=" +
				  std::to_string(l.errCalls) + " バイト=" + std::to_string(l.err.size()));
		if (!l.out.empty())
			probe.log(tag + ":   " + which + " stdout=\"" + SxOneLine(SxClip(l.out)) + "\"");
		if (!l.err.empty())
			probe.log(tag + ":   " + which + " stderr=\"" + SxOneLine(SxClip(l.err)) + "\"");
	}

	// ScriptContext_Begin（ロガー A）→ 変数 → ScriptContext_RunEx（ロガー B）。
	// どちらのロガーに何が来るかを分けて見る。
	void SxRunPython(vwprobe::Report& probe, IPythonScriptEnginePtr& engine, const std::string& tag,
					 const std::string& source, const std::vector<SxVar>& vars, SxPyResult& r)
	{
		probe.log(tag + ": ソース " + std::to_string(source.size()) + " バイト: \"" +
				  SxOneLine(SxClip(source, 300)) + "\"");
		{
			SxWatchScope watch(probe, tag);
			r.begin = engine->ScriptContext_Begin(TXString(source.c_str()), &r.beginLogger);
			for (const SxVar& v : vars)
			{
				const VCOMError e =
					v.def ? engine->ScriptContext_AddVariableDef(TXString(v.name.c_str()),
																 TXString(v.value.c_str()))
						  : engine->ScriptContext_AddVariable(TXString(v.name.c_str()),
															  TXString(v.value.c_str()));
				r.vars.push_back(e);
			}
			r.run = engine->ScriptContext_RunEx(&r.runLogger);
			std::string codes;
			for (VCOMError e : r.vars)
				codes += " " + std::to_string(static_cast<long>(e));
			watch.report("Begin=" + std::to_string(static_cast<long>(r.begin)) + " AddVariable=[" +
						 codes + " ] RunEx=" + std::to_string(static_cast<long>(r.run)));
			r.windows = watch.windows();
			r.dialogTexts = watch.texts();
		}
		SxLogLogger(probe, tag, "Begin のロガー", r.beginLogger);
		SxLogLogger(probe, tag, "RunEx のロガー", r.runLogger);
		SxCloseLeftoverUndo(probe, tag);
	}

	void SxPy(vwprobe::Report& probe, SxLedger& ledger, IPythonScriptEnginePtr& engine,
			  const std::string& step, const std::string& title, const std::string& source,
			  const std::vector<SxVar>& vars = {})
	{
		SxStep s(probe, ledger, step, title);
		if (s.skip())
			return;
		SxPyResult r;
		SxRunPython(probe, engine, step, source, vars, r);
	}

	// プローブの包み。利用者のソースは文字列で受け、Python の中で compile / exec する。
	// 構文エラーも実行時エラーも SystemExit もここで捕まえ、結果は 1 行の JSON で print する。
	// 利用者の print は StringIO へ向ける（ロガーを経ずに受け取れるかを見るため）。
	// srcExpr はソースの文字列を作る Python の式（base64 の復号か、AddVariable で渡した名前）。
	std::string SxWrapper(const std::string& srcExpr)
	{
		return "import sys, io, json, traceback, base64\n"
			   "__sx_src = " +
			   srcExpr +
			   "\n"
			   "__sx_out = io.StringIO()\n"
			   "__sx_err = io.StringIO()\n"
			   "__sx_res = {'status': 'ok'}\n"
			   "__sx_saved = (sys.stdout, sys.stderr)\n"
			   "sys.stdout, sys.stderr = __sx_out, __sx_err\n"
			   "try:\n"
			   "    __sx_code = compile(__sx_src, '<script>', 'exec')\n"
			   "    exec(__sx_code, {'__name__': '__main__'})\n"
			   "except SyntaxError as e:\n"
			   "    __sx_res = {'status': 'syntax', 'type': type(e).__name__, 'line': e.lineno,\n"
			   "                'offset': e.offset, 'message': e.msg, 'text': e.text}\n"
			   "except SystemExit as e:\n"
			   "    __sx_res = {'status': 'exit', 'code': repr(e.code)}\n"
			   "except BaseException as e:\n"
			   "    __sx_tb = [f for f in traceback.extract_tb(e.__traceback__)\n"
			   "               if f.filename == '<script>']\n"
			   "    __sx_res = {'status': 'error', 'type': type(e).__name__, 'message': str(e),\n"
			   "                'line': __sx_tb[-1].lineno if __sx_tb else None,\n"
			   "                'traceback': traceback.format_exc()}\n"
			   "finally:\n"
			   "    sys.stdout, sys.stderr = __sx_saved\n"
			   "__sx_res['stdout'] = __sx_out.getvalue()\n"
			   "__sx_res['stderr'] = __sx_err.getvalue()\n"
			   "print('SXRESULT ' + json.dumps(__sx_res, ensure_ascii=False))\n";
	}

	std::string SxWrapB64(const std::string& user)
	{
		return SxWrapper("base64.b64decode('" + SxBase64(user) + "').decode('utf-8')");
	}

	void SxWrapped(vwprobe::Report& probe, SxLedger& ledger, IPythonScriptEnginePtr& engine,
				   const std::string& step, const std::string& title, const std::string& user)
	{
		SxStep s(probe, ledger, step, title);
		if (s.skip())
			return;
		probe.log(step + ": 利用者のソース: \"" + SxOneLine(SxClip(user, 300)) + "\"");
		SxPyResult r;
		SxRunPython(probe, engine, step, SxWrapB64(user), {}, r);
		// 出力は Begin に渡したロガーへ届く（mac・VW 2026 で実測）。両方を見る。
		const bool got = r.beginLogger.out.find("SXRESULT ") != std::string::npos ||
						 r.runLogger.out.find("SXRESULT ") != std::string::npos;
		probe.log(step + ": 包みの結果の行=" + SxHas(got) + " ダイアログ=" + SxHas(r.windows != 0));
	}

	// -----------------------------------------------------------------------
	// VectorScript

	void SxVs(vwprobe::Report& probe, SxLedger& ledger, IVectorScriptEnginePtr& engine,
			  const std::string& step, const std::string& title, const std::string& source)
	{
		SxStep s(probe, ledger, step, title);
		if (s.skip())
			return;
		probe.log(step + ": ソース: \"" + SxOneLine(source) + "\"");
		{
			SxWatchScope watch(probe, step);
			const VCOMError err = engine->ExecuteScript(TXString(source.c_str()));
			watch.report("ExecuteScript=" + std::to_string(static_cast<long>(err)));
		}
		SxCloseLeftoverUndo(probe, step);
	}

	template <typename Engine>
	void SxCompile(vwprobe::Report& probe, SxLedger& ledger, Engine& engine,
				   const std::string& step, const std::string& title, const std::string& source,
				   bool showDialogs)
	{
		SxStep s(probe, ledger, step, title);
		if (s.skip())
			return;
		probe.log(step + ": ソース: \"" + SxOneLine(source) +
				  "\" showDialogs=" + SxFlag(showDialogs));
		bool ok = false;
		Sint32 line = -2;
		TXString errorText;
		{
			SxWatchScope watch(probe, step);
			const VCOMError err =
				engine->CompileScript(TXString(source.c_str()), showDialogs, ok, &line, &errorText);
			watch.report("CompileScript=" + std::to_string(static_cast<long>(err)) +
						 " ok=" + SxFlag(ok) + " line=" + std::to_string(static_cast<long>(line)) +
						 " errorText=\"" + SxOneLine(static_cast<const char*>(errorText)) + "\"");
		}
	}

	// -----------------------------------------------------------------------
	// undo

	// 記録を開いて（任意）スクリプトを走らせ、閉じ、取り消しを 2 回掛けて足跡を読む。
	void SxUndo(vwprobe::Report& probe, SxLedger& ledger, IPythonScriptEnginePtr& engine,
				const std::string& step, const std::string& title, const std::string& user,
				const std::vector<std::string>& marks, bool openEvent)
	{
		SxStep s(probe, ledger, step, title);
		if (s.skip())
			return;
		auto footprints = [&]()
		{
			std::string out;
			for (const std::string& m : marks)
				out += " " + m + "=" + SxHas(SxLayerExists(m));
			return out;
		};
		probe.log(step + ": 前 building=" + SxFlag(gSDK->IsCurrentlyBuildingAnUndoEvent()) +
				  footprints());
		if (openEvent)
		{
			gSDK->SetUndoMethod(kUndoSwapObjects);
			gSDK->NameUndoEvent(TXString(("sx " + step).c_str()));
			probe.log(step +
					  ": 記録を開いた building=" + SxFlag(gSDK->IsCurrentlyBuildingAnUndoEvent()));
		}
		SxPyResult r;
		{
			// SxRunPython は残った記録を閉じてしまうので、ここでは包みを直接走らせる。
			const std::string src = SxWrapB64(user);
			SxWatchScope watch(probe, step);
			r.begin = engine->ScriptContext_Begin(TXString(src.c_str()), &r.beginLogger);
			r.run = engine->ScriptContext_RunEx(&r.runLogger);
			watch.report("Begin=" + std::to_string(static_cast<long>(r.begin)) +
						 " RunEx=" + std::to_string(static_cast<long>(r.run)));
		}
		SxLogLogger(probe, step, "RunEx のロガー", r.runLogger);
		probe.log(step + ": 走らせた後 building=" + SxFlag(gSDK->IsCurrentlyBuildingAnUndoEvent()) +
				  footprints());
		const Boolean ended = gSDK->EndUndoEvent();
		probe.log(step + ": EndUndoEvent=" + SxFlag(ended) +
				  " building=" + SxFlag(gSDK->IsCurrentlyBuildingAnUndoEvent()) + footprints());
		for (int i = 1; i <= 2; ++i)
		{
			const short u = gSDK->DoMenuName("Undo", 0);
			probe.log(step + ": 取り消し " + std::to_string(i) +
					  " 回目 DoMenuName=" + std::to_string(u) +
					  " building=" + SxFlag(gSDK->IsCurrentlyBuildingAnUndoEvent()) + footprints());
		}
		SxCloseLeftoverUndo(probe, step);
	}

	// -----------------------------------------------------------------------
	// 図面（D の節）: 前面でない図面に vs.* が効くか

	struct SxDoc
	{
		Sint32 ref = -1;
		bool active = false;
		bool memoryOnly = false;
	};

	std::vector<SxDoc> SxDocs()
	{
		std::vector<SxDoc> out;
		VectorWorks::TVWArray_OpenFileInformation list;
		gSDK->GetOpenFilesList(list);
		for (std::size_t i = 0; i < list.GetSize(); ++i)
		{
			const VectorWorks::SOpenFileInformation& info = list.GetAt(i);
			out.push_back(SxDoc{info.fFileRef, info.fIsActive, info.fIsInMemoryOnly});
		}
		return out;
	}

	Sint32 SxActiveRef()
	{
		for (const SxDoc& d : SxDocs())
			if (d.active)
				return d.ref;
		return -1;
	}

	std::string SxDocsText()
	{
		std::string s = "[";
		for (const SxDoc& d : SxDocs())
			s += " ref=" + std::to_string(static_cast<long>(d.ref)) + (d.active ? "*" : "");
		return s + " ]";
	}

	// 前に出ている窓の題（OS の側から見た「前面」）。
	std::string SxFrontWindows()
	{
#if GS_MAC
		id main = SxSend(SxApp(), "mainWindow");
		id key = SxSend(SxApp(), "keyWindow");
		return "main=\"" + (main ? SxNsString(SxSend(main, "title")) : std::string("(無)")) +
			   "\" key=\"" + (key ? SxNsString(SxSend(key, "title")) : std::string("(無)")) + "\"";
#else
		HWND w = ::GetForegroundWindow();
		wchar_t buf[512] = {};
		if (w != nullptr)
			::GetWindowTextW(w, buf, 511);
		char out[1536] = {};
		::WideCharToMultiByte(CP_UTF8, 0, buf, -1, out, sizeof(out) - 1, nullptr, nullptr);
		return std::string("foreground=\"") + out + "\"";
#endif
	}

	// 各図面へ切り替えてレイヤの有無を読み、終わったら元の図面へ戻す。
	std::string SxLayersPerDoc(const std::vector<std::string>& names)
	{
		const Sint32 back = SxActiveRef();
		std::string s;
		for (const SxDoc& d : SxDocs())
		{
			const bool sw = gSDK->SwitchToOpenFile(d.ref);
			s += " ref=" + std::to_string(static_cast<long>(d.ref)) + (sw ? "" : "(切替=no)") + "{";
			for (const std::string& n : names)
				s += " " + n + "=" + SxHas(SxLayerExists(n));
			s += " }";
		}
		gSDK->SwitchToOpenFile(back);
		return s;
	}

	// その時点のアクティブな図面へ Python と VectorScript でレイヤを 1 枚ずつ作らせる。
	void SxMakeLayersHere(vwprobe::Report& probe, IPythonScriptEnginePtr& py,
						  IVectorScriptEnginePtr& vsEngine, const std::string& tag,
						  const std::string& pyLayer, const std::string& vsLayer,
						  const std::string& lookFor)
	{
		probe.log(tag + ": 走らせる前 docs=" + SxDocsText() + " " + SxFrontWindows());
		SxPyResult r;
		SxRunPython(probe, py, tag + "/py",
					SxWrapB64("import vs\nvs.Layer('" + pyLayer + "')\nprint('GetObject(" +
							  lookFor + ")=' + repr(vs.GetObject('" + lookFor + "')))\n"),
					{}, r);
		{
			SxWatchScope watch(probe, tag + "/vs");
			const VCOMError err = vsEngine->ExecuteScript(TXString(
				("PROCEDURE P;\nBEGIN\n  Layer('" + vsLayer + "');\nEND;\nRUN(P);\n").c_str()));
			watch.report("ExecuteScript=" + std::to_string(static_cast<long>(err)));
		}
		SxCloseLeftoverUndo(probe, tag + "/vs");
		probe.log(tag + ": 走らせた後 docs=" + SxDocsText() + " " + SxFrontWindows());
	}
} // namespace

VW_PROBE("script-errors", "スクリプトの失敗を受け取る", "失敗はダイアログか・行番号は取れるか")
{
	SxLedger ledger(probe.logPath());
	if (ledger.restarted())
		probe.log("足跡簿: 前回は最後まで通ったので、頭からやり直す");
	probe.log(std::string("文脈: OS=") + kSxOs +
			  " building=" + SxFlag(gSDK->IsCurrentlyBuildingAnUndoEvent()) +
			  "（ブリッジから走らせていれば OS タイマーの刻みの中、メニューからならコマンドの中）");

	IPythonScriptEnginePtr py(IID_PythonScriptEngine);
	IVectorScriptEnginePtr vsEngine(IID_VectorScriptEngine);
	probe.log("IPythonScriptEngine=" + SxHas(!(!py)) +
			  " IVectorScriptEngine=" + SxHas(!(!vsEngine)));
	if (!py || !vsEngine)
	{
		probe.fail("スクリプトエンジンを取得できなかった");
		return;
	}
	{
		const std::u8string where = SxErrorOutputPath().u8string();
		const SxErrorOutputState now = SxReadErrorOutput();
		probe.log("Error Output の場所=\"" + std::string(where.begin(), where.end()) +
				  "\" 有無=" + SxHas(now.exists) + " 中身=\"" + SxOneLine(now.text) + "\"");
	}

	// ---- P: Python を素のまま --------------------------------------------------
	SxPy(probe, ledger, py, "P01", "Python・成功（print と vs.*）",
		 "import vs\nprint('hello')\nvs.Rect(0, 0, 10, 10)\nprint(vs.NumObj(vs.ActLayer()))\n");
	SxPy(probe, ledger, py, "P02", "Python・実行時エラー ZeroDivisionError（3 行目）",
		 "print('before')\nx = 1\ny = x / 0\nprint('after')\n");
	SxPy(probe, ledger, py, "P03", "Python・実行時エラー NameError（2 行目）",
		 "print('before')\nundefined_name_sx\n");
	SxPy(probe, ledger, py, "P04", "Python・構文エラー SyntaxError（2 行目）",
		 "print('before')\ndef f(:\n    pass\n");
	SxPy(probe, ledger, py, "P05", "Python・構文エラー IndentationError（2 行目）",
		 "if True:\nprint(1)\n");
	SxPy(probe, ledger, py, "P06", "Python・vs.* に誤った型の引数（2 行目）",
		 "import vs\nvs.Rect('a', 'b', 'c', 'd')\nprint('after')\n");
	SxPy(probe, ledger, py, "P07", "Python・vs.* に足りない数の引数（2 行目）",
		 "import vs\nvs.Rect(0)\nprint('after')\n");
	SxPy(probe, ledger, py, "P08", "Python・日本語の出力と、1 回の print の割れ方",
		 "print('日本語の出力 ✓')\nprint('a', 'b', sep='|', end='!\\n')\n");
	SxPy(probe, ledger, py, "P09", "Python・大量の出力（100 文字 × 20000 行）",
		 "import time\nt = time.time()\nfor i in range(20000):\n    print('%05d' % i + 'x' * 94)\n"
		 "import sys\nsys.stderr.write('elapsed=%.3f\\n' % (time.time() - t))\n");
	SxPy(probe, ledger, py, "P10", "Python・状態の持ち越し（1 回目: 定義する）",
		 "import json\nsx_state_global = 42\nimport sys\nsys.sx_state_attr = "
		 "'kept'\nprint('set')\n");
	SxPy(probe, ledger, py, "P11", "Python・状態の持ち越し（2 回目: 読む）",
		 "import sys\nprint('global=' + repr(globals().get('sx_state_global')))\n"
		 "print('json in sys.modules=' + repr('json' in sys.modules))\n"
		 "print('sys attr=' + repr(getattr(sys, 'sx_state_attr', None)))\n"
		 "print('__name__=' + repr(__name__))\n");
	SxPy(probe, ledger, py, "P12", "Python・スクリプト自身のダイアログ vs.AlrtDialog",
		 "import vs\nprint('before')\nvs.AlrtDialog('sx: probe alert')\nprint('after')\n");

	// ---- C: CompileScript ------------------------------------------------------
	SxCompile(probe, ledger, py, "C01", "Python・CompileScript 成功（showDialogs=false）",
			  "print('ok')\n", false);
	SxCompile(probe, ledger, py, "C02", "Python・CompileScript 構文エラー（showDialogs=false）",
			  "print('ok')\ndef f(:\n", false);
	SxCompile(probe, ledger, vsEngine, "C03",
			  "VectorScript・CompileScript 構文エラー（showDialogs=true）",
			  "PROCEDURE P;\nBEGIN\n  ThisIsNotAValidCall(;\nEND;\nRUN(P);\n", true);
	SxCompile(probe, ledger, vsEngine, "C04",
			  "VectorScript・CompileScript 成功（showDialogs=false）",
			  "PROCEDURE P;\nBEGIN\n  Rect(0, 0, 10, 10);\nEND;\nRUN(P);\n", false);
	SxCompile(probe, ledger, vsEngine, "C05",
			  "VectorScript・CompileScript 成功（showDialogs=true）",
			  "PROCEDURE P;\nBEGIN\n  Rect(0, 0, 10, 10);\nEND;\nRUN(P);\n", true);

	// ---- W: プローブの包み ------------------------------------------------------
	SxWrapped(
		probe, ledger, py, "W01", "包み・成功（print と vs.*）",
		"import vs\nprint('hello')\nvs.Rect(0, 0, 10, 10)\nprint(vs.NumObj(vs.ActLayer()))\n");
	SxWrapped(probe, ledger, py, "W02", "包み・構文エラー（2 行目）",
			  "print('before')\ndef f(:\n    pass\n");
	SxWrapped(probe, ledger, py, "W03", "包み・実行時エラー（4 行目・関数の中）",
			  "def g(v):\n    return v / 0\nprint('before')\ng(1)\n");
	SxWrapped(probe, ledger, py, "W04", "包み・vs.* に誤った型の引数（2 行目）",
			  "import vs\nvs.Rect('a', 'b', 'c', 'd')\n");
	SxWrapped(probe, ledger, py, "W05", "包み・sys.exit(3)",
			  "import sys\nprint('before')\nsys.exit(3)\n");
	SxWrapped(probe, ledger, py, "W06", "包み・日本語のソースと出力",
			  "名前 = '日本語'\nprint(名前 + ' ✓')\nraise ValueError('理由: ' + 名前)\n");
	{
		// 1 MB 級のソース（base64 で 1.3 MB の包み）が通るか。
		std::string big = "x = 0\n";
		while (big.size() < 1024 * 1024)
			big += "x += 1  # padding padding padding padding padding padding padding\n";
		big += "print('lines', x)\n";
		SxWrapped(probe, ledger, py, "W07", "包み・1 MB のソース", big);
	}

	// ---- A: AddVariable / AddVariableDef ---------------------------------------
	{
		const std::string tricky = "a'b\"c\\d\n\"\"\"e'''\tf\r\n日本語 ✓ {g} %s end";
		const std::string expect = SxHex(tricky);
		SxStep s(probe, ledger, "A01",
				 "AddVariable が文字列をそのまま渡すか（引用符・\\・改行・日本語）");
		if (!s.skip())
		{
			probe.log("A01: 期待する UTF-8 の 16 進=" + expect);
			SxPyResult r;
			SxRunPython(
				probe, py, "A01",
				"print('len=' + str(len(sx_var)))\nprint('HEX:' + sx_var.encode('utf-8').hex())\n",
				{{"sx_var", tricky, false}}, r);
			probe.log("A01: 一致=" +
					  SxFlag(r.beginLogger.out.find("HEX:" + expect) != std::string::npos ||
							 r.runLogger.out.find("HEX:" + expect) != std::string::npos));
		}
	}
	{
		std::string big;
		while (big.size() < 1024 * 1024)
			big += "0123456789abcdef'\"\\\n";
		SxStep s(probe, ledger, "A02", "AddVariable・1 MB の文字列");
		if (!s.skip())
		{
			probe.log("A02: 渡す長さ=" + std::to_string(big.size()));
			SxPyResult r;
			SxRunPython(probe, py, "A02", "print('len=' + str(len(sx_big)))\n",
						{{"sx_big", big, false}}, r);
		}
	}
	SxPy(probe, ledger, py, "A03", "AddVariableDef（右辺の式）", "print('def=' + repr(sx_def))\n",
		 {{"sx_def", "1 + 2", true}});
	{
		SxStep s(probe, ledger, "A04", "包み・ソースを AddVariable で渡す（構文エラー 2 行目）");
		if (!s.skip())
		{
			SxPyResult r;
			SxRunPython(probe, py, "A04", SxWrapper("sx_user_src"),
						{{"sx_user_src", "print('before')\nfor\n", false}}, r);
		}
	}

	SxPy(probe, ledger, py, "A05", "AddVariable・改行の無い文字列を vs.<名前> で読む",
		 "import vs\nprint('HEX:' + vs.sx_line.encode('utf-8').hex())\n"
		 "print('global=' + repr('sx_line' in globals()))\n",
		 {{"sx_line", "a'b\"c\\d \xe6\x97\xa5\xe6\x9c\xac\xe8\xaa\x9e", false}});
	probe.log("A05: 期待する UTF-8 の 16 進=" +
			  SxHex("a'b\"c\\d \xe6\x97\xa5\xe6\x9c\xac\xe8\xaa\x9e"));
	SxPy(probe, ledger, py, "A06", "AddVariableDef・vs.<名前> で読む",
		 "import vs\nprint('def=' + repr(vs.sx_def2))\n", {{"sx_def2", "1 + 2", true}});

	// ---- U: undo --------------------------------------------------------------
	SxUndo(probe, ledger, py, "U01",
		   "記録を開いて包みを走らせ（レイヤ 2 枚と矩形）、閉じて取り消す",
		   "import vs\nvs.Layer('sx-u1-a')\nvs.Rect(0, 0, 10, 10)\nvs.Layer('sx-u1-b')\n",
		   {"sx-u1-a", "sx-u1-b"}, true);
	SxUndo(probe, ledger, py, "U02", "記録を開いて、途中で例外になる包みを走らせ、閉じて取り消す",
		   "import vs\nvs.Layer('sx-u2-a')\nraise RuntimeError('stop')\nvs.Layer('sx-u2-b')\n",
		   {"sx-u2-a", "sx-u2-b"}, true);
	SxUndo(probe, ledger, py, "U03", "記録を開かずに包みを走らせ、閉じて取り消す（比べる相手）",
		   "import vs\nvs.Layer('sx-u3-a')\nvs.Layer('sx-u3-b')\n", {"sx-u3-a", "sx-u3-b"}, false);

	// ---- V: VectorScript ------------------------------------------------------
	SxVs(probe, ledger, vsEngine, "V01", "VectorScript・成功",
		 "PROCEDURE P;\nBEGIN\n  Rect(0, 0, 10, 10);\nEND;\nRUN(P);\n");
	SxVs(probe, ledger, vsEngine, "V02", "VectorScript・構文エラー（3 行目）",
		 "PROCEDURE P;\nBEGIN\n  ThisIsNotAValidCall(;\nEND;\nRUN(P);\n");
	SxVs(probe, ledger, vsEngine, "V03", "VectorScript・実行時エラー 整数の 0 除算",
		 "PROCEDURE P;\nVAR i, j: INTEGER;\nBEGIN\n  i := 0;\n  j := 10 DIV i;\nEND;\nRUN(P);\n");
	SxVs(probe, ledger, vsEngine, "V04", "VectorScript・実行時エラー 配列の範囲外",
		 "PROCEDURE P;\nVAR a: ARRAY[1..2] OF INTEGER; k: INTEGER;\nBEGIN\n  k := 5;\n"
		 "  a[k] := 1;\nEND;\nRUN(P);\n");
	SxVs(probe, ledger, vsEngine, "V06", "VectorScript・無い手続きの呼び出し",
		 "PROCEDURE P;\nBEGIN\n  NoSuchProcedureSx(1);\nEND;\nRUN(P);\n");
	SxCompile(probe, ledger, vsEngine, "V05",
			  "VectorScript・CompileScript 構文エラー（showDialogs=false）",
			  "PROCEDURE P;\nBEGIN\n  ThisIsNotAValidCall(;\nEND;\nRUN(P);\n", false);

	// ---- D: 前面でない図面 ------------------------------------------------------
	// 図面 A（走らせ始めの図面）の裏に新規の図面 B を開き、どちらをアクティブにしたときに
	// vs.* がどちらの図面へ作るかを読む。B はこの節の中で閉じる（ブリッジは A しか片付けない）。
	{
		SxStep s(probe, ledger, "D01", "前面でない図面に vs.* が効くか（図面 2 枚）");
		if (!s.skip())
		{
			const Sint32 refA = SxActiveRef();
			probe.log("D01: 開く前 docs=" + SxDocsText() + " " + SxFrontWindows());
			const bool opened = gSDK->OpenDocumentPath(nullptr, false);
			const Sint32 refB = SxActiveRef();
			probe.log("D01: 図面 B を開いた OpenDocumentPath=" + SxFlag(opened) +
					  " A=" + std::to_string(static_cast<long>(refA)) +
					  " B=" + std::to_string(static_cast<long>(refB)) + " docs=" + SxDocsText() +
					  " " + SxFrontWindows());
			if (!opened || refB == refA || refB < 0)
			{
				probe.log("D01: 図面 B を開けなかったので、この節は打ち切る");
			}
			else
			{
				const std::vector<std::string> names = {"sx-d1-py", "sx-d1-vs", "sx-d2-py",
														"sx-d2-vs"};
				// 1) A へ切り替えて（B を裏に残して）走らせる。
				const bool swA = gSDK->SwitchToOpenFile(refA);
				probe.log("D01a: SwitchToOpenFile(A)=" + SxFlag(swA));
				SxMakeLayersHere(probe, py, vsEngine, "D01a", "sx-d1-py", "sx-d1-vs", "sx-d1-py");
				probe.log("D01a: レイヤの有無" + SxLayersPerDoc(names));
				// 2) B へ切り替えて走らせる。A で作ったレイヤを vs.GetObject で探せるかも見る。
				const bool swB = gSDK->SwitchToOpenFile(refB);
				probe.log("D01b: SwitchToOpenFile(B)=" + SxFlag(swB));
				SxMakeLayersHere(probe, py, vsEngine, "D01b", "sx-d2-py", "sx-d2-vs", "sx-d1-py");
				probe.log("D01b: レイヤの有無" + SxLayersPerDoc(names));
				// 3) B を閉じて A へ戻す。
				const bool swB2 = gSDK->SwitchToOpenFile(refB);
				const bool closed = gSDK->CloseDocument();
				const bool swA2 = gSDK->SwitchToOpenFile(refA);
				probe.log("D01: 片付け SwitchToOpenFile(B)=" + SxFlag(swB2) + " CloseDocument=" +
						  SxFlag(closed) + " SwitchToOpenFile(A)=" + SxFlag(swA2) +
						  " docs=" + SxDocsText() + " " + SxFrontWindows());
			}
		}
	}

	// ---- X: 落ちる見込みのあるもの（1 走行で 1 つずつ） -----------------------------
	SxPy(probe, ledger, py, "X01", "Python・無効なハンドルを vs.* へ（素のまま）",
		 "import vs\nh = vs.GetObject('sx-no-such-object')\nprint('h=' + repr(h))\n"
		 "print('name=' + repr(vs.GetName(h)))\nvs.HMove(h, 1, 1)\nprint('after')\n");
	SxVs(probe, ledger, vsEngine, "X02", "VectorScript・NIL のハンドルを HMove へ",
		 "PROCEDURE P;\nVAR h: HANDLE;\nBEGIN\n  h := GetObject('sx-no-such-object');\n"
		 "  HMove(h, 1, 1);\nEND;\nRUN(P);\n");
	// X03: 包みの無い sys.exit(3)。mac・VW 2026 では Py_Exit → exit() の後始末
	// （libredshift-core の静的デストラクタ）で CPU 100% のまま固まり、強制終了が要った（#350）。
	// Windows で確かめるために戻す（固まる前提。足跡簿が次の走行で飛ばす）。
	SxPy(probe, ledger, py, "X03", "Python・素のまま sys.exit(3)（包みなし。固まる見込み）",
		 "import sys\nprint('before')\nsys.exit(3)\n");

	ledger.append("done");
	probe.log("すべての節を通った（足跡簿に done。次の走行は頭からやり直す）");
}
