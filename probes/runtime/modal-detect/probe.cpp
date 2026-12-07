//
//	probes/runtime/modal-detect/probe.cpp
//
//	[issue #367] OS タイマーの刻みの中から、**Vectorworks 自身のモーダルのダイアログが表示されて
//	いる最中であること**を判定できるか。判定の候補を刻みごとに読み、値の組が変わったときだけ
//	一時ファイルへ 1 行書く。利用者が場面（フォントの置き換え・環境設定・保存の確認・自動保存・
//	レンダリング・ドラッグ・図面を開いた直後など）を順に起こし、もう一度走らせると報告する。
//	下敷きは #235 の `quit-in-user-modal`（PR #262 の履歴）。
//
//	走らせ方（同じものを 2 回走らせる）:
//	  1 回目  仕掛ける。図面に球を並べ（レンダリングに時間が掛かるように）、未保存の変更の印を
//	          付け、刻み（50 ms）と通知を仕掛けて戻る。刻みは最長 kMdMaxMs まで記録する。
//	  2 回目  記録を報告し、刻みを止める（書き溜めを消す）。次に走らせると 1 回目に戻る。
//
//	**終了は呼ばない。図面にも刻みの中からは書かない**（読むだけ）。
//
//	読む候補（いずれも刻みの中で読む）:
//	  * mac: 主ランループのモード（`NSModalPanelRunLoopMode` か）・`[NSApp modalWindow]`・
//	    `[NSApp keyWindow]` とそのシート・見えている窓のシート・`NNAApplication` の
//	    `_modalWindowStack`（SDK の `Include/OnlyMac/Cocoa/NNAApplication.h` に宣言のある
//	    インスタンス変数。中身の型は分からないので、`count` に応じるときだけ件数を読む）・
//	    同ヘッダの property `popoverModalWindow`。
//	  * Windows: VW の主窓（自プロセスの見えている持ち主の無い `Afx:` の窓）の `IsWindowEnabled`・
//	    自プロセスの見えている有効な `#32770` で見えている `Button` を持つもの・`GetActiveWindow`・
//	    `GetGUIThreadInfo` の旗（メニュー・移動とサイズ変更・捕捉）。
//	  * 両方: `IsCurrentlyBuildingAnUndoEvent()`・`IsDocumentReady()`・図面の数・
//	    最後の `kNotifyBeforePendingUpdate`（VW のアイドルから来る通知）からの経過。
//	あわせて通知（`DlgO` `BTOO` `ETOO` `dc0p` `dcop` `DCLS` `RndC` `RnMC` `BApQ`）の到着と、
//	400 ms より空いた刻みの「間」を書く。
//
//	**本体は降ろされないよう留める**（タイマーと通知の手続きが本体の中にあるため。
//	probes/runtime/README.md「戻った後に呼ばれるものを仕掛けない」の例外の作法）。
//

#include "Probe.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <system_error>
#include <vector>

#if GS_WIN
#	ifndef NOMINMAX
#		define NOMINMAX
#	endif
#	include <windows.h>
#else
#	include <CoreFoundation/CoreFoundation.h>
#	include <dlfcn.h>
#	include <objc/message.h>
#	include <objc/runtime.h>
// libobjc が公開している（ヘッダには無い）。刻みの中で作られる NSString などを片付ける。
extern "C" void* objc_autoreleasePoolPush(void);
extern "C" void objc_autoreleasePoolPop(void*);
#endif

#ifndef VW_PAYLOAD_BUILD_ID
#	define VW_PAYLOAD_BUILD_ID "local"
#endif

namespace
{
	const long long kMdTickMs = 50;
	const long long kMdMaxMs = 40LL * 60 * 1000; // 記録する長さの上限（40 分）
	const long long kMdGapMs = 400; // これより空いた刻みは「間」として書く
	const long long kMdBefoRecentMs = 1000; // BEFO がこれより新しければ「アイドルが回っている」
	const std::size_t kMdMaxEventLines = 4000; // 書き溜めの行数の上限
	const std::size_t kMdListMax = 700;		   // 窓の一覧を書く長さの上限

