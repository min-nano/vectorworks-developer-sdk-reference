//
//	probes/runtime/dlvp-ref-inspect/probe.cpp
//
//	[issue #374] 前面の図面の参照・レイヤの列・直下の図形・ビューポートの表示を読むだけ
//	（図面を変えない）。dlvp-ref の後、画面で「ビューポートを作成」・削除・参照の更新を
//	したあとに、MCP ブリッジから new_document=false で走らせる。
//

#include "DlvpDump.h"

VW_PROBE("dlvp-ref-inspect", "参照のレイヤを読む", "前面の図面の NNA# の直下とビューポートを読む")
{
	DlvpDump(probe, "前面の図面");
}
