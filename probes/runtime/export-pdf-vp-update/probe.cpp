//
//	probes/runtime/export-pdf-vp-update/probe.cpp
//
//	[issue #352] IExportPDF の書き出しが古い（更新の要る）ビューポートを更新して図面を変えるか、
//	その変更が取り消しの履歴の段になるか、書き出しを自分の undo イベントで囲んで
//	EndAndRemoveUndoEvent で捨てると変更がどうなるか、fUpdateViewports などを偽にすると避け
//	られるかを実測する。
//
//	【例外】「取り消しで何が戻るか」そのものが問いなので、目印の undo イベントを自分で開いて閉じ、
//	DoMenuName("Undo", 0) で取り消す（probes/runtime/README.md「図面を壊す前提で書く」）。
//	新規の空図面で走らせる。
//
//	3 回に分けて走らせる（ビューポートの更新は UpdateViewport から戻った後も続くため。
//	Findings「Viewports」の #215）。
//	  1 回目: デザインレイヤに箱を置き、シートに隠線消去のビューポートを作って更新する。
//	          シートにはワークシートの図も置く（デザインレイヤの図形を数える式・自動の再計算は
//	          切る）。目印を足すと値が古くなり、再計算されたときだけ増える。
//	          ステータスバーの「更新」が消えるまで待ってから 2 回目を走らせる。
//	  2 回目: 場合ごとに、デザインレイヤへ目印の箱を足す undo イベントを積み（ビューポートが
//	          古くなる）、シートを書き出し、目印が消えるまで取り消しを実行する。各時点で
//	          ビューポートのキャッシュ群（kViewportGroupCache）の件数と外接を記録する。目印の箱は
//	          場合ごとに右へずらして置くので、外接の右端でどの目印まで描かれているかが分かる。
//	  3 回目: VW へ戻った後のキャッシュ群と IsDirty を読むだけ。
//	  4〜7 回目: 書き出しで図面が「保存が必要」になるかを見る（SDK に読む口が無いので、
//	          ウインドウの編集済みの印を目で見る）。ブリッジは走らせた後に図面を保存するので、
//	          保存してほしくない回（5・7）はメニューから走らせる。
//	          4（ブリッジ）: 目印を 1 つ足してビューポートを古くする → ブリッジが保存。
//	          5（メニュー）: 更新の設定を真にし、自分のイベントで囲んで捨てる書き出し → 印を見る。
//	          6（ブリッジ）: 読む → ブリッジが保存。
//	          7（メニュー）: 5 と同じ書き出し（ビューポートは新しい）→ 印を見る。
//	          どの回かは一時フォルダのファイルで覚える（図面を変えないため）。
//	IsDirty は undo イベントが閉じると yes に戻る（#245）ので、更新されたかの判定には使わない。
//

#include "Probe.h"

#include "Interfaces/VectorWorks/Filing/IExportPDF.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <vector>

using namespace VectorWorks::Filing;

namespace
{
	const char* const kVuDesignName = "VwSdkProbes VU design";
	const char* const kVuSheetName = "VwSdkProbes VU sheet";
	const char* const kVuDoneName = "VwSdkProbes VU done";
	const char* const kVuViewportName = "VwSdkProbes VU vp";
	const char* const kVuMarkerName = "VwSdkProbes VU marker";
	const char* const kVuWorksheetName = "VwSdkProbes VU ws";
	// デザインレイヤの図形を数える式。自動の再計算を切るので、再計算されたときだけ値が変わる。
	const char* const kVuWorksheetFormula = "=COUNT((L='VwSdkProbes VU design'))";
	// 目印を取り消すまでに実行する取り消しの上限。
	const int kVuMaxUndo = 6;
	// 箱の 1 辺（mm）と、目印を置く間隔。
	const double kVuBoxSize = 1000.0;
	const double kVuMarkerStep = 3000.0;

	std::string VuYesNo(bool value)
	{
		return value ? "yes" : "no";
	}

	std::string VuName(MCObjectHandle h)
	{
		if (h == nullptr)
		{
			return "(nil)";
		}
		TXString name;
		gSDK->GetObjectName(h, name);
		return static_cast<const char*>(name);
	}

	MCObjectHandle VuFindLayer(const std::string& name)
	{
		for (MCObjectHandle h = gSDK->FirstMemberObj(gSDK->GetDrawingHeader()); h != nullptr;
			 h = gSDK->NextObject(h))
		{
			if (gSDK->GetObjectTypeN(h) == kLayerNode && VuName(h) == name)
			{
				return h;
			}
		}
		return nullptr;
	}