	std::filesystem::path MdDir()
	{
		std::error_code ec;
		std::filesystem::path dir = std::filesystem::temp_directory_path(ec);
		if (ec)
			dir = std::filesystem::path(".");
		return dir;
	}
	std::string MdEventsPath()
	{
		return (MdDir() / "VwSdkProbes-modal-detect-events.txt").string();
	}
	std::string MdCountsPath()
	{
		return (MdDir() / "VwSdkProbes-modal-detect-counts.txt").string();
	}
	std::string MdOwnerPath()
	{
		return (MdDir() / "VwSdkProbes-modal-detect-owner.txt").string();
	}

	std::string MdReadFirstLine(const std::string& path)
	{
		std::ifstream in(path);
		std::string line;
		std::getline(in, line);
		return line;
	}

	long long MdWallMs()
	{
		return (long long)std::chrono::duration_cast<std::chrono::milliseconds>(
				   std::chrono::system_clock::now().time_since_epoch())
			.count();
	}

	// 人が「何時何分ごろに環境設定を開いた」と突き合わせられるよう、現地時刻も書く。
	std::string MdClock()
	{
		const std::time_t t = std::time(nullptr);
		std::tm tmv{};
#if GS_WIN
		localtime_s(&tmv, &t);
#else
		localtime_r(&t, &tmv);
#endif
		char buf[16] = {0};
		std::strftime(buf, sizeof(buf), "%H:%M:%S", &tmv);
		return buf;
	}

	std::string MdYesNo(bool b)
	{
		return b ? "yes" : "no";
	}

	std::string MdCap(const std::string& s)
	{
		if (s.size() <= kMdListMax)
			return s;
		return s.substr(0, kMdListMax) + "…";
	}

	int MdDocCount()
	{
		VectorWorks::TVWArray_OpenFileInformation list;
		gSDK->GetOpenFilesList(list);
		return (int)list.GetSize();
	}

	// --- 候補の読み取り ------------------------------------------------------
	//
	// sample.key は「判定に効く値」の組（変わったら 1 行書く）。sample.list は見えている窓の
	// 一覧（変わったら別の行で書く。パレットの出し入れで動くので key には入れない）。
	struct MdSample
	{
		std::string key;
		std::string list;
		// 候補ごとの「モーダル」の判定（集計に使う）
		bool c1 = false;
		bool c2 = false;
		bool c3 = false;
		bool c4 = false;
	};

#if GS_WIN
	HWND gMdMainWnd = nullptr;

	std::string MdUtf8(const wchar_t* w)
	{
		if (w == nullptr || *w == 0)
			return std::string();
		const int n = ::WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
		if (n <= 1)
			return std::string();
		std::string out((std::size_t)n, '\0');
		::WideCharToMultiByte(CP_UTF8, 0, w, -1, &out[0], n, nullptr, nullptr);
		out.resize((std::size_t)n - 1);
		return out;
	}

	std::string MdClass(HWND h)
	{
		wchar_t cls[128] = {0};
		::GetClassNameW(h, cls, 128);
		return MdUtf8(cls);
	}

	std::string MdWndText(HWND h)
	{
		if (h == nullptr)
			return "-";
		wchar_t title[256] = {0};
		::GetWindowTextW(h, title, 256);
		DWORD pid = 0;
		::GetWindowThreadProcessId(h, &pid);
		return MdClass(h) + ":\"" + MdUtf8(title) + "\"" +
			   (pid == ::GetCurrentProcessId() ? "" : "(別プロセス)");
	}

	struct MdButtonScan
	{
		int visibleButtons = 0;
	};

	BOOL CALLBACK MdEnumChild(HWND h, LPARAM lp)
	{
		MdButtonScan* scan = reinterpret_cast<MdButtonScan*>(lp);
		if (::IsWindowVisible(h) && MdClass(h) == "Button")
			++scan->visibleButtons;
		return TRUE;
	}

	struct MdWinScan
	{
		DWORD pid = 0;
		HWND afxMain = nullptr;
		std::string list;
		std::string dialogs; // 見えている #32770 で見えている Button を持つもの
		int dialogsEnabled = 0;
	};

