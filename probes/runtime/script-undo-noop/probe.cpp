//
//	probes/runtime/script-undo-noop/probe.cpp
//
//	[issue #359] 呼び出し元が開いた undo の記録の中で、何も作らないスクリプト・既存の図形を変える
//	スクリプトを走らせて EndUndoEvent で閉じたとき、取り消しで何が戻るかを実測する。
//
//	手順は CLI の run_script と同じ（SetUndoMethod(kUndoSwapObjects) ＋ NameUndoEvent で開き、
//	包みの Python を ScriptContext_Begin → ScriptContext_RunEx で走らせ、戻ったら EndUndoEvent）。
//	包みは #350 の script-errors と同じ形（compile / exec を Python の中で行い、例外を捕まえる）。
//
//	節（ログの見出しと同じ）:
//	  E  何も作らないスクリプト。前に「利用者の操作」を 2 段（レイヤ a・b を作る）積んでから走らせ、
//	     取り消しを 2 回掛ける。空の段が積まれたなら 1 回目は空振りし（b が残る）、積まれなければ
//	     1 回目で b、2 回目で a が消える。
//	       E1 print だけ / E2 構文エラー / E3 vs.* の失敗だけ（名前の無い GetObject）/
//	       E4 実行時エラー / E5 print だけを EndAndRemoveUndoEvent で閉じる（比べる相手）/
//	       E6 print だけを、記録を開かずに走らせる（比べる相手）
//	  M  既にある図形を変えるスクリプト。変更ごとに専用の下ごしらえ（レイヤと矩形）を 1 段で作り、
//	     変更を走らせて閉じ、取り消しを 3 回掛けて、どの回で何が戻るかを読む。
//	     各変更は「記録を開く」（M1〜M5）と「記録を開かない」（M1n〜M5n）の 2 通り。
//	       M1 HMove / M2 SetName / M3 SetClass / M4 DelObject / M5 SetLW
//
//	**ダイアログは出さない見込みのスクリプトだけを選んでいる**（構文エラーと実行時エラーは包みが
//	捕まえる。vs.* の失敗は「無い名前を引く」だけにし、NIL のハンドルを渡すものは避けた）。
//	図面が壊れたかは、取り消しのたびにレイヤの数と各レイヤの図形の数を書いて読む。
//	**取り消しで何が戻るかが問いなので、undo の記録を自分で開いて閉じる**（probes/runtime/README.md の
//	例外。script-errors の U の節と同じ）。新規の空図面で走らせる（MCP ブリッジの既定）。
//

#include "Probe.h"

#include "Interfaces/VectorWorks/Scripting/IPythonScriptEngine.h"
#include "VWFC/VWObjects/VWDocument.h"
#include "VWFC/VWObjects/VWLayerObj.h"

#include <functional>
#include <string>
#include <vector>

namespace
{
	using namespace VectorWorks::Scripting;

#if GS_MAC
	const char* const kSuOs = "mac";
#else
	const char* const kSuOs = "windows";
#endif

	std::string SuFlag(bool b)
	{
		return b ? "yes" : "no";
	}

	// 改行を見える形にして 1 行に収める。
	std::string SuOneLine(const std::string& s)
	{
		std::string out;
		for (char c : s)
		{
			if (c == '\n')
				out += "\\n";
			else if (c == '\r')
				out += "\\r";
			else
				out += c;
		}
		if (out.size() > 600)
			out = out.substr(0, 600) + "…";
		return out;
	}

	class SuLogger : public IPythonLogger
	{
	public:
		void LogStdOut(const char* msg) override
		{
			out += msg != nullptr ? msg : "";
		}

		void LogStdErr(const char* msg) override
		{
			err += msg != nullptr ? msg : "";
		}

		std::string out;
		std::string err;
	};