	// VuCount は群の中の図形を入れ子まで数える。
	int VuCount(MCObjectHandle group)
	{
		int count = 0;
		for (MCObjectHandle h = gSDK->FirstMemberObj(group); h != nullptr; h = gSDK->NextObject(h))
		{
			++count;
			if (gSDK->FirstMemberObj(h) != nullptr)
			{
				count += VuCount(h);
			}
		}
		return count;
	}

	std::string VuNumber(double value)
	{
		return std::to_string(static_cast<long long>(value));
	}

	// VuCache はビューポートのキャッシュ群の件数と外接を返す。
	std::string VuCache(MCObjectHandle vp)
	{
		if (vp == nullptr)
		{
			return "cache=(no viewport)";
		}
		MCObjectHandle cache = gSDK->GetViewportGroup(vp, kViewportGroupCache);
		if (cache == nullptr)
		{
			return "cache=(nil)";
		}
		WorldRect bounds;
		Boolean read = gSDK->GetObjectBounds(cache, bounds);
		std::string text = "cache.n=" + std::to_string(VuCount(cache));
		if (!read || bounds.IsEmpty())
		{
			return text + " cache.bounds=(empty)";
		}
		return text + " cache.bounds=(L" + VuNumber(bounds.Left()) + " T" + VuNumber(bounds.Top()) +
			   " R" + VuNumber(bounds.Right()) + " B" + VuNumber(bounds.Bottom()) + ")";
	}

	ViewPt VuCell()
	{
		ViewPt cell;
		cell.y = 1;
		cell.x = 1;
		return cell;
	}

	// VuWorksheet はワークシートのセル (1,1) の値を返す（自動の再計算は切ってある）。
	std::string VuWorksheet()
	{
		MCObjectHandle ws = gSDK->GetNamedObject(kVuWorksheetName);
		if (ws == nullptr)
		{
			return "ws=(nil)";
		}
		double value = -1.0;
		gSDK->GetWorksheetCellValue(ws, VuCell(), value);
		return "ws=" + VuNumber(value) +
			   " ws.auto=" + VuYesNo(gSDK->GetWorksheetAutoRecalcState(ws));
	}

	std::string VuState(MCObjectHandle vp)
	{
		std::string dirty = "(nil)";
		if (vp != nullptr)
		{
			dirty = VuYesNo(VWFC::VWObjects::VWViewportObj(vp).IsDirty());
		}
		return VuCache(vp) + " dirty=" + dirty + " " + VuWorksheet() +
			   " current=" + VuName(gSDK->GetCurrentLayer()) +
			   " building=" + VuYesNo(gSDK->IsCurrentlyBuildingAnUndoEvent());
	}

	MCObjectHandle VuMakeBox(double x, double y)
	{
		VWFC::Math::VWPolygon2D base;
		base.AddVertex(x, y);
		base.AddVertex(x + kVuBoxSize, y);
		base.AddVertex(x + kVuBoxSize, y + kVuBoxSize);
		base.AddVertex(x, y + kVuBoxSize);
		base.SetClosed(true);
		VWFC::VWObjects::VWExtrudeObj extrude(base, kVuBoxSize);
		return extrude;
	}

	void VuCloseOpenEvent(vwprobe::Report& probe, const char* where)
	{
		if (gSDK->IsCurrentlyBuildingAnUndoEvent())
		{
			probe.log(std::string(where) + ": EndUndoEvent=" + VuYesNo(gSDK->EndUndoEvent()));
		}
	}

	// VuPlaceMarker はデザインレイヤに目印の箱を count 個（縦に並べる）足す undo イベントを積む
	// （取り消すと消える）。名前を付けるのは 1 個目だけ。個数を場合ごとに変えるのは、ワークシートの
	// 値（デザインレイヤの図形の数）が再計算されたかを場合ごとに見分けるため。
	bool VuPlaceMarker(vwprobe::Report& probe, MCObjectHandle vp, double x, int count)
	{
		VuCloseOpenEvent(probe, "  marker: closing an open event before the marker");
		gSDK->SetUndoMethod(kUndoSwapObjects);
		gSDK->NameUndoEvent("VwSdkProbes marker");
		GSError named = -1;
		Boolean added = true;
		for (int i = 0; i < count; ++i)
		{
			MCObjectHandle box = VuMakeBox(x, kVuBoxSize * 1.5 * i);
			if (box == nullptr)
			{
				gSDK->EndUndoEvent();
				probe.fail("marker: VWExtrudeObj returned nil");
				return false;
			}
			if (i == 0)
			{
				named = gSDK->SetObjectName(box, kVuMarkerName);
			}
			added = gSDK->AddAfterSwapObject(box) && added;
		}
		Boolean ended = gSDK->EndUndoEvent();
		probe.log("  marker x" + std::to_string(count) + " at x=" + VuNumber(x) +
				  ": SetObjectName=" + std::to_string(named) + " AddAfterSwapObject=" +
				  VuYesNo(added) + " EndUndoEvent=" + VuYesNo(ended) + " " + VuState(vp));
		return true;
	}

