//
//	probes/runtime/dlvp-ref/probe.cpp
//
//	[issue #374] リソースの参照で入った `NNA#<n>_<名前>` のレイヤの直下に、デザインレイヤ
//	ビューポートで参照した後は図形が入るかを測る。
//
//	新規の空図面で走らせる。順に:
//	  A. 参照元を作る: デザインレイヤ SrcA（矩形 2 つ）と SrcB（円 1 つ）を作り、一時フォルダの
//	     `VwSdkProbes-dlvpref-src.vwx` へ別名保存する。SrcA・SrcB を消して
//	     `VwSdkProbes-dlvpref-host.vwx` へ別名保存し、`CreateReference(<src>)` を呼ぶ → 書き出す。
//	  B. 自分のレイヤ（レイヤ-1）に `CreateViewport(<レイヤ-1>)` でビューポートを作り、参照で
//	     入った各レイヤを表示（0）にして `UpdateViewport` → 書き出す。
//	  C. そのビューポートを `DeleteObject` で消す → 書き出す。
//	最後は host の図面（参照あり・ビューポートなし。未保存）が前面に残る。画面の
//	「ビューポートを作成」で作る場合は、続けてその図面で操作し、dlvp-ref-inspect で読む。
//

#include "DlvpDump.h"

#include <filesystem>
#include <string>
#include <system_error>

using namespace VectorWorks;
using namespace VectorWorks::Filing;

namespace
{
	std::string DlvpPath(const char* leaf)
	{
		std::error_code ec;
		std::filesystem::path dir = std::filesystem::temp_directory_path(ec);
		if (ec)
			dir = std::filesystem::path(".");
		return (dir / leaf).string();
	}

	void DlvpEndUndo()
	{
		if (gSDK->IsCurrentlyBuildingAnUndoEvent())
			gSDK->EndUndoEvent();
	}

	bool DlvpSaveAs(vwprobe::Report& probe, const std::string& path)
	{
		std::error_code ec;
		std::filesystem::remove(path, ec);
		IFileIdentifierPtr id(IID_FileIdentifier);
		id->Set(TXString(path.c_str()));
		const GSError err = gSDK->SaveActiveDocumentPath(id);
		probe.log("  SaveActiveDocumentPath(" + path + ") → " + std::to_string((long long)err));
		return err == 0;
	}

	MCObjectHandle DlvpFindLayer(const char* name)
	{
		for (MCObjectHandle h : DlvpLayers())
		{
			if (DlvpName(h) == name)
				return h;
		}
		return nullptr;
	}
} // namespace

VW_PROBE("dlvp-ref", "参照のレイヤとDLVP", "参照の直後・DLVP の後・消した後の NNA# の直下を測る")
{
	// ---- A ----------------------------------------------------------------
	probe.log("■ A. 参照元と参照先を作る");
	MCObjectHandle own = gSDK->GetCurrentLayer();
	probe.log("  自分のレイヤ=\"" + DlvpName(own) + "\"");
	MCObjectHandle srcA = gSDK->CreateLayer(TXString("SrcA"), kLayerDesign);
	MCObjectHandle srcB = gSDK->CreateLayer(TXString("SrcB"), kLayerDesign);
	if (own == nullptr || srcA == nullptr || srcB == nullptr)
	{
		probe.fail("レイヤを用意できなかった");
		return;
	}
	gSDK->SetCurrentLayer(srcA);
	gSDK->CreateRectangle(WorldRect(WorldPt(0, 100), WorldPt(100, 0)));
	gSDK->CreateRectangle(WorldRect(WorldPt(200, 100), WorldPt(300, 0)));
	gSDK->SetCurrentLayer(srcB);
	gSDK->CreateOval(WorldRect(WorldPt(0, 50), WorldPt(50, 0)));
	DlvpEndUndo();

	const std::string src = DlvpPath("VwSdkProbes-dlvpref-src.vwx");
	if (!DlvpSaveAs(probe, src))
	{
		probe.fail("参照元を保存できなかった");
		return;
	}
	gSDK->SetCurrentLayer(own);
	gSDK->DeleteObject(srcA, false);
	gSDK->DeleteObject(srcB, false);
	DlvpEndUndo();
	if (!DlvpSaveAs(probe, DlvpPath("VwSdkProbes-dlvpref-host.vwx")))
	{
		probe.fail("参照先を保存できなかった");
		return;
	}

	IFileIdentifierPtr srcId(IID_FileIdentifier);
	srcId->Set(TXString(src.c_str()));
	const bool made = gSDK->CreateReference(srcId);
	probe.log(std::string("  CreateReference → ") + (made ? "true" : "false"));
	DlvpEndUndo();
	if (!made)
	{
		probe.fail("CreateReference が false");
		return;
	}
	DlvpDump(probe, "A. 参照の直後");

	MCObjectHandle refA = DlvpFindLayer("NNA#1_SrcA");
	MCObjectHandle refB = DlvpFindLayer("NNA#1_SrcB");
	probe.log(std::string("  NNA#1_SrcA ") + (refA ? "ある" : "無い") + " / NNA#1_SrcB " +
			  (refB ? "ある" : "無い"));

	// ---- B ----------------------------------------------------------------
	probe.log("■ B. CreateViewport(<自分のレイヤ>) で参照のレイヤを映す");
	MCObjectHandle vp = gSDK->CreateViewport(own);
	if (vp == nullptr)
	{
		probe.fail("CreateViewport が nil");
		return;
	}
	probe.log("  作った: " + DlvpObjLine(vp));
	for (MCObjectHandle layer : DlvpLayers())
	{
		short before = -99;
		gSDK->GetViewportLayerVisibility(vp, layer, before);
		const bool ref = gSDK->IsObjectFromReferencedFile(layer);
		const short want = ref ? 0 : -1;
		const Boolean ok = gSDK->SetViewportLayerVisibility(vp, layer, want);
		probe.log("  表示 \"" + DlvpName(layer) + "\" 前=" + std::to_string(before) + " → " +
				  std::to_string(want) + " " + (ok ? "true" : "false"));
	}
	gSDK->UpdateViewport(vp);
	DlvpEndUndo();
	DlvpDump(probe, "B. SDK のビューポートを更新した後");

	// ---- C ----------------------------------------------------------------
	probe.log("■ C. ビューポートを消す");
	gSDK->DeleteObject(vp, false);
	DlvpEndUndo();
	DlvpDump(probe, "C. ビューポートを消した後");
}