	// 包み。利用者のソースは三重引用符の生文字列で渡す（ここで渡すソースは ''' を含まない）。
	std::string SuWrap(const std::string& user)
	{
		return "import sys, io, json, traceback\n"
			   "__su_src = r'''" +
			   user +
			   "'''\n"
			   "__su_out = io.StringIO()\n"
			   "__su_res = {'status': 'ok'}\n"
			   "__su_saved = sys.stdout\n"
			   "sys.stdout = __su_out\n"
			   "try:\n"
			   "    exec(compile(__su_src, '<script>', 'exec'), {'__name__': '__main__'})\n"
			   "except SyntaxError as e:\n"
			   "    __su_res = {'status': 'syntax', 'line': e.lineno, 'message': e.msg}\n"
			   "except BaseException as e:\n"
			   "    __su_res = {'status': 'error', 'type': type(e).__name__, 'message': str(e)}\n"
			   "finally:\n"
			   "    sys.stdout = __su_saved\n"
			   "__su_res['stdout'] = __su_out.getvalue()\n"
			   "print('SURESULT ' + json.dumps(__su_res, ensure_ascii=False))\n";
	}

	// 包みを走らせる。記録の開閉はしない（呼ぶ側が行う）。
	void SuRun(vwprobe::Report& probe, IPythonScriptEnginePtr& py, const std::string& tag,
			   const std::string& user)
	{
		const std::string src = SuWrap(user);
		SuLogger begin;
		SuLogger run;
		const VCOMError b = py->ScriptContext_Begin(TXString(src.c_str()), &begin);
		const VCOMError r = py->ScriptContext_RunEx(&run);
		probe.log(tag + ": Begin=" + std::to_string(static_cast<long>(b)) +
				  " RunEx=" + std::to_string(static_cast<long>(r)) + " 出力=\"" +
				  SuOneLine(begin.out + run.out) + "\"" +
				  (begin.err.empty() && run.err.empty()
					   ? std::string()
					   : " stderr=\"" + SuOneLine(begin.err + run.err) + "\""));
	}

	std::string SuBuilding()
	{
		return " building=" + SuFlag(gSDK->IsCurrentlyBuildingAnUndoEvent());
	}

	// 図面の全体（レイヤの数と、各レイヤの名前・図形の数）。壊れていないかを読むため。
	std::string SuDrawing()
	{
		int layers = 0;
		std::string detail;
		for (MCObjectHandle h = VWDocument::GetDrawingHeaderFristMember(); h != nil;
			 h = gSDK->NextObject(h))
		{
			if (!VWLayerObj::IsLayerObject(h))
				continue;
			++layers;
			int objects = 0;
			for (MCObjectHandle o = gSDK->FirstMemberObj(h); o != nil; o = gSDK->NextObject(o))
				++objects;
			VWLayerObj layer(h);
			detail += " " + std::string(static_cast<const char*>(layer.GetObjectName())) + ":" +
					  std::to_string(objects);
		}
		return " レイヤ=" + std::to_string(layers) + " [" + detail + " ]";
	}

	bool SuLayerExists(const std::string& name)
	{
		const TXString wanted(name.c_str());
		for (MCObjectHandle h = VWDocument::GetDrawingHeaderFristMember(); h != nil;
			 h = gSDK->NextObject(h))
		{
			if (VWLayerObj::IsLayerObject(h) && VWLayerObj(h).GetObjectName() == wanted)
				return true;
		}
		return false;
	}

	std::string SuLayers(const std::vector<std::string>& names)
	{
		std::string out;
		for (const std::string& n : names)
			out += " " + n + "=" + SuFlag(SuLayerExists(n));
		return out;
	}

	// 矩形 1 つの状態（名前で引く。無ければ「無し」）。
	std::string SuRect(const std::string& name)
	{
		MCObjectHandle h = gSDK->GetNamedObject(TXString(name.c_str()));
		if (h == nil)
			return " " + name + "=無し";
		WorldRect bounds;
		gSDK->GetObjectBounds(h, bounds);
		TXString cls;
		gSDK->ClassIDToName(gSDK->GetObjectClass(h), cls);
		return " " + name + "=[left=" + std::to_string(static_cast<long>(bounds.Left())) +
			   " class=" + static_cast<const char*>(cls) +
			   " lw=" + std::to_string(gSDK->GetLineWeight(h)) + "]";
	}

	void SuOpen(const std::string& name)
	{
		gSDK->SetUndoMethod(kUndoSwapObjects);
		gSDK->NameUndoEvent(TXString(name.c_str()));
	}

