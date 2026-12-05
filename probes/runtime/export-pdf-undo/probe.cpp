//
//	probes/runtime/export-pdf-undo/probe.cpp
//
//	[issue #348] IExportPDF の書き出しが取り消しの履歴に段を残すか、残すなら何個で、何を戻すかを
//	実測する。併せて、段を残さずに書き出す手段（環境設定 varUndoViewChanges を書き出す間だけ
//	偽にする・自分の undo イベントで囲んで捨てる・kUndoOnlyViewChange で囲む）を試す。
//
//	【例外】「取り消しで何が戻るか」そのものが問いなので、目印の undo イベントを自分で開いて閉じ、
//	DoMenuName("Undo", 0) で取り消す（probes/runtime/README.md「図面を壊す前提で書く」）。
//	新規の空図面で走らせる。
//
//	数え方: 各場合の直前に、名前を付けた軌跡を 1 つ作る目印のイベントを積む。書き出した後に
//	取り消しを 1 回ずつ実行し、目印の軌跡が消えるまでの回数から 1 を引いたものが、書き出し
//	（とその前後の手順）が積んだ段の数である。各回の後に現在のレイヤを記録する。
//

#include "Probe.h"

#include "Interfaces/VectorWorks/Filing/IExportPDF.h"

#include <chrono>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

using namespace VectorWorks::Filing;

namespace
{
	const char* const kEuMarkerName = "VwSdkProbes export-pdf-undo marker";
	// 目印を取り消すまでに実行する取り消しの上限（書き出す頁の数より十分に大きい）。
	const int kEuMaxUndo = 8;

	std::string EuName(MCObjectHandle h)
	{
		if (h == nullptr)
		{
			return "(nil)";
		}
		TXString name;
		gSDK->GetObjectName(h, name);
		return static_cast<const char*>(name);
	}

	std::string EuCurrentLayer()
	{
		return EuName(gSDK->GetCurrentLayer());
	}

	std::string EuYesNo(bool value)
	{
		return value ? "yes" : "no";
	}

	int EuLayerCount()
	{
		int count = 0;
		for (MCObjectHandle h = gSDK->FirstMemberObj(gSDK->GetDrawingHeader()); h != nullptr;
			 h = gSDK->NextObject(h))
		{
			if (gSDK->GetObjectTypeN(h) == kLayerNode)
			{
				++count;
			}
		}
		return count;
	}

	std::string EuState()
	{
		return "current=" + EuCurrentLayer() + " layers=" + std::to_string(EuLayerCount()) +
			   " building=" + EuYesNo(gSDK->IsCurrentlyBuildingAnUndoEvent());
	}

	bool EuReadUndoViewChanges(Boolean& value)
	{
		value = false;
		return gSDK->GetProgramVariable(varUndoViewChanges, &value);
	}

	std::string EuUndoViewChangesText()
	{
		Boolean value = false;
		if (!EuReadUndoViewChanges(value))
		{
			return "unreadable";
		}
		return value ? "true" : "false";
	}

	// EuPlaceMarker は名前を付けた軌跡を 1 つ作る undo イベントを積む（取り消すと軌跡が消える）。
	bool EuPlaceMarker(vwprobe::Report& probe)
	{
		if (gSDK->IsCurrentlyBuildingAnUndoEvent())
		{
			probe.log("  marker: closing an open event before the marker: EndUndoEvent=" +
					  EuYesNo(gSDK->EndUndoEvent()));
		}
		gSDK->SetUndoMethod(kUndoSwapObjects);
		gSDK->NameUndoEvent("VwSdkProbes marker");
		MCObjectHandle locus = gSDK->CreateLocus(WorldPt(0, 0));
		if (locus == nullptr)
		{
			gSDK->EndUndoEvent();
			probe.fail("marker: CreateLocus returned nil");
			return false;
		}
		GSError named = gSDK->SetObjectName(locus, kEuMarkerName);
		Boolean added = gSDK->AddAfterSwapObject(locus);
		Boolean ended = gSDK->EndUndoEvent();
		probe.log("  marker: SetObjectName=" + std::to_string(named) +
				  " AddAfterSwapObject=" + EuYesNo(added) + " EndUndoEvent=" + EuYesNo(ended) +
				  " exists=" + EuYesNo(gSDK->GetNamedObject(kEuMarkerName) != nullptr) + " " +
				  EuState());
		return true;
	}