	// VuCountUndo は目印が消えるまで取り消しを実行し、目印より後に積まれた段の数を返す。
	// 上限までに消えなければ -1。
	int VuCountUndo(vwprobe::Report& probe, MCObjectHandle vp)
	{
		for (int i = 1; i <= kVuMaxUndo; ++i)
		{
			short result = gSDK->DoMenuName("Undo", 0);
			bool exists = gSDK->GetNamedObject(kVuMarkerName) != nullptr;
			probe.log("  undo " + std::to_string(i) + ": DoMenuName=" + std::to_string(result) +
					  " marker=" + VuYesNo(exists) + " " + VuState(vp));
			if (!exists)
			{
				return i - 1;
			}
		}
		return -1;
	}

	void VuExport(vwprobe::Report& probe, IExportPDFPtr& pdf, MCObjectHandle vp,
				  const std::string& path)
	{
		IFileIdentifierPtr file(IID_FileIdentifier);
		if (!file || file->Set(TXString(path.c_str())) != kVCOMError_NoError)
		{
			probe.fail("export: IFileIdentifier::Set failed: " + path);
			return;
		}
		VCOMError opened = pdf->OpenPDFDocument(file);
		probe.log("  export: OpenPDFDocument=" + std::to_string(opened) + " " + VuState(vp));
		if (opened != kVCOMError_NoError)
		{
			return;
		}
		auto page = pdf->ExportPDFPages(TXString(kVuSheetName));
		probe.log("  export: ExportPDFPages=" + std::to_string(page) + " " + VuState(vp));
		VCOMError closed = pdf->ClosePDFDocument();
		probe.log("  export: ClosePDFDocument=" + std::to_string(closed) + " " + VuState(vp));
	}

	void VuSetup(vwprobe::Report& probe)
	{
		MCObjectHandle design = gSDK->CreateLayer(kVuDesignName, kLayerDesign);
		if (design == nullptr)
		{
			probe.fail("setup: CreateLayer(design) returned nil");
			return;
		}
		gSDK->SetCurrentLayer(design);
		MCObjectHandle base = VuMakeBox(0.0, 0.0);
		probe.log("setup: base box=" + VuYesNo(base != nullptr));
		MCObjectHandle sheet = gSDK->CreateLayer(kVuSheetName, kLayerSheet);
		if (sheet == nullptr)
		{
			probe.fail("setup: CreateLayer(sheet) returned nil");
			return;
		}
		MCObjectHandle vp = gSDK->CreateViewport(sheet);
		if (vp == nullptr)
		{
			probe.fail("setup: CreateViewport returned nil");
			return;
		}
		gSDK->SetViewportLayerVisibility(vp, design, 0);
		TVariableBlock scale(static_cast<Real64>(100.0));
		gSDK->SetObjectVariable(vp, ovViewportScale, scale);
		gSDK->ForEachClass(
			true, [vp](MCObjectHandle cls)
			{ gSDK->SetViewportClassVisibility(vp, gSDK->GetObjectInternalIndex(cls), 0); });
		VWFC::VWObjects::VWViewportObj vpObj(vp);
		vpObj.SetRenderType(renderFinalHiddenLine);
		probe.log("setup: SetObjectName(vp)=" +
				  std::to_string(gSDK->SetObjectName(vp, kVuViewportName)));
		MCObjectHandle ws = gSDK->CreateWorksheet(kVuWorksheetName, 1, 1);
		if (ws == nullptr)
		{
			probe.fail("setup: CreateWorksheet returned nil");
			return;
		}
		gSDK->SetWorksheetCellFormula(ws, VuCell(), VuCell(), kVuWorksheetFormula);
		gSDK->SetWorksheetAutoRecalcState(ws, false);
		gSDK->RecalculateWorksheet(ws);
		TXString formula;
		gSDK->GetWorksheetCellFormula(ws, VuCell(), formula);
		gSDK->SetCurrentLayer(sheet);
		WorldPt corner(-150.0, -60.0);
		MCObjectHandle image = gSDK->CreateWorksheetImage(ws, corner);
		probe.log("setup: worksheet formula=" + std::string(static_cast<const char*>(formula)) +
				  " image=" + VuYesNo(image != nullptr) + " " + VuWorksheet());
		vpObj.SetDirty(true);
		gSDK->UpdateViewport(vp);
		probe.log("setup: after UpdateViewport " + VuState(vp));
		VuCloseOpenEvent(probe, "setup");
		gSDK->SetCurrentLayer(design);
		probe.log("setup: done " + VuState(vp));
		probe.log("NEXT: wait until the status bar stops showing the viewport update, "
				  "then run this probe again");
	}

