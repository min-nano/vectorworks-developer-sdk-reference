//
//	probes/runtime/dlvp-ref-inspect/DlvpDump.h
//
//	[issue #374] 前面の図面の参照とレイヤの列を書き出す（dlvp-ref と dlvp-ref-inspect が同じものを
//	持つ。プローブのディレクトリをまたいで include しないため、dlvp-ref にも同じ写しがある）。
//
//	書き出すもの:
//	  - GetReferencedFilesInfo の件数とパス・設定
//	  - レイヤの列の各行（型・名前・IsObjectFromReferencedFile・ovLayerType）
//	  - 各レイヤの直下（FirstMemberObj → NextObject）の図形: 型・PIO 名・IsObjectFromReferencedFile・外接
//	  - 自分のレイヤにあるビューポート（型 122 と PIO）について、各レイヤの表示（GetViewportLayerVisibility）
//

#pragma once

#include "Probe.h"

#include "VWFC/VWObjects/VWParametricObj.h"

#include <cstdio>
#include <string>
#include <vector>

namespace
{
	std::string DlvpNum(double v)
	{
		char buf[64];
		std::snprintf(buf, sizeof(buf), "%.6g", v);
		return buf;
	}

	std::string DlvpPioName(MCObjectHandle h)
	{
		if (gSDK->GetObjectTypeN(h) != kParametricNode)
			return "";
		VWFC::VWObjects::VWParametricObj obj(h);
		return std::string(static_cast<const char*>(obj.GetParametricName()));
	}

	std::string DlvpObjLine(MCObjectHandle h)
	{
		const short type = gSDK->GetObjectTypeN(h);
		std::string line = "type=" + std::to_string(type);
		if (type == 0)
			return line + "（終端）";
		const std::string pio = DlvpPioName(h);
		if (!pio.empty())
			line += " pio=" + pio;
		line += std::string(" fromRef=") + (gSDK->IsObjectFromReferencedFile(h) ? "yes" : "no");
		WorldRect r;
		if (gSDK->GetObjectBounds(h, r))
			line += " bounds=(" + DlvpNum(r.Left()) + "," + DlvpNum(r.Bottom()) + ")-(" +
					DlvpNum(r.Right()) + "," + DlvpNum(r.Top()) + ")";
		return line;
	}

	bool DlvpIsViewport(MCObjectHandle h)
	{
		const short type = gSDK->GetObjectTypeN(h);
		if (type == kViewportNode)
			return true;
		return type == kParametricNode && DlvpPioName(h) == "NNA_DesignLayerViewport";
	}

	std::vector<MCObjectHandle> DlvpLayers()
	{
		std::vector<MCObjectHandle> out;
		for (MCObjectHandle h = gSDK->FirstMemberObj(gSDK->GetDrawingHeader()); h != nullptr;
			 h = gSDK->NextObject(h))
		{
			if (gSDK->GetObjectTypeN(h) == kLayerNode)
				out.push_back(h);
		}
		return out;
	}

	std::string DlvpName(MCObjectHandle h)
	{
		TXString name;
		gSDK->GetObjectName(h, name);
		return std::string(static_cast<const char*>(name));
	}

	// 自分のレイヤ（参照由来でないもの）のビューポートを集める。
	std::vector<MCObjectHandle> DlvpViewports()
	{
		std::vector<MCObjectHandle> out;
		for (MCObjectHandle layer : DlvpLayers())
		{
			if (gSDK->IsObjectFromReferencedFile(layer))
				continue;
			for (MCObjectHandle h = gSDK->FirstMemberObj(layer); h != nullptr;
				 h = gSDK->NextObject(h))
			{
				if (DlvpIsViewport(h))
					out.push_back(h);
			}
		}
		return out;
	}

	void DlvpDump(vwprobe::Report& probe, const std::string& title)
	{
		probe.log("■ " + title);

		VectorWorks::TVWArray_ReferencedFileInfo refs;
		gSDK->GetReferencedFilesInfo(refs);
		probe.log("  GetReferencedFilesInfo 件数=" + std::to_string((long long)refs.GetSize()));
		for (size_t i = 0; i < refs.GetSize(); ++i)
		{
			const VectorWorks::SReferencedFileInfo& info = refs.GetAt(i);
			probe.log("  [" + std::to_string((long long)i) + "] id=" + std::to_string(info.id) +
					  " type=" + std::to_string((int)info.type) +
					  " mac=" + std::string(static_cast<const char*>(info.macFilePathName)) +
					  " win=" + std::string(static_cast<const char*>(info.winFilePathName)) +
					  " updateOnOpen=" + std::to_string((int)info.bUpdateOnOpen) +
					  " saveCache=" + std::to_string((int)info.bSaveCache) +
					  " createLayerLinks=" + std::to_string((int)info.bCreateLayerLinks) +
					  " lastUpdate=" + std::to_string((unsigned long)info.lastUpdateTimeStamp));
		}

		const std::vector<MCObjectHandle> layers = DlvpLayers();
		int refObjects = 0;
		for (size_t i = 0; i < layers.size(); ++i)
		{
			MCObjectHandle layer = layers[i];
			const bool fromRef = gSDK->IsObjectFromReferencedFile(layer);
			TVariableBlock lt;
			Sint16 layerType = -1;
			if (gSDK->GetObjectVariable(layer, ovLayerType, lt))
				lt.GetSint16(layerType);
			std::vector<std::string> members;
			int count = 0;
			for (MCObjectHandle h = gSDK->FirstMemberObj(layer); h != nullptr;
				 h = gSDK->NextObject(h))
			{
				if (gSDK->GetObjectTypeN(h) != 0)
					++count;
				members.push_back(DlvpObjLine(h));
			}
			if (fromRef)
				refObjects += count;
			probe.log("  レイヤ[" + std::to_string((long long)i) + "] name=\"" + DlvpName(layer) +
					  "\" fromRef=" + (fromRef ? "yes" : "no") +
					  " ovLayerType=" + std::to_string(layerType) +
					  " 図形=" + std::to_string(count) + "（終端を除く）");
			for (const std::string& m : members)
				probe.log("      " + m);
		}
		probe.log("  参照由来のレイヤの直下の図形の合計=" + std::to_string(refObjects));

		for (MCObjectHandle vp : DlvpViewports())
		{
			probe.log("  ビューポート " + DlvpObjLine(vp) + " 親=\"" +
					  DlvpName(gSDK->ParentObject(vp)) + "\"");
			for (MCObjectHandle layer : layers)
			{
				short vis = -99;
				const Boolean ok = gSDK->GetViewportLayerVisibility(vp, layer, vis);
				probe.log("      表示 \"" + DlvpName(layer) + "\" → " + (ok ? "true" : "false") +
						  " vis=" + std::to_string(vis));
			}
		}
	}
} // namespace