	// 状態は取り消しの**後で**読む（文字列で受けると、呼ぶ側で取り消しの前に読まれてしまう。
	// e16a6d73a251 の Windows の 1 回目はそれで 1 段ずれて読めた）。
	void SuUndo(vwprobe::Report& probe, const std::string& tag, int i,
				const std::function<std::string()>& state)
	{
		const short u = gSDK->DoMenuName("Undo", 0);
		probe.log(tag + ": 取り消し " + std::to_string(i) +
				  " 回目 DoMenuName=" + std::to_string(u) + SuBuilding() + state());
	}

	// 残った記録を閉じる（閉じないとブリッジが次の受け付けを見送る）。
	void SuCloseLeftover(vwprobe::Report& probe, const std::string& tag)
	{
		if (!gSDK->IsCurrentlyBuildingAnUndoEvent())
			return;
		const Boolean ended = gSDK->EndUndoEvent();
		probe.log(tag + ": 残っていた記録を EndUndoEvent=" + SuFlag(ended) + SuBuilding());
	}

	// 「利用者の操作」1 段。レイヤを 1 枚作るスクリプトを記録の中で走らせて閉じる
	// （#350 で、取り消し 1 回で消えることを確かめた手順）。
	void SuUserOp(vwprobe::Report& probe, IPythonScriptEnginePtr& py, const std::string& tag,
				  const std::string& layer)
	{
		SuOpen("su user " + layer);
		SuRun(probe, py, tag + " 利用者の操作 " + layer,
			  "import vs\nvs.Layer('" + layer + "')\nvs.Rect(0, 0, 5, 5)\n");
		const Boolean ended = gSDK->EndUndoEvent();
		probe.log(tag + ": 利用者の操作 " + layer + " EndUndoEvent=" + SuFlag(ended) +
				  SuBuilding());
	}

	enum class SuClose
	{
		End,
		EndAndRemove,
		NotOpened
	};

	void SuEmpty(vwprobe::Report& probe, IPythonScriptEnginePtr& py, const std::string& tag,
				 const std::string& title, const std::string& user, SuClose close)
	{
		probe.log("---- " + tag + " " + title);
		const std::string a = "su-" + tag + "-a";
		const std::string b = "su-" + tag + "-b";
		SuUserOp(probe, py, tag, a);
		SuUserOp(probe, py, tag, b);
		probe.log(tag + ": 前" + SuBuilding() + SuLayers({a, b}) + SuDrawing());
		if (close != SuClose::NotOpened)
		{
			SuOpen("su " + tag);
			probe.log(tag + ": 記録を開いた" + SuBuilding());
		}
		SuRun(probe, py, tag, user);
		probe.log(tag + ": 走らせた後" + SuBuilding());
		if (close == SuClose::End)
		{
			const Boolean ended = gSDK->EndUndoEvent();
			probe.log(tag + ": EndUndoEvent=" + SuFlag(ended) + SuBuilding());
		}
		else if (close == SuClose::EndAndRemove)
		{
			gSDK->EndAndRemoveUndoEvent();
			probe.log(tag + ": EndAndRemoveUndoEvent" + SuBuilding());
		}
		else
		{
			SuCloseLeftover(probe, tag);
		}
		for (int i = 1; i <= 2; ++i)
			SuUndo(probe, tag, i, [&]() { return SuLayers({a, b}) + SuDrawing(); });
		SuCloseLeftover(probe, tag);
	}