	// 4 回目以降の段は図面を変えずに覚えるため、一時フォルダのファイルに書く
	// （レイヤを作ると、それ自体が図面の変更になり「保存が必要か」を測れない）。
	std::filesystem::path VuStatePath()
	{
		return std::filesystem::temp_directory_path() / "VwSdkProbes-export-pdf-vp-update.state";
	}

	int VuReadState()
	{
		std::ifstream in(VuStatePath());
		int state = 0;
		if (in >> state)
		{
			return state;
		}
		return 0;
	}

	void VuWriteState(int state)
	{
		std::ofstream out(VuStatePath(), std::ios::trunc);
		out << state;
	}

	// VuExportRemoved は更新の設定を真にし、自分のイベント（kUndoSwapObjects）で囲んで
	// EndAndRemoveUndoEvent で捨てる書き出しを 1 回する（CLI プラグインの export_pdf と同じ）。
	void VuExportRemoved(vwprobe::Report& probe, MCObjectHandle vp, const std::string& name)
	{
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
		probe.log("  SetOptions=" + std::to_string(pdf->SetOptions(on)));
		std::filesystem::path root =
			std::filesystem::temp_directory_path() / "VwSdkProbes-export-pdf-vp-update";
		std::error_code made;
		std::filesystem::create_directories(root, made);
		std::string path = (root / name).string();
		probe.log("  before: " + VuState(vp));
		gSDK->SetUndoMethod(kUndoSwapObjects);
		gSDK->NameUndoEvent("VwSdkProbes export");
		VuExport(probe, pdf, vp, path);
		probe.log("  EndAndRemoveUndoEvent=" + VuYesNo(gSDK->EndAndRemoveUndoEvent()) + " " +
				  VuState(vp) + " file=" + path);
		probe.log("  SetOptions(saved)=" + std::to_string(pdf->SetOptions(saved)));
	}

	// VuLaterPhase は 3 回目以降（「done」のレイヤがある図面）を受け持つ。
	void VuLaterPhase(vwprobe::Report& probe, MCObjectHandle vp)
	{
		int state = VuReadState();
		switch (state)
		{
		case 0:
			probe.log("phase 3 (read after returning to VW): " + VuState(vp));
			probe.log("NEXT: run again from the bridge (phase 4 makes the viewport out of date; "
					  "the bridge then saves the drawing)");
			break;
		case 1:
			probe.log("phase 4 (make the viewport out of date, then save): " + VuState(vp));
			VuPlaceMarker(probe, vp, kVuMarkerStep * 6, 1);
			probe.log("NEXT: let the bridge save, then run phase 5 from the MENU (no save after)");
			break;
		case 2:
			probe.log("phase 5 (export with the event removed, viewport out of date):");
			VuExportRemoved(probe, vp, "phase-5.pdf");
			probe.log("CHECK: does the document window show the edited mark now? "
					  "then run phase 6 from the bridge");
			break;
		case 3:
			probe.log("phase 6 (read, then the bridge saves): " + VuState(vp));
			probe.log("NEXT: run phase 7 from the MENU (no save after)");
			break;
		case 4:
			probe.log("phase 7 (export with the event removed, viewport up to date):");
			VuExportRemoved(probe, vp, "phase-7.pdf");
			probe.log("CHECK: does the document window show the edited mark now?");
			break;
		default:
			probe.log("phase 8+ (read only): " + VuState(vp));
			return;
		}
		VuWriteState(state + 1);
	}

	struct VuCase
	{
		const char* label;
		// 真なら書き出しの間 fUpdateViewports・fResetPluginObjects・fRecalculateWorksheets を偽に
		// する。
		bool updatesOff;
		// 書き出しを囲む手順（目印の後・取り消しの前に呼ぶ）。
		std::function<void(const std::function<void()>&)> around;
	};
} // namespace