	BOOL CALLBACK MdEnumTop(HWND h, LPARAM lp)
	{
		MdWinScan* scan = reinterpret_cast<MdWinScan*>(lp);
		DWORD pid = 0;
		::GetWindowThreadProcessId(h, &pid);
		if (pid != scan->pid || !::IsWindowVisible(h))
			return TRUE;
		const std::string cls = MdClass(h);
		const bool enabled = ::IsWindowEnabled(h) != FALSE;
		const HWND owner = ::GetWindow(h, GW_OWNER);
		if (scan->afxMain == nullptr && owner == nullptr && cls.rfind("Afx:", 0) == 0)
			scan->afxMain = h;
		if (!scan->list.empty())
			scan->list += " | ";
		scan->list += MdWndText(h) + (enabled ? ":on" : ":off");
		if (cls == "#32770")
		{
			MdButtonScan b;
			::EnumChildWindows(h, &MdEnumChild, reinterpret_cast<LPARAM>(&b));
			if (b.visibleButtons > 0)
			{
				if (!scan->dialogs.empty())
					scan->dialogs += " | ";
				scan->dialogs += MdWndText(h) + (enabled ? ":on" : ":off") +
								 ":btn=" + std::to_string(b.visibleButtons);
				if (enabled)
					++scan->dialogsEnabled;
			}
		}
		return TRUE;
	}

	MdWinScan MdScan()
	{
		MdWinScan scan;
		scan.pid = ::GetCurrentProcessId();
		::EnumWindows(&MdEnumTop, reinterpret_cast<LPARAM>(&scan));
		return scan;
	}

	std::string MdGuiFlags(HWND& capture)
	{
		GUITHREADINFO gti{};
		gti.cbSize = sizeof(gti);
		capture = nullptr;
		if (!::GetGUIThreadInfo(::GetCurrentThreadId(), &gti))
			return "gui=(読めない)";
		capture = gti.hwndCapture;
		std::string f;
		if (gti.flags & GUI_INMENUMODE)
			f += "menu,";
		if (gti.flags & GUI_POPUPMENUMODE)
			f += "popup,";
		if (gti.flags & GUI_SYSTEMMENUMODE)
			f += "sysmenu,";
		if (gti.flags & GUI_INMOVESIZE)
			f += "movesize,";
		if (gti.flags & GUI_CARETBLINKING)
			f += "caret,";
		if (f.empty())
			f = "-";
		else
			f.pop_back();
		return "gui=" + f;
	}

	MdSample MdRead()
	{
		MdSample s;
		const MdWinScan scan = MdScan();
		// 主窓は仕掛けたときに見つけたもの。消えていたら探し直す。
		if (gMdMainWnd == nullptr || !::IsWindow(gMdMainWnd))
			gMdMainWnd = scan.afxMain;
		const bool mainEnabled =
			gMdMainWnd != nullptr && ::IsWindow(gMdMainWnd) && ::IsWindowEnabled(gMdMainWnd);
		HWND capture = nullptr;
		const std::string gui = MdGuiFlags(capture);
		const HWND active = ::GetActiveWindow();
		// C1: 主窓が無効
		s.c1 = gMdMainWnd != nullptr && !mainEnabled;
		// C2: 有効な #32770 で見えている Button を持つものがある
		s.c2 = scan.dialogsEnabled > 0;
		// C3: 自スレッドの活性の窓が主窓でない（主窓の子孫でもない）
		s.c3 = active != nullptr && active != gMdMainWnd &&
			   ::GetAncestor(active, GA_ROOTOWNER) != gMdMainWnd;
		// C4: 未使用（mac の _modalWindowStack に当たるものは無い）
		std::ostringstream k;
		k << "C1(main_off)=" << MdYesNo(s.c1) << " C2(dlg32770)=" << MdYesNo(s.c2)
		  << " C3(active!=main)=" << MdYesNo(s.c3) << " active=[" << MdWndText(active) << "]"
		  << " dlgs=[" << scan.dialogs << "] " << gui
		  << " capture=" << (capture == nullptr ? "-" : MdClass(capture));
		s.key = k.str();
		s.list = MdCap(scan.list);
		return s;
	}
#else
	id MdMsg(id obj, const char* sel)
	{
		if (obj == nil)
			return nil;
		return ((id(*)(id, SEL))objc_msgSend)(obj, sel_registerName(sel));
	}
	bool MdResponds(id obj, const char* sel)
	{
		if (obj == nil)
			return false;
		return ((BOOL(*)(id, SEL, SEL))objc_msgSend)(obj, sel_registerName("respondsToSelector:"),
													 sel_registerName(sel)) != NO;
	}
	std::string MdNsString(id str)
	{
		if (str == nil)
			return std::string();
		const char* c =
			((const char* (*)(id, SEL))objc_msgSend)(str, sel_registerName("UTF8String"));
		return c != nullptr ? std::string(c) : std::string();
	}
	std::string MdWindowName(id w)
	{
		if (w == nil)
			return "-";
		return std::string(object_getClassName(w)) + ":\"" + MdNsString(MdMsg(w, "title")) + "\"";
	}

