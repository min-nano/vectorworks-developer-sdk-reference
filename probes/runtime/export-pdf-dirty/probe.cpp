//
//	probes/runtime/export-pdf-dirty/probe.cpp
//
//	[issue #362] 自分の undo イベントで囲んで EndAndRemoveUndoEvent で捨てる PDF の書き出しの
//	後に図面が「保存が必要」になる（#352）のは、どの呼び出しのせいかを切り分ける。
//	SDK にこの状態を読む口は無いので、1 回に 1 つだけ呼び、走らせた後に人（または操作する AI）が
//	Ctrl+S を押して、図面のファイルが書き換わったか（更新時刻）で見る。書き換わらなければ
//	「保存する変更はありません」と出る。Ctrl+S で保存されるので、次の段はきれいな状態から始まる。
//
//	走らせ方:
//	  1 回目（ブリッジ・新規の空図面）: シートレイヤを 1 枚作り、四角を 1 つ置く → ブリッジが保存。
//	  2 回目以降（メニュー「SDK 実機プローブ…」から。ブリッジは走らせた後に保存してしまう）:
//	    一時フォルダのファイルで覚えた段を 1 つだけ行う。
//	      1: 何もしない（メニューから走らせること自体の対照）
//	      2: GetOptions → SetOptions（同じ値）→ SetOptions（元の値）
//	      3: SetUndoMethod(kUndoSwapObjects) → NameUndoEvent → EndAndRemoveUndoEvent（書き出さない）
//	      4: OpenPDFDocument → ClosePDFDocument（頁を書かない）
//	      5: Open → ExportPDFPages(シート) → Close（囲まない。設定は触らない）
//	      6: 5 を更新の 3 つを偽にして
//	      7: 5 を自分のイベント（kUndoSwapObjects）で囲み EndAndRemoveUndoEvent で捨てる
//	      8: 7 を更新の 3 つを偽にして
//
//	【例外】「undo イベントを開いて捨てること」そのものが問いなので、段 3・7・8 は自分で
//	undo イベントを開いて捨てる（probes/runtime/README.md「図面を壊す前提で書く」）。
//

#include "Probe.h"

#include "Interfaces/VectorWorks/Filing/IExportPDF.h"

#include <filesystem>
#include <fstream>
#include <string>

using namespace VectorWorks::Filing;

namespace
{
	const char* const kDtSheetName = "VwSdkProbes DT sheet";
	const int kDtLastStep = 8;

	std::string DtYesNo(bool value)
	{
		return value ? "yes" : "no";
	}

	MCObjectHandle DtFindLayer(const std::string& name)
	{
		for (MCObjectHandle h = gSDK->FirstMemberObj(gSDK->GetDrawingHeader()); h != nullptr;
			 h = gSDK->NextObject(h))
		{
			if (gSDK->GetObjectTypeN(h) != kLayerNode)
			{
				continue;
			}
			TXString layerName;
			gSDK->GetObjectName(h, layerName);
			if (std::string(static_cast<const char*>(layerName)) == name)
			{
				return h;
			}
		}
		return nullptr;
	}

	std::filesystem::path DtStatePath()
	{
		return std::filesystem::temp_directory_path() / "VwSdkProbes-export-pdf-dirty.state";
	}

	int DtReadState()
	{
		std::ifstream in(DtStatePath());
		int state = 0;
		if (in >> state)
		{
			return state;
		}
		return 0;
	}

	void DtWriteState(int state)
	{
		std::ofstream out(DtStatePath(), std::ios::trunc);
		out << state;
	}

	std::string DtPdfPath(int step)
	{
		std::filesystem::path root =
			std::filesystem::temp_directory_path() / "VwSdkProbes-export-pdf-dirty";
		std::error_code made;
		std::filesystem::create_directories(root, made);
		return (root / ("step-" + std::to_string(step) + ".pdf")).string();
	}

	// DtExport は Open → (pages なら ExportPDFPages) → Close を 1 回する。
	void DtExport(vwprobe::Report& probe, IExportPDFPtr& pdf, int step, bool pages)
	{
		IFileIdentifierPtr file(IID_FileIdentifier);
		std::string path = DtPdfPath(step);
		if (!file || file->Set(TXString(path.c_str())) != kVCOMError_NoError)
		{
			probe.fail("IFileIdentifier::Set failed: " + path);
			return;
		}
		VCOMError opened = pdf->OpenPDFDocument(file);
		std::string text = "  OpenPDFDocument=" + std::to_string(opened);
		if (opened == kVCOMError_NoError)
		{
			if (pages)
			{
				auto page = pdf->ExportPDFPages(TXString(kDtSheetName));
				text += " ExportPDFPages=" + std::to_string(page);
			}
			text += " ClosePDFDocument=" + std::to_string(pdf->ClosePDFDocument());
		}
		std::error_code ec;
		auto size = std::filesystem::file_size(path, ec);
		probe.log(text + " size=" + (ec ? std::string("(none)") : std::to_string(size)) +
				  " building=" + DtYesNo(gSDK->IsCurrentlyBuildingAnUndoEvent()));
	}

