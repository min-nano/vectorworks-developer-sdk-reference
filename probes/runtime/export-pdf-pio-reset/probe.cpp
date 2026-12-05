//
//	probes/runtime/export-pdf-pio-reset/probe.cpp
//
//	[issue #352] IExportPDF の書き出し（fResetPluginObjects）がプラグインオブジェクトを
//	リセットして図面を変えるかを実測する。
//
//	既定のプラグインオブジェクトを名前（ユニバーサル名）で幾つか作ってシートレイヤに置き、
//	それぞれの kObjXPropResetBeforeExport（MiniCadHookIntf.h:320。値 23）を読む。
//	リセットされたかは、プラグインオブジェクトの中身（FirstMemberObj）のハンドルが
//	変わったかで見る（作り直されれば変わる。ResetObject で変わるかを先に確かめる）。
//	書き出しは 3 通り: 更新の設定を真・囲まない（A）／偽（D）／真・自分のイベントで囲んで
//	EndAndRemoveUndoEvent（B）。新規の空図面で 1 回走らせる。
//

#include "Probe.h"

#include "Interfaces/VectorWorks/Filing/IExportPDF.h"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

using namespace VectorWorks::Filing;

namespace
{
	const char* const kPrSheetName = "VwSdkProbes PR sheet";
	// kObjXPropResetBeforeExport（MiniCadHookIntf.h:320）。
	const Sint32 kPrResetBeforeExport = 23;

	std::string PrYesNo(bool value)
	{
		return value ? "yes" : "no";
	}

	std::string PrPointer(MCObjectHandle h)
	{
		return std::to_string(reinterpret_cast<std::uintptr_t>(h));
	}

	int PrCount(MCObjectHandle group)
	{
		int count = 0;
		for (MCObjectHandle h = gSDK->FirstMemberObj(group); h != nullptr; h = gSDK->NextObject(h))
		{
			++count;
		}
		return count;
	}

	struct PrObject
	{
		std::string name;
		MCObjectHandle handle;
		MCObjectHandle member;
	};

	std::string PrDescribe(const PrObject& o)
	{
		MCObjectHandle member = gSDK->FirstMemberObj(o.handle);
		return o.name + ": member=" + PrPointer(member) +
			   " changed=" + PrYesNo(member != o.member) +
			   " n=" + std::to_string(PrCount(o.handle));
	}

	void PrExport(vwprobe::Report& probe, IExportPDFPtr& pdf, const std::string& path)
	{
		IFileIdentifierPtr file(IID_FileIdentifier);
		if (!file || file->Set(TXString(path.c_str())) != kVCOMError_NoError)
		{
			probe.fail("export: IFileIdentifier::Set failed: " + path);
			return;
		}
		VCOMError opened = pdf->OpenPDFDocument(file);
		auto page = pdf->ExportPDFPages(TXString(kPrSheetName));
		VCOMError closed = pdf->ClosePDFDocument();
		std::error_code sized;
		auto size = std::filesystem::file_size(path, sized);
		probe.log("  export: Open=" + std::to_string(opened) + " Pages=" + std::to_string(page) +
				  " Close=" + std::to_string(closed) +
				  " size=" + (sized ? sized.message() : std::to_string(size)));
	}
} // namespace

VW_PROBE("export-pdf-pio-reset", "PDF 書き出しとプラグインオブジェクト", "新規の空図面で 1 回")
{
	MCObjectHandle sheet = gSDK->CreateLayer(kPrSheetName, kLayerSheet);
	if (sheet == nullptr)
	{
		probe.fail("CreateLayer(sheet) returned nil");
		return;
	}
	gSDK->SetCurrentLayer(sheet);

	const std::vector<std::string> candidates = {
		"Data Tag",
		"Drawing Label",
		"Title Block Border",
		"North Arrow",
		"Graphic Scale",
		"Revision Marker",
		"Callout",
		"Reference Marker",
		"Space",
		"Door",
		"Window",
		"Stair",
		"Grid Bubble",
		"Detail Callout",
		"Section Marker",
		"Interior Elevation Marker",
		"Sheet Border",
		"Text Callout",
		"Column",
		"Wall Opening",
		"Simple Elevator",
		"Drawing Border",
		"Revision Cloud",
		"Legend",
	};

	std::vector<PrObject> objects;
	double x = 0.0;
	for (const std::string& name : candidates)
	{
		WorldPt where(x, 0.0);
		x += 50.0;
		MCObjectHandle h = gSDK->CreateCustomObject(TXString(name.c_str()), where);
		if (h == nullptr)
		{
			probe.log("create " + name + ": nil");
			continue;
		}
		Boolean flag = false;
		Boolean read = gSDK->GetObjectProperty(h, kPrResetBeforeExport, flag);
		MCObjectHandle member = gSDK->FirstMemberObj(h);
		probe.log("create " + name + ": type=" + std::to_string(gSDK->GetObjectTypeN(h)) +
				  " ResetBeforeExport read=" + PrYesNo(read) + " value=" + PrYesNo(flag) +
				  " n=" + std::to_string(PrCount(h)) + " member=" + PrPointer(member));
		objects.push_back({name, h, member});
	}
	if (gSDK->IsCurrentlyBuildingAnUndoEvent())
	{
		probe.log("after create: EndUndoEvent=" + PrYesNo(gSDK->EndUndoEvent()));
	}
	if (objects.empty())
	{
		probe.fail("no plug-in object could be created");
		return;
	}

	// 対照: ResetObject で中身のハンドルが変わるか。
	for (PrObject& o : objects)
	{
		Boolean reset = gSDK->ResetObject(o.handle);
		probe.log("control ResetObject=" + PrYesNo(reset) + " " + PrDescribe(o));
		o.member = gSDK->FirstMemberObj(o.handle);
	}
	if (gSDK->IsCurrentlyBuildingAnUndoEvent())
	{
		probe.log("after control: EndUndoEvent=" + PrYesNo(gSDK->EndUndoEvent()));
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
	probe.log("output=" + root.string());

	struct PrCase
	{
		const char* label;
		bool updatesOff;
		bool removed;
	};
	const std::vector<PrCase> cases = {
		{"D: updates off, plain", true, false},
		{"A: updates on, plain", false, false},
		{"A2: updates on, plain (again)", false, false},
		{"B: updates on, own event removed", false, true},
	};
	int index = 0;
	for (const PrCase& c : cases)
	{
		++index;
		probe.log(std::string("case ") + c.label +
				  ": SetOptions=" + std::to_string(pdf->SetOptions(c.updatesOff ? off : on)));
		if (c.removed)
		{
			gSDK->SetUndoMethod(kUndoSwapObjects);
			gSDK->NameUndoEvent("VwSdkProbes export");
		}
		PrExport(probe, pdf, (root / ("case-" + std::to_string(index) + ".pdf")).string());
		if (c.removed)
		{
			probe.log("  EndAndRemoveUndoEvent=" + PrYesNo(gSDK->EndAndRemoveUndoEvent()));
		}
		for (PrObject& o : objects)
		{
			probe.log("  " + PrDescribe(o));
			o.member = gSDK->FirstMemberObj(o.handle);
		}
		probe.log("  building=" + PrYesNo(gSDK->IsCurrentlyBuildingAnUndoEvent()));
	}
	probe.log("end: SetOptions(saved)=" + std::to_string(pdf->SetOptions(saved)));
}