	std::string MdRunLoopMode()
	{
		CFStringRef mode = ::CFRunLoopCopyCurrentMode(::CFRunLoopGetMain());
		if (mode == nullptr)
			return "(ランループの外)";
		char buf[256] = {0};
		std::string out = ::CFStringGetCString(mode, buf, sizeof(buf), kCFStringEncodingUTF8)
							  ? std::string(buf)
							  : std::string("(読めない)");
		::CFRelease(mode);
		return out;
	}

	// NNAApplication の _modalWindowStack。読めなければ "-"、件数が読めなければ型名だけ。
	std::string MdModalStack(id app, long long& count)
	{
		count = -1;
		if (app == nil)
			return "-";
		Ivar iv = class_getInstanceVariable(object_getClass(app), "_modalWindowStack");
		if (iv == nullptr)
			return "(変数なし)";
		id stack = object_getIvar(app, iv);
		if (stack == nil)
			return "nil";
		std::string out = object_getClassName(stack);
		if (MdResponds(stack, "count"))
		{
			count = (long long)((unsigned long (*)(id, SEL))objc_msgSend)(
				stack, sel_registerName("count"));
			out += ":" + std::to_string(count);
		}
		return out;
	}

	MdSample MdRead()
	{
		MdSample s;
		void* pool = objc_autoreleasePoolPush();
		id app = ((id(*)(id, SEL))objc_msgSend)((id)objc_getClass("NSApplication"),
												sel_registerName("sharedApplication"));
		const std::string mode = MdRunLoopMode();
		id modal = MdMsg(app, "modalWindow");
		id key = MdMsg(app, "keyWindow");
		// NNAApplication の popoverModalWindow（同ヘッダの property）。VW 独自のモーダルの入口。
		id popover = MdResponds(app, "popoverModalWindow") ? MdMsg(app, "popoverModalWindow") : nil;
		id keySheet = MdResponds(key, "attachedSheet") ? MdMsg(key, "attachedSheet") : nil;
		long long stackCount = -1;
		const std::string stack = MdModalStack(app, stackCount);

		id wins = MdMsg(app, "windows");
		const unsigned long n =
			wins == nil
				? 0
				: ((unsigned long (*)(id, SEL))objc_msgSend)(wins, sel_registerName("count"));
		std::string list;
		std::string sheets;
		int visible = 0;
		for (unsigned long i = 0; i < n; ++i)
		{
			id w = ((id(*)(id, SEL, unsigned long))objc_msgSend)(
				wins, sel_registerName("objectAtIndex:"), i);
			if (!((BOOL(*)(id, SEL))objc_msgSend)(w, sel_registerName("isVisible")))
				continue;
			++visible;
			if (!list.empty())
				list += " | ";
			list += MdWindowName(w);
			id sheet = MdMsg(w, "attachedSheet");
			if (sheet != nil)
			{
				if (!sheets.empty())
					sheets += " | ";
				sheets += MdWindowName(w) + ">" + MdWindowName(sheet);
			}
		}
		// C1: [NSApp modalWindow] が nil でない
		s.c1 = modal != nil;
		// C2: モードが NSModalPanelRunLoopMode
		s.c2 = mode == "NSModalPanelRunLoopMode";
		// C3: 見えている窓にシートが付いている
		s.c3 = !sheets.empty();
		// C4: _modalWindowStack の件数が 1 以上
		s.c4 = stackCount > 0;
		std::ostringstream k;
		k << "C1(modalWindow)=" << MdYesNo(s.c1) << " C2(modalMode)=" << MdYesNo(s.c2)
		  << " C3(sheet)=" << MdYesNo(s.c3) << " C4(stack)=" << MdYesNo(s.c4) << " mode=" << mode
		  << " modal=[" << MdWindowName(modal) << "] key=[" << MdWindowName(key) << "]"
		  << " keySheet=[" << MdWindowName(keySheet) << "] sheets=[" << sheets << "]"
		  << " stack=" << stack << " popover=[" << MdWindowName(popover) << "]";
		s.key = k.str();
		s.list =
			"nswin=" + std::to_string(visible) + "/" + std::to_string(n) + " [" + MdCap(list) + "]";
		objc_autoreleasePoolPop(pool);
		return s;
	}
#endif