	void DtSetup(vwprobe::Report& probe)
	{
		MCObjectHandle current = gSDK->GetCurrentLayer();
		MCObjectHandle sheet = gSDK->CreateLayer(kDtSheetName, kLayerSheet);
		if (sheet == nullptr)
		{
			probe.fail("CreateLayer(sheet) returned nil");
			return;
		}
		gSDK->SetCurrentLayer(sheet);
		WorldRect box(WorldPt(0.0, 50.0), WorldPt(100.0, 0.0));
		MCObjectHandle rect = gSDK->CreateRectangle(box);
		gSDK->SetCurrentLayer(current);
		if (gSDK->IsCurrentlyBuildingAnUndoEvent())
		{
			probe.log("setup: EndUndoEvent=" + DtYesNo(gSDK->EndUndoEvent()));
		}
		std::error_code removed;
		std::filesystem::remove(DtStatePath(), removed);
		DtWriteState(1);
		probe.log("setup: sheet=yes rect=" + DtYesNo(rect != nullptr));
		probe.log("NEXT: let the bridge save, then run step 1 from the MENU");
	}
} // namespace

VW_PROBE("export-pdf-dirty", "PDF 書き出しで保存が必要になる呼び出し", "2 回目からメニュー")
{
	if (DtFindLayer(kDtSheetName) == nullptr)
	{
		probe.log("step 0 (setup)");
		DtSetup(probe);
		return;
	}
	int step = DtReadState();
	if (step < 1 || step > kDtLastStep)
	{
		probe.log("all steps done (state=" + std::to_string(step) + ")");
		return;
	}
	std::string building = DtYesNo(gSDK->IsCurrentlyBuildingAnUndoEvent());
	probe.log("step " + std::to_string(step) + ": building=" + building);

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

	switch (step)
	{
	case 1:
		probe.log("  control: nothing");
		break;
	case 2:
		probe.log("  SetOptions(same)=" + std::to_string(pdf->SetOptions(saved)) +
				  " SetOptions(saved)=" + std::to_string(pdf->SetOptions(saved)));
		break;
	case 3:
		gSDK->SetUndoMethod(kUndoSwapObjects);
		gSDK->NameUndoEvent("VwSdkProbes dirty");
		probe.log("  opened: building=" + DtYesNo(gSDK->IsCurrentlyBuildingAnUndoEvent()) +
				  " EndAndRemoveUndoEvent=" + DtYesNo(gSDK->EndAndRemoveUndoEvent()));
		break;
	case 4:
		DtExport(probe, pdf, step, false);
		break;
	case 5:
	case 6:
	{
		// 5 は設定を触らない（fOpenInViewer だけは偽にしないとビューアが開く）。
		SExportPDFOptions use = saved;
		use.fOpenInViewer = false;
		if (step == 6)
		{
			use = off;
		}
		probe.log("  SetOptions=" + std::to_string(pdf->SetOptions(use)));
		DtExport(probe, pdf, step, true);
		probe.log("  SetOptions(saved)=" + std::to_string(pdf->SetOptions(saved)));
		break;
	}
	case 7:
	case 8:
		probe.log("  SetOptions=" + std::to_string(pdf->SetOptions(step == 7 ? on : off)));
		gSDK->SetUndoMethod(kUndoSwapObjects);
		gSDK->NameUndoEvent("VwSdkProbes dirty");
		DtExport(probe, pdf, step, true);
		probe.log("  EndAndRemoveUndoEvent=" + DtYesNo(gSDK->EndAndRemoveUndoEvent()) +
				  " building=" + DtYesNo(gSDK->IsCurrentlyBuildingAnUndoEvent()));
		probe.log("  SetOptions(saved)=" + std::to_string(pdf->SetOptions(saved)));
		break;
	default:
		break;
	}
	DtWriteState(step + 1);
	probe.log("CHECK: press Ctrl+S now; the file is rewritten only if the drawing needs saving");
}
