//
//	probes/runtime/export-pdf-pio-reset/probe.cpp
//
//	[issue #352] IExportPDF の書き出し（fResetPluginObjects）がプラグインオブジェクトを
//	リセットして図面を変えるかを実測する。
//
//	これまでの 3 回は、中身のハンドルやシート名で見ようとして見分けられなかった（Metrics
//	「PDF Export」）。ここでは、パラメータの値をリセットせずに書き換え（VWParametricObj::
//	SetParamString。レコードを書くだけ）、書き出しの後に中の文字がその値に変わったかで見る。
//	リセットされなければ文字は古いまま、リセットされれば新しい値になる。文字に出る値の無い
//	もの（図枠・データタグ）は、自分の undo イベントを開いたまま書き出し、中身の数が
//	ResetObject と同じに増えるか（作り直すと閉じるまで古い中身も数に入る）で見る。最後に ResetObject
//	を呼んで、そのパラメータが本当に文字に効くことを確かめる（対照）。
//
//	「オブジェクトの設定」のダイアログは、作る前に DefineCustomObject(…, kCustomObjectPrefNever)
//	で抑える（probes/runtime/README.md）。新規の空図面で 1 回走らせる。
//

#include "Probe.h"

#include "Interfaces/VectorWorks/Filing/IExportPDF.h"
#include "VWFC/VWObjects/VWParametricObj.h"

#include <chrono>
#include <filesystem>
#include <string>
#include <vector>

using namespace VectorWorks::Filing;

namespace
{
	using namespace VWFC::VWObjects;

	// kObjXPropResetBeforeExport（MiniCadHookIntf.h:320）。
	const Sint32 kPrResetBeforeExport = 23;

	std::string PrYesNo(bool value)
	{
		return value ? "yes" : "no";
	}

	std::string PrStr(const TXString& value)
	{
		return std::string(static_cast<const char*>(value));
	}

	// PrCollect は群の中の文字を入れ子まで集めて "|" でつなぐ。
	void PrCollect(MCObjectHandle group, std::string& out, int depth)
	{
		if (depth > 8)
		{
			return;
		}
		for (MCObjectHandle h = gSDK->FirstMemberObj(group); h != nullptr; h = gSDK->NextObject(h))
		{
			if (gSDK->GetObjectTypeN(h) == kTextNode)
			{
				out += "|" + PrStr(gSDK->GetTextChars(h));
			}
			else if (gSDK->FirstMemberObj(h) != nullptr)
			{
				PrCollect(h, out, depth + 1);
			}
		}
	}

	std::string PrTexts(MCObjectHandle pio)
	{
		std::string out;
		PrCollect(pio, out, 0);
		return out;
	}

	int PrCount(MCObjectHandle pio)
	{
		int count = 0;
		for (MCObjectHandle h = gSDK->FirstMemberObj(pio); h != nullptr; h = gSDK->NextObject(h))
		{
			++count;
		}
		return count;
	}

	struct PrPio
	{
		std::string name;
		MCObjectHandle handle = nullptr;
		MCObjectHandle first = nullptr;
		std::vector<TXString> params; // 文字に現れていた文字列のパラメータ
	};

	std::string PrState(PrPio& pio, const std::string& marker)
	{
		MCObjectHandle first = gSDK->FirstMemberObj(pio.handle);
		std::string texts = PrTexts(pio.handle);
		std::string out = pio.name + ": marker-in-text=" +
						  PrYesNo(!marker.empty() && texts.find(marker) != std::string::npos) +
						  " first-changed=" + PrYesNo(first != pio.first) +
						  " count=" + std::to_string(PrCount(pio.handle)) + " texts=" + texts;
		pio.first = first;
		return out;
	}

	void PrExport(vwprobe::Report& probe, IExportPDFPtr& pdf, const std::string& sheet,
				  const std::string& path)
	{
		IFileIdentifierPtr file(IID_FileIdentifier);
		if (!file || file->Set(TXString(path.c_str())) != kVCOMError_NoError)
		{
			probe.fail("export: IFileIdentifier::Set failed: " + path);
			return;
		}
		VCOMError opened = pdf->OpenPDFDocument(file);
		auto page = pdf->ExportPDFPages(TXString(sheet.c_str()));
		VCOMError closed = pdf->ClosePDFDocument();
		std::error_code sized;
		auto size = std::filesystem::file_size(path, sized);
		probe.log("  export: Open=" + std::to_string(opened) + " Pages=" + std::to_string(page) +
				  " Close=" + std::to_string(closed) +
				  " size=" + (sized ? sized.message() : std::to_string(size)) + " file=" + path);
	}
} // namespace