	// -----------------------------------------------------------------------
	// 刻みが持ち越す状態。**意図して leak する**（タイマーはプローブより長生き）。
	struct MdState
	{
		std::string owner;
		std::string events;
		std::string counts;
		std::chrono::steady_clock::time_point armedAt;
		long long ticks = 0;
		long long ticksC1 = 0;
		long long ticksC2 = 0;
		long long ticksC3 = 0;
		long long ticksC4 = 0;
		long long ticksUndo = 0;
		long long ticksBefoStale = 0;
		long long maxGapMs = 0;
		long long gaps = 0;
		long long lastTickMs = -1;
		long long lastBefoMs = -1;
		long long befo = 0;
		long long notifies = 0;
		std::size_t lines = 0;
		std::string lastKey;
		std::string lastList;
		bool inTick = false;
		bool disarmed = false;
	};

	MdState* gMdState = nullptr;
#if GS_WIN
	UINT_PTR gMdTimer = 0;
#else
	CFRunLoopTimerRef gMdTimer = nullptr;
#endif

	long long MdElapsedMs(const MdState& st)
	{
		return (long long)std::chrono::duration_cast<std::chrono::milliseconds>(
				   std::chrono::steady_clock::now() - st.armedAt)
			.count();
	}

	std::string MdStamp(const MdState& st)
	{
		return "t_ms=" + std::to_string(MdElapsedMs(st)) + " " + MdClock();
	}

	// 1 行書いて閉じる。毎回開き直すので、Vectorworks ごと終わってもそこまでが残る。
	void MdAppend(MdState& st, const std::string& line)
	{
		if (st.lines >= kMdMaxEventLines)
			return;
		++st.lines;
		std::ofstream out(st.events, std::ios::app);
		if (!out)
			return;
		out << line << "\n";
		if (st.lines == kMdMaxEventLines)
			out << "（行数の上限に達した。以後は数だけ数える）\n";
	}

	void MdWriteCounts(const MdState& st)
	{
		std::ofstream out(st.counts, std::ios::trunc);
		if (!out)
			return;
		out << "heartbeat_wall_ms " << MdWallMs() << "\n"
			<< "elapsed_ms " << MdElapsedMs(st) << "\n"
			<< "ticks " << st.ticks << "\n"
			<< "ticks_C1 " << st.ticksC1 << "\n"
			<< "ticks_C2 " << st.ticksC2 << "\n"
			<< "ticks_C3 " << st.ticksC3 << "\n"
			<< "ticks_C4 " << st.ticksC4 << "\n"
			<< "ticks_undo_yes " << st.ticksUndo << "\n"
			<< "ticks_befo_stale " << st.ticksBefoStale << "\n"
			<< "befo " << st.befo << "\n"
			<< "notifies " << st.notifies << "\n"
			<< "gaps_over_" << kMdGapMs << "ms " << st.gaps << "\n"
			<< "max_gap_ms " << st.maxGapMs << "\n";
	}

	bool MdOwnerOk(MdState* st)
	{
		if (MdReadFirstLine(MdOwnerPath()) == st->owner)
			return true;
		st->disarmed = true; // 書き溜めはもう別の持ち主のもの（報告で消された）。止まる
		return false;
	}

	// --- 通知 ---------------------------------------------------------------
	struct MdNotify
	{
		Sint32 code;
		StatusProcPtr proc;
	};