VW_PROBE("export-pdf-vp-update", "PDF 書き出しと古いビューポート", "3 回に分けて走らせる")
{
	MCObjectHandle design = VuFindLayer(kVuDesignName);
	MCObjectHandle sheet = VuFindLayer(kVuSheetName);
	if (design == nullptr || sheet == nullptr)
	{
		probe.log("phase 1 (setup)");
		std::error_code removed;
		std::filesystem::remove(VuStatePath(), removed);
		VuSetup(probe);
		return;
	}
	MCObjectHandle vp = gSDK->GetNamedObject(kVuViewportName);
	if (VuFindLayer(kVuDoneName) != nullptr)
	{
		VuLaterPhase(probe, vp);
		return;
	}
	probe.log("phase 2 (cases): start " + VuState(vp));
	if (vp == nullptr)
	{
		probe.fail("viewport not found by name");
		return;
	}
	VuCloseOpenEvent(probe, "phase 2");
	gSDK->SetCurrentLayer(design);

	IExportPDFPtr pdf(IID_ExportPDF);
	SExportPDFOptions saved;
	if (!pdf || pdf->GetOptions(saved) != kVCOMError_NoError)
	{
		probe.fail("IExportPDF::GetOptions failed");
		return;
	}
	probe.log("user options: fUpdateViewports=" + VuYesNo(saved.fUpdateViewports) +
			  " fResetPluginObjects=" + VuYesNo(saved.fResetPluginObjects) +
			  " fRecalculateWorksheets=" + VuYesNo(saved.fRecalculateWorksheets));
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
								 "VwSdkProbes-export-pdf-vp-update" / std::to_string(stamp);
	std::error_code made;
	std::filesystem::create_directories(root, made);
	probe.log("output=" + root.string() + " create_directories=" + made.message());

	auto plain = [](const std::function<void()>& run) { run(); };
	auto ownRemoved = [&](const std::function<void()>& run)
	{
		gSDK->SetUndoMethod(kUndoSwapObjects);
		gSDK->NameUndoEvent("VwSdkProbes export");
		probe.log("  own event (kUndoSwapObjects) opened: " + VuState(vp));
		run();
		probe.log("  EndAndRemoveUndoEvent=" + VuYesNo(gSDK->EndAndRemoveUndoEvent()) + " " +
				  VuState(vp));
	};
	auto onlyViewChange = [&](const std::function<void()>& run)
	{
		gSDK->SetUndoMethod(kUndoOnlyViewChange);
		gSDK->NameUndoEvent("VwSdkProbes export");
		probe.log("  own event (kUndoOnlyViewChange) opened: " + VuState(vp));
		run();
		probe.log("  EndUndoEvent=" + VuYesNo(gSDK->EndUndoEvent()) + " " + VuState(vp));
	};
	std::vector<VuCase> cases = {
		{"A: updates on, plain", false, plain},
		{"B: updates on, own event removed", false, ownRemoved},
		{"C: updates on, kUndoOnlyViewChange ended", false, onlyViewChange},
		{"D: updates off, plain", true, plain},
		{"E: updates off, own event removed", true, ownRemoved},
	};

	int index = 0;
	for (const VuCase& c : cases)
	{
		++index;
		probe.log(std::string("case ") + c.label);
		gSDK->SetCurrentLayer(design);
		if (!VuPlaceMarker(probe, vp, kVuMarkerStep * index, index))
		{
			break;
		}
		probe.log("  SetOptions=" + std::to_string(pdf->SetOptions(c.updatesOff ? off : on)));
		std::string path = (root / ("case-" + std::to_string(index) + ".pdf")).string();
		c.around([&] { VuExport(probe, pdf, vp, path); });
		std::error_code sized;
		auto size = std::filesystem::file_size(path, sized);
		probe.log("  after export: " + VuState(vp) + " file=" + path +
				  " size=" + (sized ? sized.message() : std::to_string(size)));
		int steps = VuCountUndo(probe, vp);
		probe.log(std::string("result ") + c.label + ": steps=" +
				  (steps < 0 ? std::string("marker not reached") : std::to_string(steps)) + " " +
				  VuState(vp));
	}

	probe.log("end: SetOptions(saved)=" + std::to_string(pdf->SetOptions(saved)));
	MCObjectHandle done = gSDK->CreateLayer(kVuDoneName, kLayerDesign);
	VuCloseOpenEvent(probe, "end");
	gSDK->SetCurrentLayer(design);
	probe.log("end: done layer=" + VuYesNo(done != nullptr) + " " + VuState(vp));
	probe.log("NEXT: run this probe once more after returning to VW (phase 3)");
}