VW_PROBE("export-pdf-pio-reset", "PDF 書き出しとプラグインオブジェクト", "新規の空図面で 1 回")
{
	const std::string sheetName = "PR-1";
	MCObjectHandle sheet = gSDK->CreateLayer(TXString(sheetName.c_str()), kLayerSheet);
	if (sheet == nullptr)
	{
		probe.fail("CreateLayer(sheet) returned nil");
		return;
	}
	gSDK->SetCurrentLayer(sheet);

	// 書き出さないシートにも Drawing Label を置き、書き出したシートの外まで作り直すかを見る。
	MCObjectHandle other = gSDK->CreateLayer(TXString("PR-2"), kLayerSheet);
	gSDK->SetCurrentLayer(sheet);
	probe.log("other sheet PR-2: " + PrYesNo(other != nullptr));
	const std::vector<std::string> names = {"Drawing Label", "Title Block Border", "Data Tag",
											"North Arrow", "Revision Marker"};
	std::vector<PrPio> pios;
	double x = 0.0;
	std::vector<std::string> todo = names;
	if (other != nullptr)
	{
		todo.push_back("Drawing Label@PR-2");
	}
	for (const std::string& label : todo)
	{
		const bool onOther = label.find("@PR-2") != std::string::npos;
		const std::string name = onOther ? std::string("Drawing Label") : label;
		gSDK->SetCurrentLayer(onOther ? other : sheet);
		MCObjectHandle def =
			gSDK->DefineCustomObject(TXString(name.c_str()), kCustomObjectPrefNever);
		MCObjectHandle h = gSDK->CreateCustomObject(TXString(name.c_str()), WorldPt(x, 0.0));
		x += 2000.0;
		gSDK->SetCurrentLayer(sheet);
		if (h == nullptr)
		{
			probe.log("create " + name + ": nil (DefineCustomObject=" + PrYesNo(def != nullptr) +
					  ")");
			continue;
		}
		Boolean flagValue = false;
		bool readFlag = gSDK->GetObjectProperty(h, kPrResetBeforeExport, flagValue);
		PrPio pio;
		pio.name = label;
		pio.handle = h;
		pio.first = gSDK->FirstMemberObj(h);
		std::string texts = PrTexts(h);
		probe.log("create " + name + ": ResetBeforeExport=" +
				  (readFlag ? PrYesNo(flagValue != 0) : std::string("(unread)")) +
				  " count=" + std::to_string(PrCount(h)) + " texts=" + texts);
		VWParametricObj obj(h);
		const size_t count = obj.GetParamsCount();
		std::string listed;
		std::string all;
		std::vector<std::string> tokens;
		for (size_t from = 1; from <= texts.size();)
		{
			size_t bar = texts.find('|', from);
			if (bar == std::string::npos)
			{
				bar = texts.size();
			}
			tokens.push_back(texts.substr(from, bar - from));
			from = bar + 1;
		}
		for (size_t i = 0; i < count; ++i)
		{
			TXString param = obj.GetParamName(i);
			std::string pname = PrStr(param);
			std::string value = PrStr(obj.GetParamString(param));
			if (all.size() < 1500)
			{
				all += " " + pname + "=\"" + value.substr(0, 24) + "\"";
			}
			bool token = false;
			for (const std::string& t : tokens)
			{
				if (!value.empty() && t == value)
				{
					token = true;
				}
			}
			bool titled =
				pname.find("Title") != std::string::npos || pname.find("Num") != std::string::npos;
			if ((token && pio.name != "Title Block Border") ||
				(titled && pio.name != "Title Block Border" && pio.name != "Data Tag"))
			{
				pio.params.push_back(param);
				listed += " " + pname + "=\"" + value + "\"";
			}
		}
		probe.log("  all:" + all);
		probe.log("  params=" + std::to_string(count) +
				  " shown-in-text:" + (listed.empty() ? std::string(" (none)") : listed));
		pios.push_back(pio);
	}
	if (gSDK->IsCurrentlyBuildingAnUndoEvent())
	{
		probe.log("after create: EndUndoEvent=" + PrYesNo(gSDK->EndUndoEvent()));
	}

	IExportPDFPtr pdf(IID_ExportPDF);
	SExportPDFOptions saved;
	if (!pdf || pdf->GetOptions(saved) != kVCOMError_NoError)
	{
		probe.fail("IExportPDF::GetOptions failed");
		return;
	}
	SExportPDFOptions on = saved;
	on.fOpenInViewer = false;
	on.fExportRangeKind = SExportPDFOptions::eWholeAreaAsOnePage;
	on.fUpdateViewports = true;
	on.fResetPluginObjects = true;
	on.fRecalculateWorksheets = true;
	SExportPDFOptions off = on;
	off.fUpdateViewports = false;
	off.fResetPluginObjects = false;
	off.fRecalculateWorksheets = false;
	SExportPDFOptions pioOnly = off;
	pioOnly.fResetPluginObjects = true;

	auto stamp = std::chrono::system_clock::now().time_since_epoch().count();
	std::filesystem::path root = std::filesystem::temp_directory_path() /
								 "VwSdkProbes-export-pdf-pio-reset" / std::to_string(stamp);
	std::error_code made;
	std::filesystem::create_directories(root, made);

	struct PrCase
	{
		const char* key;
		const char* label;
		const SExportPDFOptions* options;
		bool removed;
	};
	const std::vector<PrCase> cases = {
		{"D", "3 updates off, plain", &off, false},
		{"E", "3 updates off, own event removed", &off, true},
		{"P", "only fResetPluginObjects on, plain", &pioOnly, false},
		{"Q", "only fResetPluginObjects on, own event removed", &pioOnly, true},
		{"A", "3 updates on, plain", &on, false},
		{"B", "3 updates on, own event removed", &on, true},
	};
	std::string marker;
	for (const PrCase& c : cases)
	{
		probe.log(std::string("case ") + c.key + ": " + c.label);
		int index = 0;
		for (PrPio& pio : pios)
		{
			++index;
			marker = std::string("MK") + c.key + std::to_string(index);
			VWParametricObj obj(pio.handle);
			if (pio.name == "Title Block Border")
			{
				// 格子の番号の並びを場合ごとに反転する（文字の並び 1|2|3 ↔ 3|2|1 で見る）。
				const char* order = (index + static_cast<int>(c.key[0])) % 2 == 0 ? "Right to Left"
																				  : "Left to Right";
				obj.SetParamString("Grid Number Order", order);
				probe.log("  set " + pio.name + " Grid Number Order=" + order);
			}
			for (const TXString& param : pio.params)
			{
				obj.SetParamString(param, TXString(marker.c_str()));
			}
		}
		index = 0;
		for (PrPio& pio : pios)
		{
			++index;
			probe.log("  before: " +
					  PrState(pio, std::string("MK") + c.key + std::to_string(index)));
		}
		probe.log("  SetOptions=" + std::to_string(pdf->SetOptions(*c.options)));
		if (c.removed)
		{
			gSDK->SetUndoMethod(kUndoSwapObjects);
			gSDK->NameUndoEvent("VwSdkProbes export");
		}
		PrExport(probe, pdf, sheetName, (root / (std::string("case-") + c.key + ".pdf")).string());
		index = 0;
		for (PrPio& pio : pios)
		{
			++index;
			probe.log("  after: " +
					  PrState(pio, std::string("MK") + c.key + std::to_string(index)));
		}
		if (c.removed)
		{
			probe.log("  EndAndRemoveUndoEvent=" + PrYesNo(gSDK->EndAndRemoveUndoEvent()));
			index = 0;
			for (PrPio& pio : pios)
			{
				++index;
				probe.log("  after remove: " +
						  PrState(pio, std::string("MK") + c.key + std::to_string(index)));
			}
		}
		probe.log("  building=" + PrYesNo(gSDK->IsCurrentlyBuildingAnUndoEvent()));
	}

	// 対照: パラメータを書き換えて ResetObject を呼べば文字が変わるか。
	probe.log("control: SetParamString then ResetObject");
	int index = 0;
	for (PrPio& pio : pios)
	{
		++index;
		marker = "MKR" + std::to_string(index);
		VWParametricObj obj(pio.handle);
		for (const TXString& param : pio.params)
		{
			obj.SetParamString(param, TXString(marker.c_str()));
		}
		if (pio.name == "Title Block Border")
		{
			const char* order =
				PrTexts(pio.handle).rfind("|1", 0) == 0 ? "Right to Left" : "Left to Right";
			obj.SetParamString("Grid Number Order", order);
			probe.log("  set " + pio.name + " Grid Number Order=" + order);
		}
		probe.log("  before: " + PrState(pio, marker));
		gSDK->ResetObject(pio.handle);
		probe.log("  after ResetObject: " + PrState(pio, marker));
	}
	if (gSDK->IsCurrentlyBuildingAnUndoEvent())
	{
		probe.log("end: EndUndoEvent=" + PrYesNo(gSDK->EndUndoEvent()));
	}
	probe.log("end: SetOptions(saved)=" + std::to_string(pdf->SetOptions(saved)));
}