	std::string MdFourCC(Sint32 code)
	{
		std::string s;
		for (int shift = 24; shift >= 0; shift -= 8)
		{
			const char c = (char)((code >> shift) & 0xFF);
			s += (c >= 32 && c < 127) ? c : '?';
		}
		return s;
	}

	template <Sint32 kCode> void MdOnNotify(StatusID, StatusData)
	{
		MdState* st = gMdState;
		if (st == nullptr || st->disarmed)
			return;
		if (kCode == kNotifyBeforePendingUpdate)
		{
			// アイドルから 20 ms ほどおきに来るので、行には書かず時刻だけ覚える。
			++st->befo;
			st->lastBefoMs = MdElapsedMs(*st);
			return;
		}
		++st->notifies;
		MdAppend(*st, "notify " + MdFourCC(kCode) + " " + MdStamp(*st) +
						  (st->inTick ? " (刻みの中)" : ""));
	}

	const MdNotify kMdNotifies[] = {
		{kNotifyBeforePendingUpdate, &MdOnNotify<kNotifyBeforePendingUpdate>},
		{kNotifyDialogDisplayImminent, &MdOnNotify<kNotifyDialogDisplayImminent>},
		{kNotifyBeginToolMode, &MdOnNotify<kNotifyBeginToolMode>},
		{kNotifyEndToolMode, &MdOnNotify<kNotifyEndToolMode>},
		{kNotifyDocPreOpen, &MdOnNotify<kNotifyDocPreOpen>},
		{kNotifyDocOpen, &MdOnNotify<kNotifyDocOpen>},
		{kNotifyDocClose, &MdOnNotify<kNotifyDocClose>},
		{kNotifyRenderModeAboutToChange, &MdOnNotify<kNotifyRenderModeAboutToChange>},
		{kNotifyRenderModeChanged, &MdOnNotify<kNotifyRenderModeChanged>},
		{kNotifyBeforeApplicationQuit, &MdOnNotify<kNotifyBeforeApplicationQuit>},
	};

	void MdStopTimer()
	{
#if GS_WIN
		if (gMdTimer != 0)
			::KillTimer(nullptr, gMdTimer);
		gMdTimer = 0;
#else
		if (gMdTimer != nullptr)
		{
			::CFRunLoopTimerInvalidate(gMdTimer);
			::CFRelease(gMdTimer);
			gMdTimer = nullptr;
		}
#endif
		for (const MdNotify& n : kMdNotifies)
			gSDK->UnregisterNotificationProcedure(n.proc, (OSType)n.code);
	}

	void MdDisarm(const std::string& why)
	{
		MdState* st = gMdState;
		const bool write = st != nullptr && !st->disarmed;
		if (st != nullptr)
			st->disarmed = true;
		MdStopTimer();
		if (write)
		{
			MdWriteCounts(*st);
			MdAppend(*st, "disarm " + MdStamp(*st) + " why=" + why);
		}
	}

	void MdAtExit()
	{
		// 書き溜めがまだこの像のものなら書く（gSDK は呼ばない）。
		MdState* st = gMdState;
		if (st == nullptr || st->disarmed || MdReadFirstLine(MdOwnerPath()) != st->owner)
			return;
		MdWriteCounts(*st);
		MdAppend(*st, "atexit " + MdStamp(*st) + " (gSDK は呼ばない)");
	}