	// EuCountUndo は目印が消えるまで取り消しを実行し、目印より後に積まれた段の数を返す。
	// 上限までに消えなければ -1。
	int EuCountUndo(vwprobe::Report& probe)
	{
		for (int i = 1; i <= kEuMaxUndo; ++i)
		{
			short result = gSDK->DoMenuName("Undo", 0);
			bool exists = gSDK->GetNamedObject(kEuMarkerName) != nullptr;
			probe.log("  undo " + std::to_string(i) + ": DoMenuName=" + std::to_string(result) +
					  " marker=" + EuYesNo(exists) + " " + EuState());
			if (!exists)
			{
				return i - 1;
			}
		}
		return -1;
	}

	// EuExport は sheets を 1 つの PDF に書き出す（sheets が空なら開いて閉じるだけ）。
	void EuExport(vwprobe::Report& probe, IExportPDFPtr& pdf, const std::string& path,
				  const std::vector<std::string>& sheets)
	{
		IFileIdentifierPtr file(IID_FileIdentifier);
		if (!file || file->Set(TXString(path.c_str())) != kVCOMError_NoError)
		{
			probe.fail("export: IFileIdentifier::Set failed: " + path);
			return;
		}
		VCOMError opened = pdf->OpenPDFDocument(file);
		probe.log("  export: OpenPDFDocument=" + std::to_string(opened) + " " + EuState());
		if (opened != kVCOMError_NoError)
		{
			return;
		}
		for (const std::string& sheet : sheets)
		{
			auto page = pdf->ExportPDFPages(TXString(sheet.c_str()));
			probe.log("  export: ExportPDFPages(" + sheet + ")=" + std::to_string(page) + " " +
					  EuState());
		}
		VCOMError closed = pdf->ClosePDFDocument();
		probe.log("  export: ClosePDFDocument=" + std::to_string(closed) + " " + EuState());
	}

	struct EuCase
	{
		const char* label;
		// 目印の前に現在にするレイヤ（現在のレイヤの差で段が変わるかを見る）。
		MCObjectHandle current;
		std::vector<std::string> sheets;
		// 書き出しを囲む手順（目印の後・取り消しの前に呼ぶ）。
		std::function<void(const std::function<void()>&)> around;
		// 真なら、目印を積んだ直後に 1 回取り消してから書き出し、書き出しの後に「やり直し」を
		// 1 回実行して目印が戻るか（書き出しがやり直しの履歴を消すか）を見る。
		bool redo = false;
	};
} // namespace

