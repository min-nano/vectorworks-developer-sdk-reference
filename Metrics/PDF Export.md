# PDF の書き出し（`IExportPDF`） — 計測記録

結論は [Findings「PDF Export」](../Findings/PDF%20Export.md)。

> ここには計測の手順と結果だけを置く。結論・解釈は Findings にある。

[issue #332](https://github.com/min-nano/vectorworks-developer-sdk-reference/issues/332) の調査。

## 測った環境

- VW 2026（Vectorworks Architect 2026）/ macOS / Apple Silicon。2026-11-28。
- 実機確認プラグイン（VwSdkProbes）のプローブ `export-sheet-pdf`（PR #333）を、MCP ブリッジの
  `vw_run_probe` で走らせた（ブリッジの受け付けは OS タイマーの刻みの中）。プローブは役目を
  終えたので消してある。
- 走らせた回:

| 回 | プローブの版 | 前面 | 後ろ |
| --- | --- | --- | --- |
| 1 | 71adf10 | 新規の空図面 | なし |
| 2 | fcfcdfb | 新規の空図面 | 利用者の図面（木造の構造図。シートレイヤ 12 枚。以下「図面 A」） |
| 3 | fcf6df7 | 新規の空図面 | 図面 A（Vectorworks を起動し直して開き直した） |

- 回 2 と回 3 の間に、Vectorworks は一度終了していた（クラッシュレポートは無い）。
- 比べる相手:
  - パブリッシュの PDF: 利用者が**別の計算機で**図面 A のシート 12 枚を GUI のパブリッシュで
    書き出したもの（2026-10-10 作成。Producer / Creator は `Vectorworks`）。
  - この計算機のパブリッシュの PDF: 回 3 の後、同じ計算機で利用者が同じシート 12 枚を GUI の
    パブリッシュで書き出したもの。
  - GUI の書き出しの PDF: 回 3 の後、同じ計算機で利用者が GUI の「ファイル → 取り出す → PDF の
    取り出し」でシート「30」を既定の設定のまま書き出したもの。

## プローブの手順

何をどの順で呼んだか（コードの要点）。

1. `IExportPDFPtr pdf(IID_ExportPDF)` → `GetOptions(defaults)` を記録。出力の根は
   `<temp>/VwSdkProbes-export-pdf/<time>/`。
2. `opts = defaults; opts.fOpenInViewer = false; SetOptions(opts)` → `GetOptions` で読み戻す。
   `fResolution` を 150 にして読み戻し、戻す。
3. 前面の空図面に `CreateLayer("VwSdkProbes S1", kLayerSheet)`・`CreateLayer("VwSdkProbes S2", kLayerSheet)`
   を作り、それぞれに `CreateTextBlock` で名前の文字を置く。
4. 1 回の書き出しは次の並び（`EpExport`）。各段の戻り値と所要（`steady_clock`）を記録し、
   閉じた直後と 2 秒後にファイルの大きさ・更新時刻・先頭 5 バイト・`/Type /Page` の数・
   `/MediaBox` を読む。

   ```cpp
   IFileIdentifierPtr file(IID_FileIdentifier);
   file->Set(TXString(pathUtf8));
   pdf->OpenPDFDocument(file);
   for (const EpStep& s : steps)
   {
       if (s.layer != nullptr)
           gSDK->SetCurrentLayer(s.layer);
       pdf->ExportPDFPages(TXString(s.name));
   }
   pdf->ClosePDFDocument();
   ```

5. 前面で: 現在 S1 ＋ 空の名前・現在 S1 ＋ S2 の名前・現在 S2 ＋ S2 の名前・無い名前・
   S1 と S2 を 1 つに・同じパスへ 2 回目・`fExportRangeKind` を 0 / 1 / 3 にして S1。
6. 失敗: 開かずに `ExportPDFPages("")` と `ClosePDFDocument()`・無いフォルダ（`missing/deeper/x.pdf`）・
   権限を `r-x` にしたフォルダ。
7. ISDK の並び: `gSDK->OpenPDFDocument(path)` → 成功すれば `ExportPDFPages("")` → `ClosePDFDocument()`。
8. 後ろの図面のうちシートレイヤのある最初の 1 つ（回 2・3）: `SwitchToOpenFile` で前面にして
   シートの名前を集め、一度前の図面へ戻して、前面からその図面の最初のシートの名前で書き出す。
   もう一度その図面を前面にして、シートを名前だけで 1 枚ずつ・全部を 1 つに書き出す。
9. 回 3 だけ: 最初のシートと全部を、次の 3 つの設定で書き出す——`fSubsetFonts=false`・
   `fStandardFormat=ePDF_A2U`・その両方。
10. `SetOptions(defaults)` で戻し、始めの図面を前面に戻し、`IsCurrentlyBuildingAnUndoEvent()`
    を記録する。

出力は PDFKit（`osascript -l JavaScript`）で頁ごとの大きさと取り出した文字を読み、
Swift（PDFKit・CoreGraphics）で 2400 px 幅に描いて画素を比べた（RGB の差の和が 48 を超える
画素を数える）。埋め込まれた書体は、ファイルの中の `/BaseFont` を（Flate のストリームを
展開して）数えた。

## 設定の読み書き

回 3 の `GetOptions`（既定）:

```text
fSizeOf=56 fStandardFormat=0 fExportDesignLayersAsPDFLayers=no fExportClassesAsPDFLayers=no
fGrayedLayersInitiallyInvisible=no fGrayedLayersWithNormalAttributes=no fResolution=300
fExportPatternsAtOnScreenResolution=yes fDownsampleImages=no fDownsampleResolution=300 fApplyJPEG=no
fRasterizeText=no fSubsetFonts=yes fOpacityForTransferModes=50 fOpenInViewer=no fExportRangeKind=0
fExportRangeFromPage=0 fExportRangeToPage=0 fUpdateViewports=yes fResetPluginObjects=yes
fRecalculateWorksheets=yes
```

- 回 2 の既定では `fOpenInViewer=yes`、他は同じだった。回 2 の終わりに既定（`yes`）へ
  `SetOptions` で戻し、Vectorworks が終了・起動し直した後の回 3 では `no` だった。
- `SetOptions` の戻り値はどれも 0。`fResolution=150` にした直後の `GetOptions` は 150、戻すと 300。
- 利用者が GUI で開いた「PDF の取り出し」ダイアログ（回 3 の後）の既定は、形式 PDF・解像度 300・
  画面解像度で模様を取り出す オン・文字をラスター化 オフ・サブセットフォント オン・
  印刷可能領域全体を 1 ページ・更新の 3 項目 オン・デフォルトのビューアで開く オフ・
  グレイ表示のレイヤ / クラス出力濃度 25%・リンクされているオブジェクトを PDF ハイパーリンクとして
  取り出す オン（スクリーンショットで読んだ）。

## 名前の受け付けとまとめ方

前面の空図面（回 3）。S1・S2 の用紙は 8.263333 × 11.693333 in（A4 縦）。

| 場面 | 現在のレイヤ | 渡した名前 | `ExportPDFPages` | 所要 | 頁 | `/MediaBox` |
| --- | --- | --- | --- | --- | --- | --- |
| 現在 S1 ＋ 空 | S1 | 「」 | 0 | **9661 ms** | 1 | 595×842 |
| 現在 S1 ＋ S2 | S1 | 「VwSdkProbes S2」 | 0 | 39 ms | 1 | 595×842 |
| 現在 S2 ＋ S2 | S2 | 「VwSdkProbes S2」 | 0 | 48 ms | 1 | 595×842 |
| 無い名前 | S1 | 「VwSdkProbes 無い 332」 | **1** | 0 ms | **0** | なし |
| S1 と S2 を 1 つに | S1 → S2 | 「」 → 「」 | 0, 0 | 25 / 9 ms | **2** | 595×842 ×2 |

- 回 1 の最初の書き出し（現在 S1 ＋ 空）の所要は 6.5 秒だった。どちらも、その後の小さな
  シートの書き出しは数十 ms。
- 現在 S1 ＋ S2 の名前の PDF（`name-s2.pdf`）と現在 S2 ＋ S2 の名前の PDF は、どちらも
  頁の文字が「VwSdkProbes S2」だった（回 1 で PDFKit で読んだ）。

## 書き出す範囲

S1（A4 縦）を前面で。

| `fExportRangeKind` | 頁 | `/MediaBox` |
| --- | --- | --- |
| 0 `eWholeAreaAsOnePage` | 1 | 595×842 |
| 1 `eAllPages` | 1 | 595×842 |
| 3 `eCurrentView` | 1 | **711×540** |

## 失敗と上書き

回 3。

| 場面 | `OpenPDFDocument` | `ExportPDFPages` | `ClosePDFDocument` | ファイル |
| --- | --- | --- | --- | --- |
| 無い名前 | 0 | 1 | 0 | 1893 バイト・頁 0 |
| 開かずに | — | 1 | 1 | — |
| 無いフォルダ `missing/deeper/x.pdf` | 0 | 0 | 0 | 無い |
| 権限 `r-x` のフォルダ | 1 | 1 | 1 | 無い |
| 同じパスへ 2 回目（`current-s1-empty.pdf`） | 0 | 0 | 0 | 5882 → 5861 バイト、更新時刻が新しくなった。所要 35 ms |
| 前面の空図面から、後ろの図面のシート「30」の名前 | 0 | 1 | 0 | 1909 バイト・頁 0 |

- ISDK の並び: `gSDK->OpenPDFDocument(path)` が `false`（所要 0〜1 ms）。ファイルは無い。
- どの場面でも、所要は短く（最大でも書き出しの 9.7 秒）、画面にダイアログは残っていなかった。

## 後ろの図面のシートの書き出し

図面 A のシートレイヤ 12 枚（「30」〜「41」）。どれも用紙 16.535000 × 11.691667 in、
シート 16.535433 × 11.692913 in。保存したビューは 0。

回 3（既定の設定・`fOpenInViewer=no`）:

| シート | `ExportPDFPages` | `ClosePDFDocument` | 合計 | 大きさ | 頁 | `/MediaBox` |
| --- | --- | --- | --- | --- | --- | --- |
| 30〜41 を 1 枚ずつ | 0（各 0.4〜1.1 秒） | 0（50〜760 ms） | 0.5〜1.5 秒 | 100〜350 KB | 1 | 1191×842 |
| 全部を 1 つ（12 回） | 0（各 0.4〜0.8 秒） | 0（5.3〜7.2 秒） | 12.3〜13.8 秒 | 1,183,890 バイト | 12 | 1191×842 ×12 |

- 回 2 の値（1 枚ずつ: 0.54〜1.53 秒。全部: 12,271 ms、`ClosePDFDocument` 5,330 ms、1,183,895 バイト）。
- 書き出しの前後で、undo は `no`、現在のレイヤは「36」のまま、前面は対象の図面のまま。
  終わりに `SwitchToOpenFile` で始めの図面に戻した後も `IsCurrentlyBuildingAnUndoEvent()=no`。

## GUI の書き出しとの比較

| 比べたもの | プローブ（回 3）`30.pdf` | GUI の「PDF の取り出し」 |
| --- | --- | --- |
| 大きさ | 348,452 バイト | 348,488 バイト |
| 頁・`/MediaBox` | 1・1191×842 | 1・1191×842 |
| `/BaseFont` | HiraginoSans-W3 ×2・NotoSansJP-Thin_Regular ×117 | 同じ |
| 取り出した文字の先頭 | `! ! ! ! ! ! ! ! !,#$% !,#$% …` | 同じ |
| 2400 px で描いた画素の差 | — | **0 画素** |

## この計算機のパブリッシュの PDF との比較

プローブ（回 3）の `all-sheets.pdf`（既定の設定）と、この計算機のパブリッシュの PDF。

| 比べたもの | プローブ | この計算機のパブリッシュ |
| --- | --- | --- |
| 大きさ | 1,183,890 バイト | 1,183,867 バイト |
| 頁・`/MediaBox` | 12・1191×842 ×12 | 12・1191×842 ×12 |
| 取り出した文字（PDFKit） | — | **12 頁とも同じ**（頁 1 は 1381 文字。どちらも数字が記号になる） |
| 2400 × 1696 px で描いた画素の差 | — | **12 頁とも 0 画素** |

## 別の計算機のパブリッシュの PDF との比較

プローブ（回 2）の `all-sheets.pdf` と、別の計算機のパブリッシュの PDF。

| 比べたもの | プローブ | パブリッシュ |
| --- | --- | --- |
| 頁 | 12 | 12 |
| `/MediaBox` | 1191×842 ×12 | 1191×842 ×12 |
| 大きさ | 1,183,895 バイト | 418,062 バイト |
| `/BaseFont`（サブセットの接頭辞を除く） | HiraginoSans-W3・NotoSansJP-Thin_Regular | GenShinGothic-Regular・HelveticaNeue・HiraginoSans-W3・NotoSansJP-Regular |
| 取り出した文字の長さ（頁 1 / 2 / 3） | 1381 / 866 / 1095 | 1380 / 866 / 1095 |

2400 × 1696 px で描いて、差のある画素:

| 頁 | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 | 10 | 11 | 12 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 差（%） | 2.155 | 1.189 | 1.428 | 1.154 | 1.030 | 1.241 | 1.210 | 0.741 | 0.479 | 0.730 | 0.568 | 0.463 |

- 差の画素は文字の上だけに出て、線には出なかった（頁 1 の差の図を目で見た）。
- 図枠の日付の欄は、プローブが 2026/11/28、パブリッシュが 2026/10/10。
- 図枠と注記の文字を拡大して並べると、書体・位置・大きさは目で見て同じだった。

## 書体と文字の取り出し

取り出した文字（PDFKit）の頁 1 の先頭:

```text
プローブ   : ! ! ! ! ! ! ! ! !,#$% !,#$% !,#$% !"" !,#$% …
パブリッシュ: 8 7 6 5 4 3 2 1 2,685 3,640 6,825 200 1,675 …
```

頁 6・8 では、プローブの「垂⽊」「構造⽤」「軒⾼」が、パブリッシュでは「垂木」「構造用」「軒高」
（U+2F4A などの康熙部首の文字と、通常の漢字）。

回 3 で書体の設定を変えた結果（図面 A の全 12 枚）:

| 設定 | 先頭のバージョン | 大きさ | 取り出した文字 |
| --- | --- | --- | --- |
| 既定（`fSubsetFonts=true`・`ePDF`） | `%PDF-1.6` | 1,183,890 | 化ける（上と同じ） |
| `fSubsetFonts=false` | `%PDF-1.6` | 1,171,267 | 同じに化ける |
| `fStandardFormat=ePDF_A2U` | `%PDF-1.7` | 973,572 | 同じに化ける |
| `ePDF_A2U` ＋ `fSubsetFonts=false` | `%PDF-1.7` | 973,237 | 同じに化ける |

- シート「30」だけの PDF（1 枚ずつの書き出し）でも同じに化けた。
- 利用者が GUI の書き出しの PDF をプレビュー.app で開くと、数字・漢字は正しく描かれていた
  （スクリーンショット）。

GUI の書き出しの PDF の書体と ToUnicode の中身（ファイルを Python で読み、
Flate のストリームを展開した）:

- 書体の項目は 118。`Type0` の HiraginoSans-W3 が 1、`TrueType` の
  `AAAAAC+NotoSansJP-Thin_Regular` が 117（どれも `/Encoding` なし・1 バイトの文字コード
  `<00>`〜`<FF>`・それぞれに ToUnicode がある）。
- ToUnicode の例（`文字コード → Unicode`）:

| 書体の項目 | 対応表 |
| --- | --- |
| obj 12（ToUnicode 133、7 件） | `21`〜`25`・`27` は通常の漢字（図枠の工事名）・**`26→2F2F ⼯`**（工でなく康熙部首） |
| obj 13（ToUnicode 135） | `24→002F /` の 1 件だけ |
| obj 34（ToUnicode 177、29 件） | **`21→2FBC ⾼`**・`22→8010 耐`・**`23→2F12 ⼒`**・`24→30D5 フ`・…・`30→0028 (`・…・**`36→2ED1 ⻑`**・…・`3D→0029 )` |

- obj 13 は図枠の日付（`2026/11/28`）の書体で、`/` 以外の文字コードには対応が無い。
- パブリッシュの PDF の ToUnicode は 2 バイトの文字コードで、
  obj 52 は 326 件・obj 54 は 18 件。数字の文字コードは `0011→0030 0`・`0012→0031 1`… のように
  対応がある。
- この計算機に入っている書体: `~/Library/Fonts/NotoSansJP-Regular.ttf`・
  `~/Library/Fonts/NotoSansJP-VariableFont_wght.ttf`・`/System/Library/Fonts/HelveticaNeue.ttc`。
  `GenShin` を名前に含む書体のファイルは無い（Spotlight で探した）。

## 取り消しの履歴に積む段

[issue #348](https://github.com/min-nano/vectorworks-developer-sdk-reference/issues/348) の調査。

### 環境と手順

- VW 2026 / macOS / Apple Silicon。2026-12-05。プローブ `export-pdf-undo`（PR #349）を
  MCP ブリッジの `vw_run_probe` で新規の空図面に走らせた（3 回。本体のビルド ID
  `c0102a320223`（A〜G）・`a46f238cb0e0`（A〜I・R1・R2）・`ed7c343bf415`（全部）。
  重なる場合の結果は 3 回とも同じ）。プローブは役目を終えたので消してある。
- 図面: デザインレイヤ「レイヤ-1」に、`CreateLayer` でシートレイヤ `VwSdkProbes S1`〜`S3` を足した。
  書き出しの設定は `fOpenInViewer=false`・`eWholeAreaAsOnePage`。
- 1 つの場合の並び:
  1. `SetCurrentLayer(<場合の現在のレイヤ>)`。
  2. **目印**: `SetUndoMethod(kUndoSwapObjects)` → `NameUndoEvent` → `CreateLocus` に名前を付け
     → `AddAfterSwapObject` → `EndUndoEvent`。
  3. 書き出し: `OpenPDFDocument` → `ExportPDFPages(<名前>)` ×n → `ClosePDFDocument`
     （場合によって下表の手順で囲む）。各呼び出しの後に現在のレイヤと
     `IsCurrentlyBuildingAnUndoEvent()` を記録。
  4. `DoMenuName("Undo", 0)` を目印（`GetNamedObject`）が消えるまで繰り返す。
     **段の数 = 目印が消えた回 − 1。**
- R の場合は 2 の直後に `DoMenuName("Undo", 0)` を 1 回実行して目印を消し、3 の後に
  `DoMenuName("Redo", 0)` を 1 回実行して目印が戻るかを見た。

### 結果

| 場合 | 現在のレイヤ | 書き出したシート | 囲む手順 | 段 | 取り消しのたびの現在のレイヤ |
| --- | --- | --- | --- | --- | --- |
| A | レイヤ-1 | S3, S1 | なし | 2 | S1 → S3 → レイヤ-1（目印が消える） |
| B | レイヤ-1 | S2, S2 | なし | 2 | S2 → S2 → レイヤ-1 |
| C | レイヤ-1 | （開いて閉じるだけ） | なし | 0 | レイヤ-1 |
| D | S1 | S1 | なし | 0 | レイヤ-1 |
| H | S3 | S3, S1 | なし | 1 | S1 → レイヤ-1 |
| I | レイヤ-1 | S3, S1 | `fUpdateViewports` を `true` → `false`（`SetOptions=0`） | 2 | S1 → S3 → レイヤ-1 |
| E | レイヤ-1 | S3, S1 | `SetProgramVariable(varUndoViewChanges, false)`、書き出した後に元の値（`true`）へ | 3 | レイヤ-1 → S1 → レイヤ-1 → レイヤ-1 |
| F | レイヤ-1 | S3, S1 | `SetUndoMethod(kUndoSwapObjects)` ＋ `NameUndoEvent` で開き、`EndAndRemoveUndoEvent` | 0 | レイヤ-1 |
| G | レイヤ-1 | S3, S1 | `SetUndoMethod(kUndoOnlyViewChange)` ＋ `NameUndoEvent` で開き、`EndUndoEvent` | 1 | レイヤ-1 → レイヤ-1 |

- どの場合も、各呼び出しの戻り値は 0、PDF はできた（`file=yes`）、書き出しの間と直後の
  現在のレイヤは書き出す前のまま、レイヤの数は 4 のまま。
- A〜D・H・I では、書き出しの前後とも `IsCurrentlyBuildingAnUndoEvent()=no`。
- E: `SetProgramVariable(varUndoViewChanges, false)=yes`、読み戻すと `false`。その直後
  （`OpenPDFDocument` の後）に `building=yes`、`ExportPDFPages` の後に `no`。元の値に戻した
  `SetProgramVariable=yes`・読み戻すと `true`、その後に再び `building=yes`。
- F・G: 開いてから閉じるまで `building=yes`、`EndAndRemoveUndoEvent=yes` / `EndUndoEvent=yes`
  の後に `no`。
- 走らせた前後の `varUndoViewChanges` は `true`（環境設定の既定のまま）。

やり直し（目印を取り消した後、間に何かをしてから `DoMenuName("Redo", 0)` を 1 回）:

| 場合 | 間にしたこと | 目印が戻ったか |
| --- | --- | --- |
| R0 | 何もしない | 戻った |
| R3 | `SetUndoMethod(kUndoSwapObjects)` ＋ `NameUndoEvent` → `EndAndRemoveUndoEvent`（書き出さない） | 戻らない |
| R1 | 書き出し（S3, S1。囲まない） | 戻らない |
| R2 | F と同じ囲み方で書き出し（S3, S1） | 戻らない |

- `DoMenuName("Redo", 0)` の戻り値はどれも 0。

### 取り消しの表示名（人が GUI で見たもの）

issue #348 の背景にある、CLI プラグインの実機確認（mac・VW 2026。
[PR #155 のコメント](https://github.com/min-nano/vectorworks-plugin-command-line-interface/pull/155#issuecomment-7432230775)）:

- 前面の図面（現在のレイヤ `S-A`）で `S-C`・`S-B` を書き出した直後に GUI の「取り消し」を実行
  すると、1 回目は「取り消し: 画面移動」で現在のレイヤが `S-B`、2 回目も「画面移動」で `S-C`。
  図面の中身は変わらず、「やり直し」2 回で元に戻った。
- 別の図面でも、GUI のパブリッシュの後に「画面移動」の段が残っていた。

### GUI の「PDF の取り出し」（コンピュータの操作で見た）

2026-12-05。同じ計算機・VW 2026。Claude がコンピュータの操作（画面を見てクリックする）で行った。

1. ホームの「新規用紙」で空の図面「名称未設定 4」を開く。
2. ツールバーのレイヤの欄 →「新規シートレイヤ…」→ 既定のまま（`Sht-1`）OK。現在のレイヤは `Sht-1` になった。
3. 「ファイル → 取り出す → PDF 取り出し…」。設定は既定のまま（取り出し範囲「印刷可能領域全体を
   1 ページとして取り出す」・更新の 3 つはオン・「デフォルトのビューアで PDF を開く」はオン）で
   「取り出す」→ 書類フォルダへ保存（2,388 バイト）。プレビュー.app が開いた。
4. 「編集」メニューの項目は「取り消し」「やり直し」「再実行: PDF取り出し...」（「取り消し」に
   説明は付かない）。
5. 「編集 → 取り消し」を 1 回: ステータスバーに「**取り消し: PDF の取り出し**」。現在のレイヤは
   `Sht-1` のまま。
6. もう 1 回: ステータスバーに「取り消し: デザインレイヤの作成」、現在のレイヤは「レイヤ-1」に
   戻り、`Sht-1` は消えた。
7. 図面を保存せずに閉じ、PDF はゴミ箱へ移した。

- 書き出しのダイアログには、書き出すシートを選ぶ欄は無い（取り出すのは現在のレイヤ）。

## 書き出しが図面の中身を更新するか

[issue #352](https://github.com/min-nano/vectorworks-developer-sdk-reference/issues/352) の調査。

### 環境と手順

- VW 2026 / macOS / Apple Silicon。2026-12-05。プローブ `export-pdf-vp-update`（PR #353）を
  MCP ブリッジの `vw_run_probe` で新規の空図面に走らせた（本体のビルド ID `9fdbf048ff30`・
  `17e3f9a2acc9`・`7fe8d6d7f127`・`049146c975d6`。重なる場合の結果はどの回も同じ）。
  プローブは役目を終えたので消してある。
- **ブリッジは走らせた後に図面を一時ファイルへ保存する。** 「保存が必要な状態になるか」を
  見る回（下記の 5・7 回目）だけは、保存させないためにメニュー「SDK 実機プローブ…」から
  走らせた（この計算機の作業画面に無かったので、ツール ▸ 作業画面 ▸ 現在の作業画面を編集で
  ツールメニューへ足した）。
- 1 回目（作る）: デザインレイヤ `VwSdkProbes VU design` に 1000 mm 角の押し出しを原点に置き、
  シートレイヤ `VwSdkProbes VU sheet` に `CreateViewport` → 縮尺 1/100・隠線消去
  （`renderFinalHiddenLine`）→ `SetDirty(true)` → `UpdateViewport`。同じシートに
  ワークシート `VwSdkProbes VU ws`（1 行 1 列。式 `=COUNT((L='VwSdkProbes VU design'))`。
  `SetWorksheetAutoRecalcState(false)` → `RecalculateWorksheet`）の図を置いた
  （`CreateWorksheetImage`）。値は 1。
- 2 回目（測る）: 場合ごとに、
  1. **目印**: `SetUndoMethod(kUndoSwapObjects)` → `NameUndoEvent` → 押し出しを場合の番号の数
     （A=1 … E=5）だけ x = 3000 mm × 番号に縦に並べて作り、1 個目に名前を付け、
     `AddAfterSwapObject` → `EndUndoEvent`。ビューポートとワークシートは古くなる。
  2. `SetOptions` で更新の 3 つ（`fUpdateViewports` / `fResetPluginObjects` /
     `fRecalculateWorksheets`）を下表のとおりにし、`OpenPDFDocument` →
     `ExportPDFPages("VwSdkProbes VU sheet")` → `ClosePDFDocument`（場合によって囲む）。
  3. `DoMenuName("Undo", 0)` を目印が消えるまで繰り返す（段の数 = 消えた回 − 1）。
  - 各時点で、ビューポートのキャッシュ群（`GetViewportGroup(vp, kViewportGroupCache)`）の
    図形の数と外接、`VWViewportObj::IsDirty()`、ワークシートのセル (1,1) の値
    （`GetWorksheetCellValue`）を読んだ。**外接の右端でどの目印まで描かれたか、ワークシートの
    値でいつの図面で再計算されたかが分かる**（再計算されていれば値は 1 + 番号）。
- 3 回目（読む）: VW へ戻った後に同じ値を読む。
- 書き出しの設定は `fOpenInViewer=false`・`eWholeAreaAsOnePage`。現在のレイヤはデザインレイヤ。

### 結果（2 回目）

| 場合 | 更新の 3 つ | 囲む手順 | 書き出す前（外接の右端・dirty・ws） | `ExportPDFPages` の後 | 段 | 目印を取り消した後 |
| --- | --- | --- | --- | --- | --- | --- |
| A | 真 | なし | R1000・yes・1 | **R4000・no・2** | 1 | R4000・yes・2 |
| B | 真 | `kUndoSwapObjects` で開き `EndAndRemoveUndoEvent` | R4000・yes・2 | **R7000・no・3** | 0 | R7000・yes・3 |
| C | 真 | `kUndoOnlyViewChange` で開き `EndUndoEvent` | R7000・yes・3 | **R10000・no・4** | 1 | R10000・yes・4 |
| D | 偽 | なし | R10000・yes・4 | R10000・yes・4 | 0 | R10000・yes・4 |
| E | 偽 | B と同じ | R10000・yes・4 | R10000・yes・4 | 0 | R10000・yes・4 |

- 外接の右端は、目印 k 個目の場合で 1000 + 3000 × k（A=4000・B=7000・C=10000）。D なら 13000、
  E なら 16000 になるはずのところ、10000 のまま。B 以降は目印を縦に並べた分だけ上端も伸びた
  （B: T2500・C: T4000）。
- ワークシートの値は、目印込みで数え直せば A=2・B=3・C=4・D=5・E=6。
- 「書き出す前」は前の場合の「取り消した後」と同じ（目印を取り消しても外接・ws は戻らない）。
- `OpenPDFDocument` の後はどの場合も書き出す前と同じで、変わるのは `ExportPDFPages` の後。
- A の段は「画面移動」の 1 段（取り消すと現在のレイヤがシートになる。#348 と同じ）。
  C の 1 段は `kUndoOnlyViewChange` のイベント（取り消しても現在のレイヤはデザインレイヤ）。
- どの場合も各呼び出しの戻り値は 0。
- 3 回目: R10000・dirty=yes・ws=4（2 回目の終わりと同じ）。

PDF（`sips` で PNG にして見た。ワークシートの図は用紙の外に置いてしまい写っていない）:

| 場合 | 写っている押し出し |
| --- | --- |
| A | 原点の 1 つと x=3000 の目印 |
| B | 原点と x=6000 の目印（2 個） |
| C | 原点と x=9000 の目印（3 個） |
| D | **原点と x=9000 の目印（3 個）**——C の目印。図面にはもう無い。D の目印（x=12000）は無い |
| E | D と同じ（画像として一致） |

### GUI の「PDF の取り出し」（コンピュータの操作で見た）

2 回目の後の同じ図面（ビューポートのキャッシュは C の目印を含み、dirty=yes、ws=4。
図面の実際は原点の押し出し 1 つ）で:

1. ナビゲーションパレットのシートレイヤの欄で `VwSdkProbes VU sheet` をダブルクリックして
   現在のレイヤにする。シートには C の目印 3 個が写ったビューポート、セルに 4 と出た
   ワークシートの図。**ビューポートの枠は赤い斜線**で描かれていた。
2. 「ファイル → 取り出す → PDF取り出し…」。更新の 3 つはオン（既定）のまま、
   「デフォルトのビューアで PDF を開く」だけ外して「取り出す」→ 保存。
3. ステータスバーに「VwSdkProbes VU vp の更新 0:00」。赤い斜線は消えた。PDF には原点の押し出し
   1 つだけが写っていた。
4. ブリッジから読む（3 回目と同じ処理）: **R1000・dirty=no・ws=1**。
5. 「編集 → 取り消し」を 1 回: ステータスバーに「取り消し: PDF の取り出し」。読むと
   **R1000・dirty=no・ws=1 のまま**。

- 画面のビューポートは、取り出した後も古い絵（C の目印）のまま見えていた（Vectorworks が
  前面でなく、描き直されていなかった）。

### 保存が必要な状態になるか（4〜7 回目）

ウインドウの閉じるボタンの中の点（macOS の「編集済み」の印）で見た。印は、保存した直後は無く、
GUI で「取り消し」を 1 回実行すると出た（見え方の確認）。

| 回 | 走らせ方 | すること | 後の状態（外接の右端・dirty・ws） | 印 |
| --- | --- | --- | --- | --- |
| 4 | ブリッジ（後で保存） | 目印を 1 つ（x=18000）足してビューポートを古くする | R10000・yes・4 | （保存されて無し） |
| 5 | メニュー | 更新の 3 つを真にし、`kUndoSwapObjects` で開いて書き出し、`EndAndRemoveUndoEvent` | **R19000・no・2** | **出た** |
| 6 | ブリッジ（後で保存） | 読むだけ | R19000・no・2 | （保存されて無し） |
| 7 | メニュー | 5 と同じ（ビューポートは古くない） | R19000・no・2（変わらず） | **出た** |

- 5 の `ExportPDFPages` の前は R10000・yes・4。`EndAndRemoveUndoEvent=yes`。
- 7 の `ExportPDFPages` の前後とも R19000・no・2（ビューポートとワークシートに直すものは無い）。

### プラグインオブジェクト（`fResetPluginObjects`）

プローブ `export-pdf-pio-reset`（PR #353。役目を終えたので消してある）。

**1 回目（本体 `c5ec2f874f1e`）**: 新規の空図面のシートレイヤに、既定のプラグインオブジェクト
24 種を `CreateCustomObject(<ユニバーサル名>, 点)` で順に作り、
`GetObjectProperty(h, 23 /* kObjXPropResetBeforeExport */, value)` を読む予定だった。

- 種類ごとに初めて作るとき、「オブジェクトの設定」のダイアログが出て戻らない
  （ブリッジの `vw_run_probe` は 30 分で打ち切られた。コンピュータの操作で OK を押すと進んだ）。
- 6 つ目の `Callout` で、そのダイアログの後に **Vectorworks ごと落ちた**（SIGSEGV。落ちた所は
  `NotesManager::Data::CCalloutObjData::HandleLegacyData` ← `LoadObjectData` ←
  `CCalloutObject_ShapePane::TransferToView`。クラッシュレポート
  `Vectorworks-2026-12-05-175840.ips`）。ダイアログには Return キーで応えていた。
- それまでに作れたもの:

| ユニバーサル名 | 作れたか | `kObjXPropResetBeforeExport` | 中の図形の数 |
| --- | --- | --- | --- |
| Data Tag | 作れた（型 86） | yes | 5 |
| Drawing Label | 作れた | yes | 6 |
| Title Block Border | 作れた | yes | 21 |
| North Arrow | 作れた | no | 2 |
| Graphic Scale | nil | — | — |
| Revision Marker | 作れた | no | 3 |

**2 回目（本体 `e0f5c5b6dda2`）**: 上の yes の 3 つと North Arrow をシートに作り、中身の最初の
図形（`FirstMemberObj`）のハンドルが変わるかでリセットを見た。まず対照として各々に
`ResetObject`（ここでも「オブジェクトの設定」が出た）、その後に書き出しを 4 回
（D: 更新の 3 つを偽／A・A2: 真／B: 真で `kUndoSwapObjects` のイベントを `EndAndRemoveUndoEvent`）。

| | Data Tag | Drawing Label | Title Block Border | North Arrow |
| --- | --- | --- | --- | --- |
| `ResetObject` の後 | 変わらない（数 5→8） | 変わる（6→11） | 変わらない（21→40） | 変わる（2→3） |
| D（偽）の後 | 変わらない（5） | **変わる**（6） | 変わらない（21） | 変わる（2） |
| A の後 | 変わらない | **変わる** | 変わらない | 変わらない |
| A2 の後 | 変わらない | **変わる** | 変わらない | 変わらない |
| B の後 | 変わらない | **変わる** | 変わらない | 変わらない |

- 数は各時点の `FirstMemberObj` から数えた直下の図形の数。D 以降は作った直後の数に戻っていた。
- 書き出しの戻り値はどれも 0、PDF は 7.6 KB 前後。どの書き出しでもダイアログは出なかった。

**3 回目（本体 `d619ab6bbb35`。2 回目の図面のまま）**: シート `PR-0` に Drawing Label を作り
（この図面では 2 回目に作ってあるのでダイアログは出なかった）、書き出しの前にシートレイヤの
名前を変え（`SetObjectName`）、ラベルの中の文字（`GetTextChars`）を読んだ。

- ラベルの文字は作った直後から最後まで `名称未設定 3`・`縮尺: 1:1`・`1` で、シートの名前を
  変えても、どの書き出し（D・D2・A・B）の後でも変わらなかった。

**4〜7 回目（本体 `a3ac44278bb5` → `89f18c94139b` → `ea8c75b12387` → `4f7f0b098792`。
2026-12-05。VW 2026・macOS。ブリッジの `vw_run_probe` で毎回新規の空図面）**: 作る前に
`DefineCustomObject(<名前>, kCustomObjectPrefNever)` を呼び、シート `PR-1` に Drawing Label・
Title Block Border・Data Tag・North Arrow・Revision Marker を、シート `PR-2` に Drawing Label を
作った（7 回目の形。4 回目は `PR-2` 無し）。どれもダイアログは出なかった。

- 場合ごとに、Drawing Label の `Title` `Drawing` `Num Config` など文字に出る・題名や番号の
  パラメータと Revision Marker の `Revision` を `VWParametricObj::SetParamString` で
  `MK<場合><番号>` に書き換え（リセットはしない）、Title Block Border の `Grid Number Order` を
  反転し、`PR-1` を書き出した。書き出しの前後で、中の文字（入れ子まで `GetTextChars`）・
  `FirstMemberObj` のハンドル・直下の図形の数を読んだ。
- 最後に対照として、同じ書き換えの後に `ResetObject` を呼んだ。
- 4 回目は文字に出る値の拾い方が狭く（数字を除いた）、どのパラメータも選ばれなかった。
  5 回目から上の拾い方。6 回目に `PR-2` を、7 回目に E・Q を足した。

作った直後（7 回目）:

| もの | `kObjXPropResetBeforeExport` | 直下の数 | 中の文字 | パラメータの数 |
| --- | --- | --- | --- | --- |
| Drawing Label（`PR-1`） | yes | 6 | ` `・`縮尺: 1:1`・`1` | 39 |
| Title Block Border | yes | 21 | `1 2 3 3 2 1 A B B A` | 91 |
| Data Tag（何も指していない） | yes | 5 | （無し） | 62 |
| North Arrow | no | 2 | （無し） | 7 |
| Revision Marker | no | 3 | `1` | 5 |
| Drawing Label（`PR-2`） | yes | 6 | ` `・`縮尺: 1:1`・`1` | 39 |

7 回目の書き出しの後（`MK` は書き換えた値が文字に出たか、数は直下の図形の数。前はどの場合も
上の表の数。Drawing Label（`PR-1`）だけは前の場合で作り直された後の数 5 から）:

| 場合 | 3 つの更新 | 囲み方 | DL（`PR-1`） | 図枠 | データタグ | 北矢印 | 改訂 | DL（`PR-2`） |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| D | 偽 | 囲まない | 変わらず・6 | 21 | 5 | 2 | 3・`1` | 6 |
| E | 偽 | 自分のイベント・捨てる | 変わらず・6 | 21 | 5 | 2 | 3・`1` | 6 |
| P | `fResetPluginObjects` だけ真 | 囲まない | **`MKP1`**・5 | 21 | 5 | 2 | 3・`1` | 6 |
| Q | `fResetPluginObjects` だけ真 | 自分のイベント・捨てる | **`MKQ1`**・**9** | **40** | **8** | 2 | 3・`1` | 6 |
| A | 真 | 囲まない | **`MKA1`**・5 | 21 | 5 | 2 | 3・`1` | 6 |
| B | 真 | 自分のイベント・捨てる | **`MKB1`**・**9** | **40** | **8** | 2 | 3・`1` | 6 |
| 対照 `ResetObject` | — | （開いたイベントの中） | `MKR1`・9 | 40 | 8 | 3（ハンドル変わる） | `MKR5`・5 | `MKR6`・10 |

- Q・B の数は書き出しの直後（イベントを閉じる前）。`EndAndRemoveUndoEvent=yes` の後は
  DL 5・図枠 21・データタグ 5 に戻り、DL の文字は `MKQ1` / `MKB1` のまま。
- P・A・Q・B で DL（`PR-1`）の `FirstMemberObj` のハンドルが変わった。D・E では変わらない。
  図枠・データタグのハンドルはどの場合も（`ResetObject` でも）変わらなかった。
- 図枠の文字は `Grid Number Order` を反転しても、`ResetObject` の後も同じ並びだった。
- 書き出しの戻り値はどれも 0、PDF は 6.1〜6.5 KB。
- 4・5・6 回目も、それぞれにある場合で同じ結果（4 回目は文字の代わりにハンドルと数で、
  P・A・B で DL のハンドルが変わり、B の直後に DL 11・図枠 40・データタグ 8）。

## Windows（VW 2025。#334）

### 環境と手順

- VW 2025（30.8.0 build 841679）/ Windows 11 Pro 10.0.26300（ARM64 の仮想マシン。VW は x64 のエミュレーション。3D の描画は無い）。
  2026-12-04。VW 2026 はアクティベーションされていない。
- プローブ `export-sheet-pdf` を #332 のもの（PR #333 のコミット `fcf6df7`）から戻し、次を足した（PR #345）:
  - 書けないフォルダは `icacls "<dir>" /deny "%USERNAME%":(OI)(CI)(WD,AD)` で作り、終わったら `/remove:d` で外す
    （`std::filesystem::permissions` は Windows では読み取り専用の属性を付けるだけで、ファイルの作成を止めない）。
    拒んだ後にプローブ自身が `std::ofstream` で書けないことを確かめた（`書けるか=no`）。
  - S1 に日本語と数字の文字「構造用 垂木 軒高 工 2,685」を足した（ワイド文字の `L"\u…"` から `TXString` を作った。
    UTF-8 の `char*` から作ると、`ETXEncoding::eUTF8` を明示しても長さが 33 になり、PDF には「æ§‹…」の形の文字が出た）。
  - 後ろの図面: 前面にシートのある後ろの図面が無ければ、前面に「VwSdkProbes Back」を足して
    `%TEMP%\VwSdkProbes-export-pdf-back.vwx` へ保存し、次の実行の前に `Vectorworks2025.exe <そのパス>` で開いた。
  - 現在のレイヤを、保存する前・図面を切り替える前・終わる前に始めのデザインレイヤへ戻した（下の「落ちた記録」）。
- 2025 の SDK でビルドした本体（`probe-build` の `vw_year=2025`）を、ブリッジのスプールへ要求ファイルを直に置いて `vw_run_probe` で走らせた。
  最後まで走ったのは 6 回（本体 `cb801d773684`・`d5622cc7a760`・`5630c603b3e0` ×2・`66206a6e29d7`・`09a7846fd825`）。下の表は最後の回
  （`09a7846fd825`。前面は新規の空図面「名称未設定 4」、後ろは `VwSdkProbes-export-pdf-back.vwx`）。

### 設定の読み書き

- 既定の `GetOptions` は mac の回 3 と同じ並びで、`fOpenInViewer=yes` だけが違った（6 回の起動のどれも `yes`）。
- `SetOptions` の戻り値はどれも 0。`fResolution=150` の読み戻しは 150、戻すと 300。

### 名前の受け付けとまとめ方・範囲・失敗

| 場面 | 書き出す前の現在のレイヤ | `OpenPDFDocument` | `ExportPDFPages` | `ClosePDFDocument` | 後の現在のレイヤ | ファイル |
| --- | --- | --- | --- | --- | --- | --- |
| 現在 S1 ＋ 空 | S1 | 0 | 0（41 ms） | 0 | S1 | 27,231 バイト・1 頁・595×842 |
| 現在 S1 ＋ S2 の名前 | S1 | 0 | 0 | 0 | **S2** | 25,054・1 頁 |
| 現在 S2 ＋ S2 の名前 | S2 | 0 | 0 | 0 | S2 | 25,080・1 頁 |
| 無い名前 | S1 | 0 | **1**（0 ms） | 0 | S1 | 1,901・0 頁 |
| S1 と S2 を 1 つに | S1 → S2 | 0 | 0, 0 | 0 | S2 | 27,800・**2 頁** |
| 同じパスへ 2 回目 | S1 | 0 | 0 | 0 | S1 | 27,231 → 27,214。確認なし |
| 範囲 0 / 1 / 3 | S1 | 0 | 0 | 0 | S1 | 595×842 / 595×842 / **1214×963** |
| 開かずに | — | — | 1 | 1 | — | — |
| 無いフォルダ `missing\deeper\x.pdf` | S1 | 0 | 0 | 0 | S1 | 無い |
| **書けないフォルダ**（`icacls` の拒否） | S1 | **0** | 0 | 0 | S1 | **無い** |
| 前面から後ろの図面にだけあるシート「VwSdkProbes Back」の名前 | レイヤ-1 | 0 | **1** | 0 | レイヤ-1 | 1,917・0 頁 |

- 所要: `OpenPDFDocument` 24〜77 ms、`ExportPDFPages` 18〜62 ms、`ClosePDFDocument` 90〜235 ms（`ePDF_A2U` は 218〜235 ms）。
  起動後の最初の書き出しの `ExportPDFPages` は 3125・755・1093・500・302・394 ms だった（起動ごと）。
- `eCurrentView` の頁は、回によって 962×908・1140×904・1214×963（どれも用紙でなく画面の大きさ）。
- ISDK の `OpenPDFDocument(path)` は `false`（0 ms）。ファイルは無い。
- undo はどの段でも `no`。前面は各段で変わらなかった。

### 後ろの図面のシートの書き出し

後ろの図面（S1・S2・Back）を `SwitchToOpenFile` で前面にし、名前で書き出した。

| シート | `ExportPDFPages` | 後の現在のレイヤ | ファイル |
| --- | --- | --- | --- |
| S1 / S2 / Back を 1 枚ずつ | 0（42〜48 ms） | 書き出したシート | 27,210 / 25,071 / 25,354 バイト・1 頁 |
| 3 枚を 1 つに | 0, 0, 0 | Back | 28,708・3 頁 |
| `fSubsetFonts=false`（S1 / 3 枚） | 0 | — | 27,237 / 28,718 |
| `ePDF_A2U`（S1 / 3 枚） | 0 | — | 33,082 / 33,926。`%PDF-1.7` |
| `ePDF_A2U` ＋ `fSubsetFonts=false`（S1 / 3 枚） | 0 | — | 33,104 / 33,952 |

- `ePDF_A2U` の頁はオブジェクトストリームの中にあり、プローブの頁の数え方（`/Type /Page`）では 0 と出た。

### 書体と文字の取り出し

前面の `current-s1-empty.pdf` の Flate のストリームを PowerShell（`System.IO.Compression.DeflateStream`）で展開して読んだ。

- 書体の項目は 1 つ（`/BaseFont/AOZDRV+MS-Gothic`）。ToUnicode がある。
- ToUnicode（26 件）の漢字と数字: `1D53→69CB 構`・`3400→9020 造`・`23DD→7528 用`・`11B6→5782 垂`・`1B8C→6728 木`・`333A→8ED2 軒`・
  `39D7→9AD8 高`・`1564→5DE5 工`・`0014→0031 1`・`0015→0032 2`・`0018→0035 5`・`0019→0036 6`・`001B→0038 8`・`000F→002C ,`。
  康熙部首の符号位置（`2Fxx`）は無い。
- UTF-8 の `char*` から作った回（`5630c603b3e0`・`66206a6e29d7`）では、2 行目の文字の対応表が `00E6`・`00A7`・`2039`… の
  Latin の文字（38 件）で、漢字は無かった。

### 落ちた記録

この調査の間に VW は 6 回落ちた（どれも `0xc0000005`・フォールトのオフセット 0。イベントログの Application Error）。

| 回 | 直前まで（プローブのログの最後の行・操作） | 現在のレイヤ |
| --- | --- | --- |
| 1 | 呼び出しの中で `OpenDocumentPath(nullptr)` の後、後ろの図面へ `SwitchToOpenFile` | 前面は S1 |
| 2 | プローブは最後まで走り、ブリッジが応えた直後 | 前面は S1 |
| 3 | 2 で保存した図面（S1 が現在のレイヤ）を `Vectorworks2025.exe <P>` で開き、起動時の警告を閉じた直後 | 開いた図面は S1 |
| 4 | 後ろの図面へ `SwitchToOpenFile`（デザインレイヤへは保存の前だけ戻していた） | 前面は S1 |
| 5 | 最後に前面へ `SwitchToOpenFile` で戻るところ | 前面は S1（前面から後ろのシートの名前で書き出した後） |
| 6 | 画面で、現在のレイヤを S1 にした後に「ファイル」のメニューをクリック | S1（現在のレイヤを S1 にしただけでは落ちなかった） |

- 切り替える前・保存する前・終わる前にデザインレイヤへ戻した回（`5630c603b3e0` 以降の 4 回）は、どれも最後まで走り、落ちなかった。

## Windows（VW 2026。DirectX を有効にした VM。#345）

### 環境と手順

- VW 2026（31.6.0 build 872399）/ Windows 11 ARM64 の仮想マシン（VW は x64 のエミュレーション）。**VM の GPU を有効にした後**
  （`Red Hat VirtIO GPU 3D controller`。VW は `d3d10warp.dll` を読み込んでいない）。2026-12-06 01:30〜01:35 JST。
- プローブ `export-sheet-pdf`（PR #345 の `e305ae1`。本体 `e872be791bbc`）をブリッジのスプールから `vw_run_probe` で 1 回。前面は
  新規の空図面「名称未設定 7」。出力の根は `%TEMP%\VwSdkProbes-export-pdf\1796488230`。
- この回は後ろの図面の段が走らなかった: 前面を `%TEMP%\VwSdkProbes-export-pdf-back.vwx` へ保存するところで `GSError=50331649`
  （VW 2025 の回で作った同じパスのファイルが既にあった。既存のパスへの保存は通らない——
  [Documents](../Findings/Documents.md)）。後ろの図面の段は下の「後ろの図面のシートの書き出し・書体（VW 2026）」で回し直した。
- GUI の書き出しとパブリッシュは、同じ図面でコンピュータの操作（スクリーンショットとクリック）で行った。

### 設定の読み書き

- 既定の `GetOptions` は VW 2025 の Windows と同じ並び（`fOpenInViewer=yes`・`fResolution=300`・`fSubsetFonts=yes`・
  `fOpacityForTransferModes=50`・更新の 3 つは `yes`）。`SetOptions` の戻り値はどれも 0。`fResolution=150` の読み戻しは 150。

### 名前の受け付けとまとめ方・範囲・失敗

| 場面 | 書き出す前の現在のレイヤ | `OpenPDFDocument` | `ExportPDFPages` | `ClosePDFDocument` | 後の現在のレイヤ | ファイル |
| --- | --- | --- | --- | --- | --- | --- |
| 現在 S1 ＋ 空 | S1 | 0 | 0（**2867 ms**。起動後の最初） | 0 | S1 | 27,225 バイト・1 頁・595×842 |
| 現在 S1 ＋ S2 の名前 | S1 | 0 | 0（108 ms） | 0 | **S1** | 25,054・1 頁 |
| 現在 S2 ＋ S2 の名前 | S2 | 0 | 0 | 0 | S2 | 25,079・1 頁 |
| 無い名前 | S1 | 0 | **1**（0 ms） | 0 | S1 | 1,901・0 頁 |
| S1 と S2 を 1 つに | S1 → S2 | 0 | 0（40 ms）, 0（8 ms） | 0 | S2 | 27,804・**2 頁** |
| 同じパスへ 2 回目 | S1 | 0 | 0 | 0 | S1 | 27,225 → 27,215。確認なし |
| 範囲 0 / 1 / 3 | S1 | 0 | 0 | 0 | S1 | 595×842 / 595×842 / **657×870** |
| 開かずに | — | — | 1 | 1 | — | — |
| 無いフォルダ `missing\deeper\x.pdf` | S1 | 0 | 0 | 0 | S1 | 無い |
| **書けないフォルダ**（`icacls` の拒否。自分で書けるか=no） | S1 | **1**（7 ms） | **1** | **1** | S1 | 無い |

- 所要: `OpenPDFDocument` 18〜243 ms（最初の 243 ms 以外は 18〜67 ms）、`ClosePDFDocument` 20〜172 ms。
- ISDK の `OpenPDFDocument(path)` は `false`（2 ms）。ファイルは無い。
- undo はどの段でも `no`。前面は各段で変わらなかった。

### GUI の「PDF の取り出し」との比較

- アクティブレイヤを S1 にし（レイヤのポップアップ）、「ファイル › 取り出す › PDF の取り出し…」。ダイアログの既定は
  形式 PDF・解像度 300・「画面解像度で模様を取り出す」オン・サブセットフォント オン・グレイ 69%・リンクを PDF ハイパーリンクとして
  取り出す オン・範囲「印刷可能領域全体を 1 ページとして取り出す」・更新の 3 つ オン・「デフォルトのビューアで PDF を開く」オン
  （目視）。最後の 1 つだけ切って `gui-s1.pdf`（27,206 バイト）へ取り出した。メニューを開いても落ちなかった。
- プローブの `current-s1-empty.pdf`（2 回目の書き出し。27,215 バイト）と比べた（Flate のストリームを展開して並べ、
  `Windows.Data.Pdf` で幅 2400 px に描いて画素を比べた）:
  - 頁 1・MediaBox 595×842 は同じ。Creator / Producer はどちらも Vectorworks。
  - 頁の本文（展開して 616 文字）・Type0 / CIDFontType2 の項目・Outlines は同一。
  - 違うのは書体のサブセット名（`XPEHVV` / `XVOBEV`）、書体のストリーム（36 バイト）、XMP のメタデータ。
  - **描いた画素の差は 0**（インクの画素 12,989）。
- GUI の書き出しの後の編集メニューは「取り消し」（名前なし）・「再実行: PDF取り出し...」と出た（目視）。

### パブリッシュとの比較

- 「ファイル › パブリッシュ…」で S1（#1）・S2（#2）を足し、ファイルの取り出しのオプションは既定（「別々のファイル」オフ・
  「各ファイル形式ごとにフォルダを作成」オン・ログ オン）。「セットを保存しますか」は「いいえ」、保存先 `pub-both.pdf` →
  「正常にパブリッシュされた項目: 2/2」（目視）。`Publish Log.txt` ができ、PDF はサブフォルダではなく選んだフォルダの直下にできた。
- プローブの `both.pdf`（27,804 バイト）と `pub-both.pdf`（27,836 バイト）: 2 頁、MediaBox 同じ、本文のハッシュ同じ、書体の
  サブセット名だけ違う。**描いた画素の差は 0 / 0**（インクの画素 12,989 / 4,367）。
- パブリッシュの後、アクティブレイヤは S2 になっていた。

### 後ろの図面のシートの書き出し・書体（VW 2026）

同じ起動で 2 回走らせ直した（02:09〜02:12 JST）。1 回目の前に、VW 2025 の回で作った `VwSdkProbes-export-pdf-back.vwx` を消した。
1 回目は前面に「VwSdkProbes Back」を足して同じパスへ保存した（`GSError=0`）。保存した図面は開いたまま後ろに残り（外から
`Vectorworks2026.exe <P>` で開こうとすると「このファイルは現在、…で使用中です。新しい名前でファイルのコピーを開きますか?」が
出たので「いいえ」）、2 回目は新規の前面（「名称未設定 32」）とその図面の 2 枚で走った。

- 2 回目の前面の段は 1 回目と同じ結果（書けないフォルダは 3 つとも `1`、S2 の名前で書き出した後も現在のレイヤは S1）。
  範囲 3 の頁は 702×930（画面の大きさ。1 回目は 657×870）。
- 前面から後ろの図面にだけあるシート「VwSdkProbes Back」の名前: `ExportPDFPages` が `1`、1,917 バイト・0 頁、
  現在のレイヤは `レイヤ-1` のまま。

後ろの図面（S1・S2・Back）を `SwitchToOpenFile` で前面にし、名前で書き出した。現在のレイヤは `レイヤ-1`（デザインレイヤ）。

| シート | `ExportPDFPages` | 後の現在のレイヤ | ファイル |
| --- | --- | --- | --- |
| S1 / S2 / Back を 1 枚ずつ | 0（94〜119 ms） | **`レイヤ-1` のまま** | 27,222 / 25,070 / 25,354 バイト・1 頁 |
| 3 枚を 1 つに | 0, 0, 0 | `レイヤ-1` | 28,816・3 頁 |
| `fSubsetFonts=false`（S1 / 3 枚） | 0 | — | 27,248 / 28,820 |
| `ePDF_A2U`（S1 / 3 枚） | 0 | — | 33,144 / 34,081。`%PDF-1.7`。`ClosePDFDocument` 1549 / 523 ms |
| `ePDF_A2U` ＋ `fSubsetFonts=false`（S1 / 3 枚） | 0 | — | 33,172 / 34,103 |

- `SwitchToOpenFile` で前面・後ろを行き来しても落ちなかった（現在のレイヤはどちらもデザインレイヤ）。
- `VwSdkProbes S1.pdf` の書体は `CBVZOV+MS-Gothic` の 1 つ。ToUnicode の漢字と数字は VW 2025 の回と同じ対応
  （`1D53→69CB 構`・`3400→9020 造`・`23DD→7528 用`・`11B6→5782 垂`・`1B8C→6728 木`・`333A→8ED2 軒`・`39D7→9AD8 高`・
  `1564→5DE5 工`・`0014→0031 1`・`0015→0032 2`・`0018→0035 5`・`0019→0036 6`・`001B→0038 8`・`000F→002C ,`）。
- VW は 3 回とも落ちなかった。

## Windows（VW 2025。GPU を有効にした後に測り直した。#345）

- VW 2025（30.8.0 build 841679）/ 上の VW 2026 の回と同じ VM（**GPU を有効にした後**。VW 2025 は `d3d10warp.dll` を読み込んでいない）。
  2026-12-06 06:47〜06:49 JST。上の「Windows（VW 2025。#334）」の最後の回と**同じ本体** `09a7846fd825`（プローブは `b4f1d8b`。
  上の VW 2026 の回の `e305ae1` とプローブの中身は同じ）。
- ブリッジのスプールから `vw_run_probe`（新規の空図面）で 2 回続けて走らせた（1 回の起動。前面は「名称未設定 1」「名称未設定 2」）。
  出力の根は `%TEMP%\VwSdkProbes-export-pdf\1796507258` と `…\1796507321`。どちらも後ろにシートのある図面が無く、後ろの図面の段は走らなかった。
- 書けないフォルダは同じ `icacls` の拒否で作り、プローブが `read-only に自分で書けるか=no` を 2 回とも出した。
- 既定の `GetOptions` は `fOpenInViewer=yes`（2 回とも）。ほかの既定値と `SetOptions` の読み戻しは上の VW 2025 の回と同じ。

| 場面 | 書き出す前の現在のレイヤ | `OpenPDFDocument` | `ExportPDFPages` | `ClosePDFDocument` | 後の現在のレイヤ | ファイル（1 回目 / 2 回目） |
| --- | --- | --- | --- | --- | --- | --- |
| 現在 S1 ＋ 空 | S1 | 0 | 0（902 / 56 ms） | 0 | S1 | 27,227 / 27,226 バイト・1 頁・595×842 |
| 現在 S1 ＋ S2 の名前 | S1 | 0 | 0 | 0 | **S2**（2 回とも） | 25,054 / 25,053・1 頁 |
| 現在 S2 ＋ S2 の名前 | S2 | 0 | 0 | 0 | S2 | 25,081 / 25,077・1 頁 |
| 無い名前 | S1 | 0 | **1**（0 ms） | 0 | S1 | 1,901・0 頁 |
| S1 と S2 を 1 つに | S1 → S2 | 0 | 0, 0 | 0 | S2 | 27,804 / 27,802・2 頁 |
| 同じパスへ 2 回目 | S1 | 0 | 0 | 0 | S1 | 27,214 / 27,213。確認なし |
| 範囲 0 / 1 / 3 | S1 | 0 | 0 | 0 | S1 | 595×842 / 595×842 / 1603×916 |
| 開かずに | — | — | 1 | 1 | — | — |
| 無いフォルダ `missing\deeper\x.pdf` | S1 | 0 | 0 | 0 | S1 | 無い |
| **書けないフォルダ**（`icacls` の拒否） | S1 | **1**（3 / 4 ms） | **1** | **1** | S1 | 無い |

- 所要: `OpenPDFDocument` 27〜79 ms（1 回目の最初だけ 539 ms）、`ExportPDFPages` 31〜92 ms（1 回目の最初の 2 つは 902・1103 ms）、
  `ClosePDFDocument` 105〜167 ms。
- ISDK の `OpenPDFDocument(path)` は `false`。undo はどの段でも `no`。
- VW は落ちなかった。

## Windows（VW 2026。取り消しの段・図面の更新・保存が必要になる呼び出し。#334）

### 環境と手順

- VW 2026（31.6.0 build 872399）/ Windows 11 ARM64 の仮想マシン（VW は x64 のエミュレーション）。GPU を有効にした後
  （上の「Windows（VW 2026。DirectX を有効にした VM。#345）」と同じ VM）。2026-12-06 07:48〜08:42 JST。
- プローブ `export-pdf-undo`・`export-pdf-vp-update`・`export-pdf-pio-reset` は mac の回（#349・#353）のものを PR #361 に戻し、
  `export-pdf-dirty` を足した。本体のビルド ID は `45a87e6a32fa`（前の 3 つの 1 回目）と `b6b3e847306b`（`export-pdf-vp-update` の
  繰り返し・GUI の比較・`export-pdf-dirty`）。プローブは役目を終えたので消してある。
- ブリッジのスプールへ要求ファイルを直に置いて `vw_run_probe` で走らせた。**保存させたくない回**（`export-pdf-vp-update` の
  5・7 回目と `export-pdf-dirty` の 2 回目以降）は、メニュー「SDK 実機プローブ…」から走らせた（作業画面のツールメニューへ足した）。
- **保存が必要な状態の見方（Windows）**: この Windows の VW 2026 では、タイトルバーにもタブにも編集済みの印が出ない（目視）。
  代わりに、走らせた後に Ctrl+S を押し、図面のファイルの更新時刻が変わったかで見た。変わらないときは
  ステータスに「保存する変更はありません」と出た。Ctrl+S で保存されるので、次の段は保存した直後の状態から始まる。

### 取り消しの履歴に積む段（`export-pdf-undo`）

上の「取り消しの履歴に積む段」と同じ手順・同じ場合（新規の空図面。1 回）。

| 場合 | 段 | 取り消しのたびの現在のレイヤ |
| --- | --- | --- |
| A | 2 | S1 → S3 → レイヤ-1 |
| B | 2 | S2 → S2 → レイヤ-1 |
| C | 0 | レイヤ-1 |
| D | 0 | レイヤ-1 |
| H | 1 | S1 → レイヤ-1 |
| I | 2 | S1 → S3 → レイヤ-1 |
| E | 3 | レイヤ-1 → S1 → レイヤ-1 → レイヤ-1 |
| F | 0 | レイヤ-1 |
| G | 1 | レイヤ-1 → レイヤ-1 |

- 各呼び出しの戻り値は 0、PDF はできた（`file=yes`）、書き出しの間と直後の現在のレイヤは書き出す前のまま、レイヤの数は 4 のまま。
- `IsCurrentlyBuildingAnUndoEvent()`: A〜D・H・I は前後とも `no`。E は `SetProgramVariable(varUndoViewChanges, false)=yes`
  （読み戻すと `false`）の後に `yes`、`ExportPDFPages` の後に `no`、元に戻した後に再び `yes`。F・G は開いてから閉じるまで `yes`。
- やり直し: R0 は戻った、R3・R1・R2 は戻らない（`DoMenuName("Redo", 0)` はどれも 0）。

### 書き出しが図面の中身を更新するか（`export-pdf-vp-update`）

上の「書き出しが図面の中身を更新するか」と同じ手順。2 回目（測る）は 3 回走らせ（新規の図面で 1 回目から）、どれも同じ結果。

| 場合 | 書き出す前（外接・dirty・ws） | `ExportPDFPages` の後 | 段 | 目印を取り消した後 |
| --- | --- | --- | --- | --- |
| A | T1000 R1000・no・1 | **T1000 R4000・no・2** | 1 | R4000・yes・2 |
| B | R4000・yes・2 | **T2500 R7000・no・3** | 0 | R7000・yes・3 |
| C | R7000・yes・3 | **T4000 R10000・no・4** | 1 | R10000・yes・4 |
| D | R10000・yes・4 | R10000・yes・4 | 0 | R10000・yes・4 |
| E | R10000・yes・4 | R10000・yes・4 | 0 | R10000・yes・4 |

- A の取り消し 1 回目で現在のレイヤがシート（`VwSdkProbes VU sheet`）になった。C の取り消し 1 回目ではデザインレイヤのまま。
- PDF の大きさ: A 2,708・B 2,733・C 2,753・D 2,753・E 2,753 バイト（D・E は C と同じ大きさ。画像には描いていない）。
- 3 回目（読む）: R10000・dirty=yes・ws=4。
- 4〜7 回目:

| 回 | 走らせ方 | 後の状態（外接の右端・dirty・ws） | 保存が必要か（Ctrl+S） |
| --- | --- | --- | --- |
| 4 | ブリッジ（後で保存） | R10000・yes・4（目印を x=18000 に足した） | （保存された） |
| 5 | メニュー | `ExportPDFPages` の前 R10000・yes・4 → 後 **R19000・no・2**。`EndAndRemoveUndoEvent=yes` | **必要（ファイルが書き換わった）** |
| 6 | ブリッジ（後で保存） | R19000・no・2 | （保存された） |
| 7 | メニュー | 前後とも R19000・no・2。`EndAndRemoveUndoEvent=yes` | **必要** |

### GUI の「PDF の取り出し」（コンピュータの操作で見た）

`export-pdf-vp-update` の 2 回目の後の図面（キャッシュは C の目印を含み dirty=yes・ws=4。図面の実際は原点の押し出し 1 つ）で:

1. 現在のレイヤを `VwSdkProbes VU sheet` にした。ビューポートの枠は赤い斜線で描かれていた。
2. 「ファイル › 取り出す › PDF の取り出し…」。更新の 3 つはオン（既定）のまま、「デフォルトのビューアで PDF を開く」だけ外して
   `gui-win-vp.pdf` へ取り出した（2,694 バイト）。ステータスにビューポートの更新が出て、赤い斜線は消えた。
3. ブリッジから読む: **R1000・dirty=no・ws=1**。
4. 「編集」メニューは「取り消し」「やり直し」「再実行: PDF取り出し...」。「取り消し」を 1 回: ステータスバーに
   「**取り消し: PDFの取り出し**」。読むと **R1000・dirty=no・ws=1 のまま**。

### プラグインオブジェクト（`export-pdf-pio-reset`）

上の 7 回目の形（`DefineCustomObject(<名前>, kCustomObjectPrefNever)` の後に作る）で 1 回（新規の空図面）。ダイアログは出なかった。

- 作った直後の `kObjXPropResetBeforeExport`・直下の数・中の文字・パラメータの数は、上の「作った直後（7 回目）」の表と同じ。
- 書き出しの後は、上の 7 回目の表と同じ: D・E は変わらず、P・Q・A・B で Drawing Label（`PR-1`）の文字が `MK<場合>1` になり
  ハンドルが変わった。Q・B の直後は DL 9・図枠 40・データタグ 8、`EndAndRemoveUndoEvent=yes` の後は 5・21・5
  （DL の文字は書き換えたまま）。North Arrow・Revision Marker・`PR-2` の Drawing Label はどの場合も変わらなかった。対照の
  `ResetObject` も同じ。
- 書き出しの戻り値はどれも 0、PDF は D 25,321・E 25,322・P 25,552・Q 25,577・A 25,458・B 25,458 バイト。

### 保存が必要になる呼び出し（`export-pdf-dirty`）

- 1 回目（ブリッジ・新規の空図面）: シートレイヤ `VwSdkProbes DT sheet` を作って四角を 1 つ置き、現在のレイヤを元の
  デザインレイヤに戻した（ブリッジが保存）。
- 2 回目以降（メニューから）: 一時フォルダのファイルで覚えた段を 1 つだけ行い、Ctrl+S で見た。書き出しの設定は
  `fOpenInViewer=false`、書き出すのは `VwSdkProbes DT sheet`（現在のレイヤはデザインレイヤ）。

| 段 | すること | 保存が必要か |
| --- | --- | --- |
| 1 | 何もしない（メニューから走らせることの対照） | 不要（2 回） |
| 2 | `GetOptions` → `SetOptions`（同じ値）→ `SetOptions`（元の値） | 不要 |
| 3 | `SetUndoMethod(kUndoSwapObjects)` → `NameUndoEvent` → `EndAndRemoveUndoEvent`（書き出さない） | **必要**（2 回） |
| 4 | `OpenPDFDocument` → `ClosePDFDocument`（頁を書かない） | 不要 |
| 5 | `OpenPDFDocument` → `ExportPDFPages(シート)` → `ClosePDFDocument`（囲まない。更新の 3 つは真） | **必要** |
| 6 | 5 を更新の 3 つを偽にして | **必要** |
| 7 | 5 を自分のイベント（`kUndoSwapObjects`）で囲み `EndAndRemoveUndoEvent` で捨てる | **必要** |
| 8 | 7 を更新の 3 つを偽にして | **必要** |

- 3・7・8 の `EndAndRemoveUndoEvent` はどれも `yes`。各段の戻り値は 0。
- 「不要」の段では Ctrl+S でファイルの更新時刻が変わらず「保存する変更はありません」と出た。「必要」の段では更新時刻が変わった。
- mac の同じ切り分けは下の「mac（保存が必要になる呼び出し。#362）」。

## mac（保存が必要になる呼び出し。#362）

- VW 2026 / macOS（UTM の仮想マシン）。2026-12-06。プローブ `export-pdf-dirty`（上の Windows の回と同じもの。PR #364 に
  戻した。役目を終えたので消してある）。本体のビルド ID は `fc557609d94b`。
- 手順は上の Windows の回と同じ。1 回目はブリッジ（図面は `bridge-1796563253-1.vwx` に保存された。22:20:53・35,494 バイト）、
  2 回目以降はメニューから 1 段ずつ走らせ、そのたびに「ファイル › 保存」（Cmd+S と同じ）で保存して図面のファイルの更新時刻と大きさを見た。

| 段 | すること | 保存の後のファイル | 保存が必要か |
| --- | --- | --- | --- |
| 1 | 何もしない | 変わらない | 不要 |
| 2 | `GetOptions` → `SetOptions` ×2 | 変わらない | 不要 |
| 3 | `SetUndoMethod` → `NameUndoEvent` → `EndAndRemoveUndoEvent`（書き出さない） | 22:21:56・49,970 バイト | **必要** |
| 4 | `OpenPDFDocument` → `ClosePDFDocument`（頁を書かない） | 変わらない | 不要 |
| 5 | `OpenPDFDocument` → `ExportPDFPages(シート)` → `ClosePDFDocument`（囲まない） | 22:22:22・49,712 バイト | **必要** |
| 6 | 5 を更新の 3 つを偽にして | 22:22:34・49,849 バイト | **必要** |
| 7 | 5 を自分のイベントで囲み `EndAndRemoveUndoEvent` で捨てる | 22:22:46・49,852 バイト | **必要** |
| 8 | 7 を更新の 3 つを偽にして | 22:22:58・49,853 バイト | **必要** |

- 各呼び出しの戻り値は 0。3・7・8 の `EndAndRemoveUndoEvent` は `yes`。PDF は 4 が 1,881 バイト（頁なし）、5〜8 が 2,478 バイト。
  プローブの前後の `IsCurrentlyBuildingAnUndoEvent()` はどの段も `no`。
- 「不要」の段で保存しても、「保存する変更はありません」に当たる表示は出なかった（ファイルが変わらないだけ）。