	void MdTick()
	{
		MdState* st = gMdState;
		if (st == nullptr || st->disarmed || st->inTick)
			return;
		if (!MdOwnerOk(st))
		{
			MdStopTimer();
			return;
		}
		st->inTick = true;
		++st->ticks;
		const long long now = MdElapsedMs(*st);
		if (st->lastTickMs >= 0)
		{
			const long long gap = now - st->lastTickMs;
			if (gap > st->maxGapMs)
				st->maxGapMs = gap;
			if (gap > kMdGapMs)
			{
				++st->gaps;
				MdAppend(*st, "gap " + MdStamp(*st) + " gap_ms=" + std::to_string(gap));
			}
		}
		st->lastTickMs = now;

		// **gSDK を呼ぶ前に、OS の側の値を読む**（落ちたら、その前の行が最後に残る）。
		const MdSample s = MdRead();
		const bool undo = gSDK->IsCurrentlyBuildingAnUndoEvent();
		const bool ready = gSDK->IsDocumentReady();
		const int docs = MdDocCount();
		const bool befoStale = st->lastBefoMs < 0 || now - st->lastBefoMs >= kMdBefoRecentMs;
		if (s.c1)
			++st->ticksC1;
		if (s.c2)
			++st->ticksC2;
		if (s.c3)
			++st->ticksC3;
		if (s.c4)
			++st->ticksC4;
		if (undo)
			++st->ticksUndo;
		if (befoStale)
			++st->ticksBefoStale;

		std::ostringstream key;
		key << s.key << " befo_stale=" << MdYesNo(befoStale) << " undo=" << MdYesNo(undo)
			<< " ready=" << MdYesNo(ready) << " docs=" << docs;
		if (key.str() != st->lastKey)
		{
			MdAppend(*st, "state " + MdStamp(*st) + " tick=" + std::to_string(st->ticks) + " " +
							  key.str());
			st->lastKey = key.str();
			MdWriteCounts(*st);
		}
		if (s.list != st->lastList)
		{
			MdAppend(*st, "wins " + MdStamp(*st) + " " + s.list);
			st->lastList = s.list;
		}
		if (st->ticks % 20 == 0)
			MdWriteCounts(*st);
		st->inTick = false;
		if (now > kMdMaxMs)
			MdDisarm("time-limit");
	}

#if GS_WIN
	VOID CALLBACK MdWinTick(HWND, UINT, UINT_PTR, DWORD)
	{
		MdTick();
	}
#else
	void MdCFTick(CFRunLoopTimerRef, void*)
	{
		MdTick();
	}
#endif

	std::string MdPinSelf(std::string& pinnedPath)
	{
#if GS_WIN
		HMODULE mod = nullptr;
		const DWORD flags = GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN;
		if (::GetModuleHandleExW(flags, (LPCWSTR)&MdPinSelf, &mod) == 0)
			return "GetModuleHandleExW(PIN) が失敗した（GetLastError=" +
				   std::to_string((unsigned long)::GetLastError()) + "）";
		char buf[MAX_PATH] = {0};
		const DWORD n = ::GetModuleFileNameA(mod, buf, MAX_PATH);
		pinnedPath = (n > 0 && n < MAX_PATH) ? std::string(buf) : std::string("(名前が読めない)");
		return std::string();
#else
		::Dl_info info;
		if (::dladdr((const void*)&MdPinSelf, &info) == 0 || info.dli_fname == nullptr)
			return "dladdr が失敗した";
		void* handle = ::dlopen(info.dli_fname, RTLD_NOLOAD | RTLD_LAZY);
		if (handle == nullptr)
			return std::string("dlopen(RTLD_NOLOAD) が失敗した: ") + info.dli_fname;
		pinnedPath = info.dli_fname;
		return std::string();
#endif
	}

	std::vector<std::string> MdReadLines(const std::string& path)
	{
		std::vector<std::string> lines;
		std::ifstream in(path);
		std::string line;
		while (std::getline(in, line))
			lines.push_back(line);
		return lines;
	}

	void MdReport(vwprobe::Report& probe)
	{
		std::error_code ec;
		// 同じ像の刻みならここで止める。別の像（Windows は本体を複製して読み込みうる）の刻みは、
		// 持ち主の札が消えたのを見て次の刻みで自分で止まる。
		if (gMdState != nullptr && !gMdState->disarmed)
			MdDisarm("report");
		std::filesystem::remove(MdOwnerPath(), ec);
		const std::vector<std::string> counts = MdReadLines(MdCountsPath());
		const std::vector<std::string> events = MdReadLines(MdEventsPath());
		probe.log("■ 記録（" + std::to_string(events.size()) + " 行）");
		for (const std::string& line : events)
			probe.log("  " + line);
		probe.log("  -- 数 --");
		for (const std::string& line : counts)
			probe.log("  " + line);
		std::filesystem::remove(MdEventsPath(), ec);
		std::filesystem::remove(MdCountsPath(), ec);
		probe.log("");
		probe.log("■ 刻みを止めた（次に走らせると仕掛け直す）");
	}