VW_PROBE("export-pdf-undo", "PDF 書き出しが積む取り消しの段", "書き出して取り消しを数える")
{
	MCObjectHandle design = gSDK->GetCurrentLayer();
	probe.log("start: " + EuState() + " varUndoViewChanges=" + EuUndoViewChangesText());
	if (design == nullptr)
	{
		probe.fail("no current layer (run on a new empty drawing)");
		return;
	}

	// シートレイヤを 3 枚作る（undo イベントの外。作った後に開いていれば閉じる）。
	std::vector<MCObjectHandle> sheets;
	for (const char* name : {"VwSdkProbes S1", "VwSdkProbes S2", "VwSdkProbes S3"})
	{
		MCObjectHandle layer = gSDK->CreateLayer(name, kLayerSheet);
		if (layer == nullptr)
		{
			probe.fail(std::string("CreateLayer returned nil: ") + name);
			return;
		}
		sheets.push_back(layer);
	}
	if (gSDK->IsCurrentlyBuildingAnUndoEvent())
	{
		probe.log("setup: EndUndoEvent=" + EuYesNo(gSDK->EndUndoEvent()));
	}
	gSDK->SetCurrentLayer(design);
	probe.log("setup: " + EuState());

	IExportPDFPtr pdf(IID_ExportPDF);
	SExportPDFOptions saved;
	if (!pdf || pdf->GetOptions(saved) != kVCOMError_NoError)
	{
		probe.fail("IExportPDF::GetOptions failed");
		return;
	}
	SExportPDFOptions options = saved;
	options.fOpenInViewer = false;
	options.fExportRangeKind = SExportPDFOptions::eWholeAreaAsOnePage;
	probe.log("setup: SetOptions=" + std::to_string(pdf->SetOptions(options)));

	auto stamp = std::chrono::system_clock::now().time_since_epoch().count();
	std::filesystem::path root = std::filesystem::temp_directory_path() /
								 "VwSdkProbes-export-pdf-undo" / std::to_string(stamp);
	std::error_code made;
	std::filesystem::create_directories(root, made);
	probe.log("setup: output=" + root.string() + " create_directories=" + made.message());

	Boolean originalViewChanges = false;
	bool viewChangesReadable = EuReadUndoViewChanges(originalViewChanges);

	auto plain = [](const std::function<void()>& run) { run(); };
	auto ownRemoved = [&](const std::function<void()>& run)
	{
		gSDK->SetUndoMethod(kUndoSwapObjects);
		gSDK->NameUndoEvent("VwSdkProbes export");
		probe.log("  own event opened: " + EuState());
		run();
		probe.log("  EndAndRemoveUndoEvent=" + EuYesNo(gSDK->EndAndRemoveUndoEvent()) + " " +
				  EuState());
	};
	std::vector<EuCase> cases = {
		{"A: design current, [S3,S1]", design, {"VwSdkProbes S3", "VwSdkProbes S1"}, plain},
		{"B: design current, [S2,S2]", design, {"VwSdkProbes S2", "VwSdkProbes S2"}, plain},
		{"C: design current, open and close only", design, {}, plain},
		{"D: S1 current, [S1]", sheets[0], {"VwSdkProbes S1"}, plain},
		{"E: varUndoViewChanges=false while exporting, [S3,S1]",
		 design,
		 {"VwSdkProbes S3", "VwSdkProbes S1"},
		 [&](const std::function<void()>& run)
		 {
			 if (!viewChangesReadable)
			 {
				 probe.log("  varUndoViewChanges is unreadable; exporting without changing it");
				 run();
				 return;
			 }
			 Boolean off = false;
			 Boolean set = gSDK->SetProgramVariable(varUndoViewChanges, &off);
			 probe.log("  SetProgramVariable(varUndoViewChanges, false)=" + EuYesNo(set) +
					   " read back=" + EuUndoViewChangesText());
			 run();
			 Boolean restored = gSDK->SetProgramVariable(varUndoViewChanges, &originalViewChanges);
			 probe.log("  SetProgramVariable(varUndoViewChanges, original)=" + EuYesNo(restored) +
					   " read back=" + EuUndoViewChangesText());
		 }},
		{"F: own event (kUndoSwapObjects) removed with EndAndRemoveUndoEvent, [S3,S1]",
		 design,
		 {"VwSdkProbes S3", "VwSdkProbes S1"},
		 ownRemoved},
		{"G: own event (kUndoOnlyViewChange) ended with EndUndoEvent, [S3,S1]",
		 design,
		 {"VwSdkProbes S3", "VwSdkProbes S1"},
		 [&](const std::function<void()>& run)
		 {
			 gSDK->SetUndoMethod(kUndoOnlyViewChange);
			 gSDK->NameUndoEvent("VwSdkProbes export");
			 probe.log("  own event opened: " + EuState());
			 run();
			 probe.log("  EndUndoEvent=" + EuYesNo(gSDK->EndUndoEvent()) + " " + EuState());
		 }},
		{"H: S3 current, [S3,S1]", sheets[2], {"VwSdkProbes S3", "VwSdkProbes S1"}, plain},
		{"I: fUpdateViewports flipped, [S3,S1]",
		 design,
		 {"VwSdkProbes S3", "VwSdkProbes S1"},
		 [&](const std::function<void()>& run)
		 {
			 SExportPDFOptions flipped = options;
			 flipped.fUpdateViewports = !options.fUpdateViewports;
			 probe.log("  fUpdateViewports " + EuYesNo(options.fUpdateViewports) + " -> " +
					   EuYesNo(flipped.fUpdateViewports) +
					   " SetOptions=" + std::to_string(pdf->SetOptions(flipped)));
			 run();
			 probe.log("  SetOptions(back)=" + std::to_string(pdf->SetOptions(options)));
		 }},
		{"R0: redo with nothing in between (control)",
		 design,
		 {},
		 [&](const std::function<void()>&) { probe.log("  (no export)"); },
		 true},
		{"R3: redo after own event removed without exporting",
		 design,
		 {},
		 [&](const std::function<void()>&)
		 {
			 gSDK->SetUndoMethod(kUndoSwapObjects);
			 gSDK->NameUndoEvent("VwSdkProbes export");
			 probe.log("  own event opened: " + EuState());
			 probe.log("  EndAndRemoveUndoEvent=" + EuYesNo(gSDK->EndAndRemoveUndoEvent()) + " " +
					   EuState());
		 },
		 true},
		{"R1: redo after plain export, [S3,S1]",
		 design,
		 {"VwSdkProbes S3", "VwSdkProbes S1"},
		 plain,
		 true},
		{"R2: redo after own event removed, [S3,S1]",
		 design,
		 {"VwSdkProbes S3", "VwSdkProbes S1"},
		 ownRemoved,
		 true},
	};

	int index = 0;
	for (const EuCase& c : cases)
	{
		++index;
		probe.log(std::string("case ") + c.label);
		gSDK->SetCurrentLayer(c.current);
		if (!EuPlaceMarker(probe))
		{
			break;
		}
		if (c.redo)
		{
			short undone = gSDK->DoMenuName("Undo", 0);
			probe.log("  undo marker before export: DoMenuName=" + std::to_string(undone) +
					  " marker=" + EuYesNo(gSDK->GetNamedObject(kEuMarkerName) != nullptr) + " " +
					  EuState());
		}
		std::string path = (root / ("case-" + std::to_string(index) + ".pdf")).string();
		c.around([&] { EuExport(probe, pdf, path, c.sheets); });
		if (c.redo)
		{
			probe.log("  after export: " + EuState());
			short redone = gSDK->DoMenuName("Redo", 0);
			bool back = gSDK->GetNamedObject(kEuMarkerName) != nullptr;
			probe.log("  redo: DoMenuName=" + std::to_string(redone) + " marker=" + EuYesNo(back) +
					  " " + EuState());
			probe.log(std::string("result ") + c.label + ": redo_restored_marker=" + EuYesNo(back));
			if (back)
			{
				int steps = EuCountUndo(probe);
				probe.log("  cleanup: undo until marker gone: steps=" + std::to_string(steps));
			}
			continue;
		}
		probe.log("  after export: " + EuState() + " varUndoViewChanges=" +
				  EuUndoViewChangesText() + " file=" + EuYesNo(std::filesystem::exists(path)));
		int steps = EuCountUndo(probe);
		probe.log(std::string("result ") + c.label + ": steps=" +
				  (steps < 0 ? std::string("marker not reached") : std::to_string(steps)));
	}

	probe.log("end: SetOptions(saved)=" + std::to_string(pdf->SetOptions(saved)) +
			  " varUndoViewChanges=" + EuUndoViewChangesText() + " " + EuState());
}