	// 変更 1 つを、専用の下ごしらえ（レイヤ su-<t> と矩形 su-<t>-r を作る 1 段）の上で走らせ、
	// 取り消しを 3 回掛ける。空の段が上に積まれたなら 2 回目で変更が戻り、変更が記録されて
	// いないなら 2 回目で下ごしらえ（レイヤ）が消える。user は "{R}" を矩形の名前に置き換える。
	void SuModify(vwprobe::Report& probe, IPythonScriptEnginePtr& py, const std::string& tag,
				  const std::string& title, const std::string& user)
	{
		for (bool open : {true, false})
		{
			const std::string t = open ? tag : tag + "n";
			const std::string layer = "su-" + t;
			const std::string rect = layer + "-r";
			std::string src = user;
			for (std::size_t at = src.find("{R}"); at != std::string::npos; at = src.find("{R}"))
				src.replace(at, 3, rect);
			probe.log("---- " + t + " " + title + (open ? "（記録を開く）" : "（記録を開かない）"));
			SuOpen("su setup " + t);
			SuRun(probe, py, t + " 下ごしらえ",
				  "import vs\nvs.Layer('" + layer +
					  "')\nvs.Rect(20, 0, 30, 10)\n"
					  "h = vs.LNewObj()\nvs.SetName(h, '" +
					  rect + "')\nvs.SetLW(h, 10)\n");
			const Boolean setupEnded = gSDK->EndUndoEvent();
			auto state = [&]()
			{ return SuRect(rect) + SuRect(rect + "x") + SuLayers({layer}) + SuDrawing(); };
			probe.log(t + ": 下ごしらえ EndUndoEvent=" + SuFlag(setupEnded) + SuBuilding() +
					  state());
			if (open)
				SuOpen("su " + t);
			SuRun(probe, py, t, src);
			probe.log(t + ": 走らせた後" + SuBuilding() + state());
			if (open)
			{
				const Boolean ended = gSDK->EndUndoEvent();
				probe.log(t + ": EndUndoEvent=" + SuFlag(ended) + SuBuilding());
			}
			else
			{
				SuCloseLeftover(probe, t);
			}
			for (int i = 1; i <= 3; ++i)
				SuUndo(probe, t, i, state);
			SuCloseLeftover(probe, t);
		}
	}
} // namespace

VW_PROBE("script-undo-noop", "何も作らないスクリプトの取り消し", "空の記録と既存の図形の変更")
{
	probe.log(std::string("文脈: OS=") + kSuOs + SuBuilding() + SuDrawing());
	IPythonScriptEnginePtr py(IID_PythonScriptEngine);
	if (!py)
	{
		probe.fail("IPythonScriptEngine を取得できなかった");
		return;
	}
	SuCloseLeftover(probe, "開始");

	// ---- E: 何も作らないスクリプト ---------------------------------------------
	const std::string printOnly = "print('hello')\n";
	SuEmpty(probe, py, "E1", "print だけ", printOnly, SuClose::End);
	SuEmpty(probe, py, "E2", "構文エラー", "print('x'\n", SuClose::End);
	SuEmpty(probe, py, "E3", "vs.* の失敗だけ（無い名前を GetObject）",
			"import vs\nh = vs.GetObject('su-no-such-object')\nprint(h)\n", SuClose::End);
	SuEmpty(probe, py, "E4", "実行時エラー（何も作らない）", "x = 1\ny = x / 0\n", SuClose::End);
	SuEmpty(probe, py, "E5", "print だけを EndAndRemoveUndoEvent で閉じる", printOnly,
			SuClose::EndAndRemove);
	SuEmpty(probe, py, "E6", "print だけを記録を開かずに走らせる", printOnly, SuClose::NotOpened);

	// ---- M: 既にある図形を変えるスクリプト -------------------------------------
	// ---- M: 既にある図形を変えるスクリプト -------------------------------------
	// クラス su-cls は M3 の行き先。先に 1 段で作っておく。
	SuOpen("su classes");
	SuRun(probe, py, "M0", "import vs\nvs.NameClass('su-cls')\nvs.NameClass('None')\n");
	probe.log("M0: EndUndoEvent=" + SuFlag(gSDK->EndUndoEvent()) + SuBuilding());
	SuModify(probe, py, "M1", "HMove（100 右へ）",
			 "import vs\nvs.HMove(vs.GetObject('{R}'), 100, 0)\n");
	SuModify(probe, py, "M2", "SetName（末尾に x）",
			 "import vs\nvs.SetName(vs.GetObject('{R}'), '{R}x')\n");
	SuModify(probe, py, "M3", "SetClass（su-cls へ）",
			 "import vs\nvs.SetClass(vs.GetObject('{R}'), 'su-cls')\n");
	SuModify(probe, py, "M4", "DelObject", "import vs\nvs.DelObject(vs.GetObject('{R}'))\n");
	SuModify(probe, py, "M5", "SetLW（50 へ）", "import vs\nvs.SetLW(vs.GetObject('{R}'), 50)\n");

	probe.log("終わり" + SuBuilding() + SuDrawing());
}
