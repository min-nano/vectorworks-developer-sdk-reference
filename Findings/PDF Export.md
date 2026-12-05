# PDF の書き出し（`IExportPDF`）

シートレイヤを、ダイアログを出さずにプラグインから PDF へ書き出す話
（[issue #332](https://github.com/min-nano/vectorworks-developer-sdk-reference/issues/332)）。
VW 2026 の macOS（Apple Silicon）で確認し、VW 2025 と VW 2026 の Windows でも同じ並びが通ることを確かめた（違いは下の
「Windows（VW 2025）での違い」。[issue #334](https://github.com/min-nano/vectorworks-developer-sdk-reference/issues/334)）。
手順・ログ・比べた結果は [計測記録](../Metrics/PDF%20Export.md)。

どれも実機確認プラグインのブリッジの受け付け（OS タイマーの刻み。
[Timers and Notifications](Timers%20and%20Notifications.md)）から呼んだ結果である。

## 結論

| 問い | 答え |
| --- | --- |
| ダイアログを出さずに書き出せるか | **できる。** `VectorWorks::Filing::IExportPDF` の `OpenPDFDocument` → `ExportPDFPages` → `ClosePDFDocument` で、どの段でもダイアログは出なかった |
| どのシートを書き出すかをどう指定するか | **`ExportPDFPages(name)` にシートレイヤの名前を渡す。** 現在のレイヤに依らず、名前のシートが出る。空の名前は現在のレイヤを出す |
| 1 つの PDF に何枚入れられるか | **開いてから閉じるまでに `ExportPDFPages` を呼んだ数だけ**、呼んだ順に頁が並ぶ（12 枚で確かめた） |
| GUI の「PDF の取り出し」・パブリッシュと同じものが出るか | **同じ。** 同じ計算機・同じ設定で、GUI の「PDF の取り出し」（1 枚）・パブリッシュ（12 枚）の PDF と画素単位で一致し、取り出した文字も同じだった。別の計算機で作った PDF とは書体の分だけ違う（下記「出力」） |
| パブリッシュのセットは使えるか | **使えない（作れない）。** `IPublish` にあるのはセットの一覧と書き出しだけで、セットを作る・項目を足す・設定を変える口は無い【ヘッダ根拠】 |
| ISDK の `OpenPDFDocument(path)` の並びは使えるか | **使えない。** 設定のダイアログ（`AcquireExportPDFSettingsAndLocation`）を先に出していないと `OpenPDFDocument` が `false` を返し、ファイルもできない |
| 前面でない図面のシートを書き出せるか | **前面にしてからなら書き出せる。** 前面の図面から後ろの図面のシートの名前を渡すと、無い名前と同じく失敗する |
| 書き終わるのはいつか | **`ClosePDFDocument` から戻った時点。** 戻った直後と 2 秒後でファイルの大きさと更新時刻は変わらなかった |
| 図面に跡が残るか | **【訂正】取り消しの履歴に「画面移動」の段が残る**——現在のレイヤと違うシートを `ExportPDFPages` で書き出すたびに 1 段（同じシートを 2 度でも 2 段）。図面の中身・現在のレイヤは変わらない。**自分の undo イベントで囲んで `EndAndRemoveUndoEvent` で捨てれば段は残らない**（下記「取り消しの履歴」）。#332 では undo の記録が開かれているかしか見ておらず、段が増えたことを見落としていた |
| 図面の中身を変えるか | **変える。** 更新の設定（`fUpdateViewports` / `fRecalculateWorksheets`）が真（既定）なら、`ExportPDFPages` が古いビューポートを描き直し、ワークシートを再計算する。**この変更は取り消しの段にならず、取り消しでも戻らない**。GUI の「PDF の取り出し」も同じ。`fResetPluginObjects` が真なら、書き出すシートの上の「書き出し前にリセットする」プラグインオブジェクト（図面ラベル・図枠・データタグ）も作り直す。偽にすれば変えないが、PDF には古いままの絵・値が出る（下記「図面の中身の更新」） |

## 呼び方

```cpp
#include "Interfaces/VectorWorks/Filing/IExportPDF.h"
using namespace VectorWorks::Filing;

IExportPDFPtr pdf(IID_ExportPDF);
SExportPDFOptions saved;
pdf->GetOptions(saved);

SExportPDFOptions opts = saved;
opts.fOpenInViewer = false;              // 保存される設定。既定がオンのことがある
opts.fExportRangeKind = SExportPDFOptions::eWholeAreaAsOnePage;
pdf->SetOptions(opts);

IFileIdentifierPtr file(IID_FileIdentifier);
file->Set(TXString(pathUtf8));
if (VCOM_SUCCEEDED(pdf->OpenPDFDocument(file)))
{
    for (const TXString& sheet : sheetNames)
        pdf->ExportPDFPages(sheet);      // 失敗（無い名前）は 1 を返す
    pdf->ClosePDFDocument();             // ここで書き終わる
}
pdf->SetOptions(saved);                  // 人の設定を戻す
// 戻り値だけで成否を決めない。ファイルがあるか・頁の数を確かめる（下記「失敗の見え方」）
```

- 対象の図面は前面にしておく（`SwitchToOpenFile`）。書き出した後に元の前面へ戻す。
  シートレイヤの名前の列挙は [Layers and Stories](Layers%20and%20Stories.md)、図面の切り替えは
  [Documents](Documents.md)。

## 取り消しの履歴

（[issue #348](https://github.com/min-nano/vectorworks-developer-sdk-reference/issues/348)。
[実測](../Metrics/PDF%20Export.md#取り消しの履歴に積む段)）

- **段を積むのは `ExportPDFPages` で、数は「現在のレイヤと違うシートを渡した回数」。**
  現在のレイヤがデザインレイヤで S3・S1 を書き出すと 2 段、S2 を 2 度でも 2 段、S3 が現在の
  ときに S3・S1 なら 1 段、`OpenPDFDocument` → `ClosePDFDocument` だけなら 0 段。
  書き出しの間も直後も `GetCurrentLayer` は書き出す前のままなのに、**内部では頁ごとに
  シートへ画面を移していて、その移動が段として残る**。取り消すと現在のレイヤが書き出した
  シートを逆順にたどり（S1 → S3）、最後に元のレイヤへ戻る。
- GUI での表示名は「取り消し: 画面移動」（人が GUI で見た。パブリッシュの後にも同じ段が
  残っていた）。
- **GUI の「PDF の取り出し」も段を 1 つ残す——表示名は「PDF の取り出し」**（コンピュータの
  操作で見た）。書き出したのは現在のレイヤのシートで、API なら 0 段になる場面でも残った
  （GUI の書き出しは、それ自体を 1 つの操作として履歴に積むと見える【推定】）。GUI の
  ダイアログは現在のレイヤしか取り出せないので、「画面移動」が積まれる場面（現在でないシート）
  は起きない。**GUI も何も残さないわけではない**ので、GUI に揃えるなら 1 段にまとめる
  （下記の `kUndoOnlyViewChange`）のも筋が通る。
- **SDK からは段が増えたことを読み取れない。** 書き出しの前後とも
  `IsCurrentlyBuildingAnUndoEvent()=no` で、現在のレイヤも変わらない。
- **`fUpdateViewports` では変わらない**（`false` にしても 2 段）。

### 段を残さずに書き出す

**自分の undo イベントで書き出しを囲み、`EndAndRemoveUndoEvent` で捨てる。** 段は 0 になり、
PDF はでき、それより前の取り消しの履歴はそのまま残る（書き出しの直前の段が、取り消し
1 回で戻った）。

```cpp
gSDK->SetUndoMethod(kUndoSwapObjects);
gSDK->NameUndoEvent("Export PDF");          // GUI には出ない（捨てるので）
// OpenPDFDocument → ExportPDFPages ×n → ClosePDFDocument（上の「呼び方」）
gSDK->EndAndRemoveUndoEvent();
```

- 囲む前に `IsCurrentlyBuildingAnUndoEvent()` を見る。既に開いているイベント（利用者や
  別の処理のもの）の中で書き出すなら、それを捨てるわけにはいかない
  （[Undo](Undo.md)の作法）。
- **やり直しの履歴は消える。** 利用者が取り消した直後に書き出すと、その「やり直し」は
  できなくなる。ただしこれは囲み方のせいではなく、**囲まずに書き出しても、自分の
  イベントを開いて捨てるだけ（書き出さない）でも消える**。やり直しの履歴を残して書き出す
  手段は見つかっていない。
- **古いビューポート・ワークシートの更新は、捨てても失われない**（更新はもともと段に
  ならない。下記「[図面の中身の更新](#図面の中身の更新)」）。ただし図面は保存が必要な状態になる。
- `kUndoOnlyViewChange` で囲んで `EndUndoEvent` で閉じると、段は **1 段にまとまる**
  （頁の数に依らない）。残してよい・残したいときはこちら。

### 効かない手段

- **環境設定の「ビューの変更を取り消す」（`varUndoViewChanges`）を書き出す間だけ偽にする
  のは逆効果**——段は 2 から 3 に増えた。`SetProgramVariable(varUndoViewChanges, …)` は値を
  変える（読み戻せる。戻せば元の値になる）が、**呼んだ後に undo イベントが開いた状態
  （`IsCurrentlyBuildingAnUndoEvent()=yes`）を残す**ので、それ自体が段になる。

## 図面の中身の更新

（[issue #352](https://github.com/min-nano/vectorworks-developer-sdk-reference/issues/352)。
[実測](../Metrics/PDF%20Export.md#書き出しが図面の中身を更新するか)）

- **更新の設定が真なら、`ExportPDFPages` が古いビューポートとワークシートを新しくする。**
  キャッシュが描き直され（`IsDirty()` は `no` に）、ワークシートは自動の再計算を切っていても
  再計算される。PDF にも新しい絵が出る。変わるのは `ExportPDFPages` の中で、
  `OpenPDFDocument` の時点では変わらない。
- **その変更は取り消しの段にならず、取り消しても戻らない。** 囲まない・自分のイベントで囲んで
  `EndAndRemoveUndoEvent` で捨てる・`kUndoOnlyViewChange` で 1 段にまとめる、のどれでも同じで、
  段の数は[上の「取り消しの履歴」](#取り消しの履歴)のとおり（更新の分は増えない）。
  まとめた 1 段を取り消しても、ビューポートとワークシートは更新後のまま。
  - 更新された後に、ビューポートが写す図形を取り消すと、キャッシュは更新後の絵のまま
    `IsDirty()` が `yes` に戻る（ビューポートは古い扱いに戻り、次の更新を待つ）。
    つまり**捨てても失われるものは無い**——更新は「図面に合わせて描き直す」もので、
    取り消しの対象になる利用者の変更ではない。
- **GUI の「PDF の取り出し」も同じ。** 既定（更新の 3 つはオン）で、古いビューポートと
  ワークシートを新しくし、残る段は「PDF の取り出し」の 1 つで、それを取り消しても更新は
  戻らない（コンピュータの操作で見た）。古いビューポートの赤い斜線の枠は取り出した後に消えた。
- **偽にすると図面は変わらないが、PDF には古い絵・値が出る。** キャッシュがそのまま出るので、
  **図面からもう消した図形がビューポートの絵に残って PDF に写る**ことがある（実測で、
  取り消して消えた目印が写った）。
- **保存が必要な状態（ウインドウの編集済みの印）になる。** 自分のイベントで囲んで
  `EndAndRemoveUndoEvent` で捨てる書き出しの後、保存した直後の図面に印が付いた。
  **ビューポートが古くなくても付いた**ので、更新のせいではなく、この書き出し方そのもので
  付く。SDK にはこの状態を読む関数が無い（`MarkCurrentDocChanged` で付けることだけできる）ので、
  mac では窓の印を、Windows では Ctrl+S で保存されるか（下記）を見た。
  - **付けるのは undo イベントを閉じることと、`ExportPDFPages` そのもの。** Windows（VW 2026）で 1 段ずつ切り分けた
    （[実測](../Metrics/PDF%20Export.md#保存が必要になる呼び出しexport-pdf-dirty)）。
    - **付いた**: 空の undo イベントを開いて `EndAndRemoveUndoEvent` で捨てるだけ（書き出さない）。
      現在のレイヤと違うシートを `ExportPDFPages` で書き出すこと（囲まなくても、更新の 3 つが偽でも）。
    - **付かなかった**: `SetOptions`。`OpenPDFDocument` → `ClosePDFDocument`（頁を書かない）。
  - だから**捨てる囲み方でも囲まない書き出しでも、書き出せば保存が必要になる**。避ける手は見つかっていない。
    [Documents](Documents.md#実測-正解閉じるで保存の確認が出るかと突き合わせた)の「undo イベント付きの変更で変更ありになる」と
    同じ形で、囲まない書き出しは「画面移動」の段が、捨てる囲み方は捨てたイベントがそれに当たる【推定】。
  - mac での切り分けは [issue #362](https://github.com/min-nano/vectorworks-developer-sdk-reference/issues/362)。
    mac でも同じと見ている【推定】。
- **`fResetPluginObjects` が真なら、`ExportPDFPages` は書き出すシートの上の
  「書き出し前にリセットする」プラグインオブジェクトを作り直す**
  （[実測](../Metrics/PDF%20Export.md#プラグインオブジェクトfresetpluginobjects)）。
  - 対象は `kObjXPropResetBeforeExport`（MiniCadHookIntf.h:320）が `yes` のもの
    （Drawing Label・Title Block Border・Data Tag）。`no` のもの（North Arrow・Revision Marker）は
    作り直さない。**書き出さないシートの上のものも作り直さない。**
  - パラメータをリセットせずに書き換えて（`VWParametricObj::SetParamString`）書き出すと、
    Drawing Label の文字が新しい値になった。3 つの更新のうち `fResetPluginObjects` だけを
    真にしても同じで、3 つとも偽なら変わらない。
  - **ビューポートと同じく取り消しでは戻らない**——自分のイベントで囲んで
    `EndAndRemoveUndoEvent` で捨てても、作り直した後の中身のまま。
  - 言い換えると、**`ResetObject` を呼ばずに書き換えたまま放ってあるパラメータは、書き出しで
    図面に反映される**。利用者の変更を消すものではない（パラメータの値どおりに描き直すだけ）。
- **既定のプラグインオブジェクトを `CreateCustomObject` で作るなら、先に
  `DefineCustomObject(<名前>, kCustomObjectPrefNever)` を呼ぶ。** 呼ばないと、その図面で
  種類ごとに初めてのときに「オブジェクトの設定」のダイアログが出て、ブリッジからは戻らない
  （`ResetObject` でも出た）。`Callout` はそのダイアログの後に Vectorworks ごと落ちた。

### 書き出し方を決める

- **段を残さずに書き出す（自分のイベントで捨てる）のは、図面の中身が変わる場面でも問題に
  ならない。** 更新はもともと取り消しの対象にならないので、捨てて取り消せなくなるものは無い。
- 図面を変えたくない（PDF のために図面を触らない）なら、更新の 3 つを書き出す間だけ偽にする。
  その代わり PDF は「最後に更新した時点」の絵・値になる。GUI の既定（真）と同じ PDF を
  出したいなら真のまま。

## 設定（`SExportPDFOptions`）

- **`GetOptions` / `SetOptions` は読み戻せる**（`fResolution` を変えて読み戻すと変わった値が返る）
  （[実測](../Metrics/PDF%20Export.md#設定の読み書き)）。
- **既定値**: `fStandardFormat=ePDF`・`fResolution=300`・`fSubsetFonts=true`・
  `fExportRangeKind=eWholeAreaAsOnePage`・`fUpdateViewports` / `fResetPluginObjects` /
  `fRecalculateWorksheets` は `true`。GUI の「PDF の取り出し」の既定と同じ並びである。
- **`fOpenInViewer` は始めの値を当てにしない。** 同じ計算機でも、起動し直すと既定の値が
  `true` から `false` に変わっていた。書き出すたびに `false` にし、終わったら戻す。
- **`fExportRangeKind=eCurrentView` は画面の大きさの頁になる**（711×540 pt。用紙でない）。
  シートを用紙の大きさで出すには `eWholeAreaAsOnePage`（既定）。`eAllPages` も 1 頁のシートでは同じ。
- **GUI のダイアログにあって構造体に無い項目がある**（「リンクされているオブジェクトを PDF
  ハイパーリンクとして取り出す」など）。SDK からは変えられない【ヘッダ根拠】。

## 出力

- **頁の大きさはシートの用紙の大きさ**（`ovLayerSheetPaperWidth` / `Height` を pt にしたもの。
  A4 縦 595×842・A3 横 1191×842）。
- 所要（A3 の構造図 12 枚）: 1 枚の `ExportPDFPages` は 0.4〜1.1 秒、12 枚を 1 つにすると
  `ClosePDFDocument` に 5〜10 秒、合計 12〜17 秒。**起動後の最初の書き出しは 6〜10 秒かかる**
  （小さなシートでも）。どれもダイアログは出ていない（戻るまで人の手は入っていない）。
- **埋め込む書体は、書き出す計算機に入っている書体で決まる。** 書体の揃い方が違う計算機で
  作った PDF とは、見た目がわずかに違い、文字の取り出しも違いうる。
  - 可変フォント版の Noto Sans JP（`NotoSansJP-VariableFont_wght.ttf`）が入った計算機では、
    `NotoSansJP-Thin_Regular` として埋め込まれた。**描かれる文字は正しいが、PDF の文字の
    対応表（ToUnicode）が欠けている・部首の文字を指している**ため、検索・コピーでは数字が
    記号に（`2,685` → `!,#$%`）、一部の漢字が部首の文字（木 → ⽊、工 → ⼯）になる。
    読む側の問題ではなく、PDF に書かれた対応表がそうなっている。
  - GUI の「PDF の取り出し」でも、同じ計算機のパブリッシュでも同じに化けた（API の問題ではない）。`fSubsetFonts=false`・
    `fStandardFormat=ePDF_A2U`・その両方でも化け方は変わらなかった
    （[実測](../Metrics/PDF%20Export.md#書体と文字の取り出し)）。
  - `ePDF_A2U` は PDF 1.7 で書かれ、12 枚で 1.18 MB → 0.97 MB に小さくなった。

## 失敗の見え方

戻り値が成功でもファイルが無いことがある。**書き出した後にファイルと頁の数を確かめる。**

| 場面 | `OpenPDFDocument` | `ExportPDFPages` | `ClosePDFDocument` | ファイル |
| --- | --- | --- | --- | --- |
| 無いシートの名前（前面でない図面のシートの名前も） | 0 | **1** | 0 | **0 頁の PDF が残る** |
| 出力先のフォルダが無い | 0 | 0 | 0 | **できない（どれも成功を返す）** |
| 書き込めないフォルダ | **1** | 1 | 1 | できない |
| 開かずに `ExportPDFPages` | — | 1 | 1 | — |
| 同じパスに既にファイルがある | 0 | 0 | 0 | **確認なしに上書きされる** |

（[実測](../Metrics/PDF%20Export.md#失敗と上書き)）

## Windows（VW 2025）での違い

VW 2025（30.8.0）/ Windows 11（3D の描画の無い ARM64 の仮想マシン）で、上の並びを同じプローブで測った
（[実測](../Metrics/PDF%20Export.md#windowsvw-2025334)）。VW 2026 / Windows も、同じ VM で GPU を有効にした後に測った
（[実測](../Metrics/PDF%20Export.md#windowsvw-2026directx-を有効にした-vm345)）。

**同じだったもの**: ダイアログを出さずに書き出せる・`ClosePDFDocument` から戻った時点で書き終わっている・名前のシートが
現在のレイヤに依らず出る・空の名前は現在のレイヤ・無い名前（前面でない図面のシートの名前も）は `1` で 0 頁の PDF が残る・
呼んだ数だけ頁が並ぶ・`GetOptions` / `SetOptions` の読み戻し・既定値（`fOpenInViewer` を除く）・`eCurrentView` は画面の大きさ・
無いフォルダでは全部が成功を返してファイルができない・同じパスは黙って上書き・開かずに呼ぶと `1`・ISDK の `OpenPDFDocument(path)` は `false`・
書き出しの後に undo イベントが開いたまま残らない・頁の大きさは用紙の大きさ。

| 違い | mac（VW 2026） | Windows（VW 2025） | Windows（VW 2026） |
| --- | --- | --- | --- |
| **書き込めないフォルダ**（自分の書き込みを ACL で拒む） | `OpenPDFDocument` が `1` | GPU の無い VM では **`0`**（3 つとも成功を返し、ファイルはできない。無いフォルダと同じ見え方）。**GPU を有効にした後は `1`**（2 回とも。同じ本体・同じ版） | `1`（mac と同じ。3 つとも `1`、ファイルはできない） |
| **名前で書き出した後の現在のレイヤ** | 書き出す前のまま | **書き出したシートが現在のレイヤになる**（無い名前では変わらない。GPU を有効にした後も同じ。2 回） | 書き出す前のまま（mac と同じ。前面の S1 からも、後ろの図面のデザインレイヤからも） |
| `fOpenInViewer` の既定 | 起動によって `yes` / `no` | 6 回の起動でどれも `yes` | `yes`（1 回の起動） |
| 文字の取り出し | 可変フォントの書体で ToUnicode が崩れた | **崩れない**（MS ゴシックのサブセットに、漢字・数字ともふつうの符号位置の対応表が付いた） | 崩れない（VW 2025 と同じ対応表） |
| `ePDF_A2U` の大きさ | `ePDF` より小さい（12 枚で 1.18 → 0.97 MB） | 小さなシートでは `ePDF` より大きい（27 → 33 KB） | VW 2025 と同じ（27 → 33 KB） |

- **Windows の VW 2026 でも、GUI の「PDF の取り出し」（1 枚）・パブリッシュ（2 枚）と画素単位で一致した**（同じ図面・
  同じ計算機。違うのは書体のサブセット名とメタデータだけ）。mac と同じ結論。GUI のパブリッシュの後は、アクティブ
  レイヤが最後のシートに変わっていた（目視）。
- VW 2025 の回は GPU の無い VM で測ったので、GPU を有効にした後の同じ VM で VW 2025 を測り直した（同じ本体を 2 回。
  [実測](../Metrics/PDF%20Export.md#windowsvw-2025gpu-を有効にした後に測り直した345)）。
  **現在のレイヤが変わるのは版の違い**（GPU があっても VW 2025 では変わる）。**書き込めないフォルダの `0` は版の違いでは
  なかった**（GPU を有効にした後の VW 2025 は `1`）。GPU の無い回で `0` が返った理由は分からない（描画か VM の状態か）。
  **どちらでも動くように書く**なら、戻り値に頼らずファイルの有無と頁の数を確かめ、現在のレイヤは覚えて戻す（下の 2 項）。

- **戻り値で成否を決めない、は Windows ではもっと強く効く。** GPU の無い VM の VW 2025 では書き込めないフォルダでも成功が
  返ったので、書き出した後にファイルがあるか・頁の数を確かめる（上の「失敗の見え方」）。
- **書き出しは現在のレイヤを変える**（VW 2025）ので、書き出した後に元の現在のレイヤへ戻す（`GetCurrentLayer` で覚えておき `SetCurrentLayer`）。
  この VM では、**現在のレイヤがシートレイヤのまま `SwitchToOpenFile` で図面を切り替えると Vectorworks ごと落ちた**（3 回。
  `0xc0000005`・フォールトのオフセット 0）。デザインレイヤへ戻してから切り替えると落ちなかった。描画の無い VM の落ち方と
  同じ形なので、ふつうの Windows で起きるかは分からない【推定】が、前面を戻すときも先にレイヤを戻しておくのが安全である。GPU を有効にした後の VM では、この切り替え（レイヤを戻さずに
  切り替える）は試していない（プローブは先に戻すので）。
- 書体は計算機に入っているもので決まる（mac と同じ）。この Windows では文字の書体の既定が MS ゴシックだった。
- **取り消しの履歴と図面の中身の更新は、VW 2026 の Windows でも mac と同じ**（#334。
  [実測](../Metrics/PDF%20Export.md#windowsvw-2026取り消しの段図面の更新保存が必要になる呼び出し334)）。
  - 「[取り消しの履歴](#取り消しの履歴)」の段の数は、9 つの場合すべてで mac と同じだった。やり直しが消えることも同じ。
  - 「[図面の中身の更新](#図面の中身の更新)」も同じだった。`ExportPDFPages` がビューポートとワークシートを新しくし、
    取り消しでは戻らない。偽なら変わらない。
  - `fResetPluginObjects` で作り直すもの・作り直さないものも、mac と同じだった。
  - GUI の「PDF の取り出し」も同じだった。古いビューポートを新しくし、残る段は「取り消し: PDFの取り出し」の 1 つで、
    取り消しても更新は戻らない。
- **Windows の VW 2026 には窓の「編集済み」の印が無い**（タイトルバーにもタブにも出ない。目視）。保存が必要かを人が見るには、
  Ctrl+S を押して、図面のファイルが書き換わるか・「保存する変更はありません」と出るかを見る。

## 未確認のまま残っているもの

- **mac で、保存が必要になる呼び出しの切り分け**（Windows では切り分けた。mac は
  [issue #362](https://github.com/min-nano/vectorworks-developer-sdk-reference/issues/362)）。

