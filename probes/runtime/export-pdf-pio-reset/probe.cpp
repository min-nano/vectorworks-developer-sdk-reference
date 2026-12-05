//
//	probes/runtime/export-pdf-pio-reset/probe.cpp
//
//	[issue #352] IExportPDF の書き出し（fResetPluginObjects）がプラグインオブジェクトを
//	リセットして図面を変えるかを実測する。
//
//	1 回目（PR #353 の e63e53c / 2c073b8）では、既定のプラグインオブジェクトを作って中身
//	（FirstMemberObj）のハンドルが変わるかで見たが、ResetObject でも変わらないものがあり
//	見分けられなかった。ここでは図面ラベル（Drawing Label。kObjXPropResetBeforeExport が
//	yes）をシートに置き、シートレイヤの名前（シート番号）を変えて古くしてから書き出し、
//	ラベルの中の文字が新しい名前に変わるかで見る。
//	書き出しは 3 通り: 更新の設定を偽（D）／真・囲まない（A）／真・自分のイベントで囲んで
//	EndAndRemoveUndoEvent（B）。新規の空図面で 1 回走らせる。図面ラベルを作るときに
//	「オブジェクトの設定」が出る（人かコンピュータの操作で OK を押す）。
//

#include "Probe.h"

#include "Interfaces/VectorWorks/Filing/IExportPDF.h"

#include <chrono>
#include <filesystem>
#include <string>
#include <vector>

using namespace VectorWorks::Filing;

namespace
{
	std::string PrYesNo(bool value)
	{
		return value ? "yes" : "no";
	}

	// PrCollect は群の中の文字を入れ子まで集めて "|" でつなぐ。
	void PrCollect(MCObjectHandle group, std::string& out)
	{
		for (MCObjectHandle h = gSDK->FirstMemberObj(group); h != nullptr; h = gSDK->NextObject(h))
		{
			if (gSDK->GetObjectTypeN(h) == kTextNode)
			{
				out += "|" + std::string(static_cast<const char*>(gSDK->GetTextChars(h)));
			}
			else if (gSDK->FirstMemberObj(h) != nullptr)
			{
				PrCollect(h, out);
			}
		}
	}

	std::string PrTexts(MCObjectHandle label)
	{
		std::string out;
		PrCollect(label, out);
		return "texts=" + out;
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
	std::string sheetName = "PR-0";
	MCObjectHandle sheet = gSDK->CreateLayer(TXString(sheetName.c_str()), kLayerSheet);
	if (sheet == nullptr)
	{
		probe.fail("CreateLayer(sheet) returned nil");
		return;
	}
	gSDK->SetCurrentLayer(sheet);
	MCObjectHandle label = gSDK->CreateCustomObject("Drawing Label", WorldPt(0.0, 0.0));
	if (label == nullptr)
	{
		probe.fail("CreateCustomObject(Drawing Label) returned nil");
		return;
	}
	probe.log("create: " + PrTexts(label));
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

	auto stamp = std::chrono::system_clock::now().time_since_epoch().count();
	std::filesystem::path root = std::filesystem::temp_directory_path() /
								 "VwSdkProbes-export-pdf-pio-reset" / std::to_string(stamp);
	std::error_code made;
	std::filesystem::create_directories(root, made);

	struct PrCase
	{
		const char* label;
		bool updatesOff;
		bool removed;
		bool rename;
	};
	const std::vector<PrCase> cases = {
		{"D: updates off, plain", true, false, true},
		{"D2: updates off, plain (same name again)", true, false, false},
		{"A: updates on, plain", false, false, true},
		{"B: updates on, own event removed", false, true, true},
	};
	int index = 0;
	for (const PrCase& c : cases)
	{
		++index;
		std::string head = std::string("case ") + c.label + ": ";
		if (c.rename)
		{
			sheetName = "PR-" + std::to_string(index);
			GSError renamed = gSDK->SetObjectName(sheet, TXString(sheetName.c_str()));
			head += "rename sheet to " + sheetName + " = " + std::to_string(renamed) + " ";
		}
		probe.log(head + PrTexts(label));
		probe.log("  SetOptions=" + std::to_string(pdf->SetOptions(c.updatesOff ? off : on)));
		if (c.removed)
		{
			gSDK->SetUndoMethod(kUndoSwapObjects);
			gSDK->NameUndoEvent("VwSdkProbes export");
		}
		PrExport(probe, pdf, sheetName,
				 (root / ("case-" + std::to_string(index) + ".pdf")).string());
		probe.log("  after export: " + PrTexts(label));
		if (c.removed)
		{
			probe.log("  EndAndRemoveUndoEvent=" + PrYesNo(gSDK->EndAndRemoveUndoEvent()) + " " +
					  PrTexts(label));
		}
		probe.log("  building=" + PrYesNo(gSDK->IsCurrentlyBuildingAnUndoEvent()));
	}
	probe.log("end: SetOptions(saved)=" + std::to_string(pdf->SetOptions(saved)));
}