	// レンダリングに数秒掛かるよう、球を 6×6×6 並べる。自動で開いた undo イベントは閉じる。
	int MdMakeSpheres()
	{
		int made = 0;
		for (int x = 0; x < 6; ++x)
		{
			for (int y = 0; y < 6; ++y)
			{
				for (int z = 0; z < 6; ++z)
				{
					const WorldPt3 c(x * 600.0, y * 600.0, z * 600.0);
					if (gSDK->CreateSphere(c, 250.0) != nullptr)
						++made;
				}
			}
		}
		gSDK->EndUndoEvent();
		return made;
	}

	void MdArm(vwprobe::Report& probe)
	{
		const int docs = MdDocCount();
		if (docs < 1)
		{
			probe.fail("図面が開いていない（新規の空図面で走らせる）");
			return;
		}
		std::string pinnedPath;
		const std::string trouble = MdPinSelf(pinnedPath);
		if (!trouble.empty())
		{
			probe.fail("本体をピン留めできなかったので仕掛けない（" + trouble + "）");
			return;
		}
		const int spheres = MdMakeSpheres();
		gSDK->MarkCurrentDocChanged();
		probe.log("球を " + std::to_string(spheres) + " 個作り、未保存の変更の印を付けた");

#if GS_WIN
		gMdMainWnd = MdScan().afxMain;
		probe.log("主窓: " + MdWndText(gMdMainWnd));
#endif
		gMdState = new MdState();
		MdState* st = gMdState;
		st->owner = std::to_string(MdWallMs()) + "-" + VW_PAYLOAD_BUILD_ID;
		st->events = MdEventsPath();
		st->counts = MdCountsPath();
		st->armedAt = std::chrono::steady_clock::now();
		{
			std::ofstream out(MdOwnerPath(), std::ios::trunc);
			out << st->owner << "\n";
		}
		std::error_code ec;
		std::filesystem::remove(st->events, ec);
		MdAppend(*st, "arm " + MdStamp(*st) + " owner=" + st->owner +
						  " build=" + VW_PAYLOAD_BUILD_ID + " pinned=" + pinnedPath +
						  " spheres=" + std::to_string(spheres));
		{
			// コマンドの中（＝ピッカーを閉じた後）の値も 1 度書いておく（基準）。
			const MdSample s = MdRead();
			MdAppend(*st, "in-command " + s.key);
			MdAppend(*st, "in-command-wins " + s.list);
		}
		std::string reg;
		for (const MdNotify& n : kMdNotifies)
		{
			const Boolean ok = gSDK->RegisterNotificationProcedure(n.proc, (OSType)n.code);
			reg += " " + MdFourCC(n.code) + "=" + (ok ? "ok" : "NG");
		}
		MdAppend(*st, "register" + reg);
		MdWriteCounts(*st);
		static bool sAtExit = false; // 像ごとに 1 度
		if (!sAtExit)
			sAtExit = std::atexit(&MdAtExit) == 0;

#if GS_WIN
		gMdTimer = ::SetTimer(nullptr, 0, (UINT)kMdTickMs, &MdWinTick);
		const bool armed = gMdTimer != 0;
#else
		const CFAbsoluteTime t = (CFAbsoluteTime)kMdTickMs / 1000.0;
		gMdTimer = ::CFRunLoopTimerCreate(kCFAllocatorDefault, ::CFAbsoluteTimeGetCurrent() + t, t,
										  0, 0, &MdCFTick, nullptr);
		const bool armed = gMdTimer != nullptr;
		if (armed)
			::CFRunLoopAddTimer(::CFRunLoopGetMain(), gMdTimer, kCFRunLoopCommonModes);
#endif
		if (!armed)
		{
			probe.fail("タイマーを仕掛けられなかった");
			MdDisarm("arm-failed");
			return;
		}
		probe.log("■ 仕掛けた（最長 " + std::to_string(kMdMaxMs / 60000) +
				  " 分記録する）。場面を順に起こしてから、もう一度走らせると報告する。");
		probe.log("  書き溜め: " + st->events);
	}
} // namespace

VW_PROBE("modal-detect", "VW のモーダルの判定", "刻みからモーダルの最中を判定する候補を記録")
{
	std::error_code ec;
	if (std::filesystem::exists(MdEventsPath(), ec))
	{
		MdReport(probe);
		return;
	}
	MdArm(probe);
}
