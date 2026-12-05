# 図面（ドキュメント）を開く・作る — 計測記録

結論は [Findings「Documents」](../Findings/Documents.md)。ここには測った環境・プローブ・見本・手順・
実測の表とログ・ダイアログの文言・切り分けの経緯・落ちた記録を置く。

> ここには計測の手順と結果だけを置く。結論・解釈は Findings にある。

プラグインの実行中に**別の図面（文書）を開いて、以後の描画をそちらへ向けられるか**の
調査（[issue #34](https://github.com/min-nano/vectorworks-developer-sdk-reference/issues/34)）。
背景は [issue #23](https://github.com/min-nano/vectorworks-developer-sdk-reference/issues/23) /
[#27](https://github.com/min-nano/vectorworks-developer-sdk-reference/issues/27) /
[#31](https://github.com/min-nano/vectorworks-developer-sdk-reference/issues/31)（[Undo](../Findings/Undo.md)）
の続き——「前回の実行結果を戻す」手段が undo にもレイヤ削除にも無い場面で、
「テンプレートから新しい図面を開き直す」が使えないかという問い。

## テンプレート（`.sta`）から新規文書を作る専用 API を探した記録

`.sta` のパスを `OpenDocumentPath` へ渡した実測は下記「`.sta` を
`OpenDocumentPath` へ渡した実測」。ここは、それより前に「テンプレートから新規作成する」専用 API を探した記録である
（`New`/`Create` 系の名前で探していた。テンプレートの扱いは後に `Open` 側で見つかった）。

SDK 全体（`Include` + `Source` の実装ソース）を次のパターンで検索したが、**該当なし**。

| 検索パターン | 結果 |
| --- | --- |
| `(New\|Open\|Create)[A-Za-z]*(Document\|Drawing\|File)` | ヒットは `OpenDocumentPath` 系・`OpenPDFDocument`・`CreateNewXMLDocument`（XML の話）など、いずれも文書「作成」とは無関係 |
| `GS_(New\|Create)[A-Za-z]*(Doc\|File\|Draw)` | 0 件 |
| `ISDK.{0,5}New[A-Za-z]*\(` | 0 件 |
| `NewFromTemplate\|CreateFromTemplate\|kFileTypeVWTemplate\|SaveAsTemplate\|NewDrawing` | 0 件 |

**【訂正】の経緯**: 当初は「メニューコマンドを名前で起動する汎用 API 自体が無い」とも
書いていたが、後に `ISDK::DoMenuName(name, chunkIndex)` が見つかった
（[Plug-in Interop](../Findings/Plug-in%20Interop.md) の 2。
[issue #217](https://github.com/min-nano/vectorworks-developer-sdk-reference/issues/217)）。
`DoMenuName` がコマンドを実行することは実機で確かめてある。「新規」に当たるメニュー
コマンドの内部名は調べていない。`DoMenuName` の宣言に引数を渡す口は無い。

公式ドキュメント（[`Info/Writing automated tests.md`](../Info/Writing%20automated%20tests.md)）に
載っている `OpenDocumentPath(nullptr, false)` の用例:

```cpp
void SystemTests::YourTest::setUp()
{
    // This opens a blank new document
    CPPUNIT_ASSERT(gSDK->OpenDocumentPath(nullptr, false));
}
```

この用例は自動テストの `setUp`/`tearDown`（`System Test Manager` から走らせる文脈）のもの。
プラグインのメニューコマンド実行中（`DoInterface` の中）から呼んだ実測は下記
「実機で確かめたこと」。

## 既存ファイル（`.vwx` / `.sta`）をパス指定で開く口を探した（SDK の自動テストを読んだ）

SDK 自身の自動テスト基盤（`VWFC/Tools/CatchSystemTest.cpp` の `TEST_OpenDocument`）が
実在するファイルの `IFileIdentifier` を `OpenDocumentPath(IFileIdentifier*, bool)` へ渡している:

```cpp
IFolderIdentifierPtr testFolder(IID_FolderIdentifier);
IFileIdentifierPtr testFile(IID_FileIdentifier);
gTestEnv->GetTestFileDirectory(testFolder);
testFile->Set(testFolder, relativeFilePath);
fOpened = gSDK->OpenDocumentPath(testFile, inbShowErrorMessages);
// ...
gSDK->CloseDocument();
```

実機でも同じ形で開けた。`.sta` を渡したときの実測も下記「実機で確かめたこと」。

## 実機で確かめたこと（VW 2026 / macOS）

以下は**プラグインのメニューコマンドの中（`DoInterface` の中）から**実機確認プラグイン
（VwSdkProbes）でプローブを走らせた実測。
プローブは 3 度作り直し、3 回走らせている（`open-document` 1 回、`close-document` 2 回。
いずれも役目を終えたので削除済み）。**一度も落ちていない。**
`CloseDocument()` と `SetObjectName()` は、成功している（件数・読み戻しで確かめた）のに
`false` を返した（下記）。

### コマンド実行中に呼んだ結果

`gSDK->OpenDocumentPath(nullptr, false)` をコマンド実行中に呼んで **`true`**。落ちない。
`SwitchToOpenFile` / `CloseDocument` も同じ文脈で呼べた。

### 開く前後のカレント文書とカレントレイヤ

| | 開く前 | `OpenDocumentPath(nullptr, false)` の直後 |
| --- | --- | --- |
| `GetCurrentLayer()` の名前 | `7` | `レイヤ-1`（ハンドルも別物） |
| `GetActiveDocument()` のパス | `/Applications/VW2026/名称未設定 1` | `/Applications/VW2026/名称未設定 3` |
| 同 `outSaved` | `no` | `no` |
| `GetOpenFilesList()` の件数 | 1 | 2 |

開いた直後に `CreateRectangle` を呼ぶと、矩形は新しい文書に入った。

- 未保存の文書でも `GetActiveDocument` はパスを返した（`/Applications/VW2026/名称未設定 1`
  ——アプリケーションのあるディレクトリ＋無題の文書名）。
- 新規文書の名前は「名称未設定 2」ではなく**「名称未設定 3」**だった。

- **図面が 1 枚も無いとき `GetCurrentLayer()` は `nullptr`** だった（落ちない。全部閉じた後も
  起動直後も。件数と常に一致した）。**閉じた文書のレイヤと後で開いた文書のレイヤが同じ
  アドレスで返った**（[Timers and Notifications](../Findings/Timers%20and%20Notifications.md)
  の 4 の 8。mac / Windows で実測）。

### `GetOpenFilesList` と `fileRef`

```
[0] fileRef=2 active=no  inMemoryOnly=yes path=/Applications/VW2026/名称未設定 1
[1] fileRef=9 active=yes inMemoryOnly=yes path=/Applications/VW2026/名称未設定 3
```

- `fileRef` は 2 の次が 9 だった。
- 一度も保存していない文書は `fIsInMemoryOnly=yes`。

### 別の文書がアクティブな間に、前の文書のハンドルを読んだ

開く前に取ったレイヤハンドルへ、**新しい文書がアクティブな状態で** `GetObjectName` を
呼ぶと、開く前と同じ「7」が返った。落ちないし、無効値にもならない。

別の文書 Y をアクティブにした状態で、文書 X のレイヤハンドルへ
`SetObjectName(layerX, "probe-g4-renamed")` を呼ぶと、**落ちずに名前が変わった**——
Y のまま読み戻しても、X へ切り替えてから読んでも `probe-g4-renamed` だった。

- `SetObjectName` は `false` を返した（`CloseDocument` と同じ）。
- 試したのは名前の書き換え 1 種類だけ（図形を足す・消すは試していない）。

### 文書を開く・切り替える操作と undo イベントの実測

`IsCurrentlyBuildingAnUndoEvent()` は開く前・開いた直後・`SwitchToOpenFile` で戻った後の
いずれも `no`（自分でイベントを開いていない場合）。

自分で undo イベントを開いたまま文書を開いたときの `IsCurrentlyBuildingAnUndoEvent()`:

| 見た場所 | `building` |
| --- | --- |
| 文書 A でイベントを開き、中でレイヤを 1 枚作った直後 | `yes` |
| そこから `OpenDocumentPath(nullptr, false)` で開いた文書 B | **`no`** |
| **B から `SwitchToOpenFile` で A へ戻った直後** | **`yes`** |

A へ戻った後、**イベントの中で作ったレイヤも残っていた**。

- [Undo](../Findings/Undo.md)「間接経路: スクリプトエンジン経由…」の事例との切り分け:
  同じ形でスクリプトだけを差し替えて走らせ、あちらでイベントが終わっていたのは
  取り消しの実行のときで、文書を開く操作のときではなかった。

### `SwitchToOpenFile` で行き来した実測

`SwitchToOpenFile(2)`（開く前の `fileRef`）は `true` を返し、**カレントレイヤは開く前と
同じハンドル**に戻った。

### `CloseDocument()` の戻り値と、閉じたかの実測（未保存の変更あり）

**この節は一度書き換えている。** 最初は「未保存の変更がある文書は `CloseDocument()` では
閉じられない」と書いた。戻り値が `false` だったからである。その後、開いている文書の件数を
前後で数えたら、減っていた。

| 呼んだ場面 | 戻り値 | 所要 | `GetOpenFilesList` の件数 |
| --- | --- | --- | --- |
| 未保存の変更（矩形を 1 つ作った）がある無題文書 | `false` | 74ms | **3 → 2** |
| `SaveActiveDocumentPath` で保存済みの文書 | `false` | 135ms | **2 → 1** |
| 同上（別の走行、3 例） | `false` | 73 / 237 / 201ms | **いずれも 1 件減った** |

- 5 回とも `false` を返し、5 回とも件数が減った。
- どの回も 73〜237ms で戻った（保存確認のダイアログは出ていない。比較:
  [Undo](../Findings/Undo.md)「間接経路…」ではモーダルが出て 18108ms を観測している）。
- 「保存してから閉じる」も通った（`SaveActiveDocumentPath` が `GSError=0`、その後
  件数が減る）。

#### Windows と、「閉じる」で確認が出る図面（#305。mac も）

**問い**（[issue #305](https://github.com/min-nano/vectorworks-developer-sdk-reference/issues/305)）:
上の mac の結果が Windows でも成り立つか。あわせて、**メニューの「閉じる」（`DoMenuName("Close", 0)`）なら
確認が出る図面**——`OpenDocumentPath` で開いただけの図面・コピーで開いた図面（`fIsInMemoryOnly=yes`）・
大きな図面——でも `CloseDocument()` は確認を出さないか。

**実測（Windows）**: VW 2026（31.6.0）/ Windows 11 ARM64 の VM（x64 エミュレーション・3D アクセラレーションなし）。
`probes/runtime/newpath-close/` の `steps-win-305.do` / `steps-win-305-large.do` を、MCP ブリッジのスプールを
直に叩いて回した＝**殻の `SetTimer` の刻みの中**から呼んだ。ビルド `a188da4237a8`。`closedoc` は
`CloseDocument()` の呼び出しの間だけ 100 ms の見張りのタイマーを仕掛け、新しい窓が出れば文言を書いて
キャンセルを押す作り（#283 と同じ）。**どの回も窓は出ず、見張りは 1 度も刻まなかった**（Windows では確認の
最中に刻みが配られる）。

| 閉じた図面 | 戻り値 | 所要 | 件数 | 確認 |
| --- | --- | --- | --- | --- |
| 無題・未保存の変更あり（undo イベントの外の矩形） | `false` | 231 ms | 2 → 1 | 出ない |
| 無題・無変更（「閉じる」では確認が出る） | `false` | 151 ms | 2 → 1 | 出ない |
| 保存した後に矩形を足した | `false` | 132 ms | 2 → 1 | 出ない |
| 保存した直後 | `false` | 123 ms | 2 → 1 | 出ない |
| **`OpenDocumentPath` で開いただけ**（「閉じる」では確認が出る） | `false` | 145 ms | 2 → 1 | 出ない |
| 裏の図面を `SwitchToOpenFile` で前へ出して（CLI の `close` の形。3 回） | `false` | 87 / 91 / 138 ms | −1 | 出ない |
| **読み取り専用のファイルを開いたコピー**（`ro コピー 1`・`fIsInMemoryOnly=yes`） | `false` | 129 ms | 2 → 1 | 出ない |
| 同上・矩形を足してから | `false` | 123 ms | 2 → 1 | 出ない |
| **使用中のファイルを開いたコピー**（別のハンドルが書き込み・共有は読み取りのみで握る。`held コピー 1`） | `false` | 114 ms | 2 → 1 | 出ない |
| **大きな図面**（#290 と同じ合成。11.2 万件）・無題・作った同じ刻みの中で | `false` | 628 ms | 2 → 1 | 出ない |
| 同上・保存してから・描画の前 | `false` | 522 ms | 2 → 1 | 出ない |
| 同上・**`OpenDocumentPath` で開いただけ・描画の前**（#290 では「閉じる」の確認が出るまで 31.8 秒） | `false` | **578 ms** | 2 → 1 | 出ない |
| 同上・開いてメッセージを 60 秒回し、描画させてから | `false` | **8926 ms** | 2 → 1 | 出ない |

- 戻り値は 17 回とも `false` で、17 回とも閉じた（表に無いのは、コピーを作るために保存した図面を閉じた回）。
  確認は 1 度も出なかった。
- 描画の前の大きな図面は 0.5〜0.6 秒で戻った。描画した後は 8.9 秒
  （#290 の「閉じる」の 9.3〜12.5 秒と同じ程度。この VM はソフトウェア描画）。
- **閉じた後の前面と、戻し方**: 閉じた後に前へ出たのは、**最後に開いた図面**だった（3 枚のとき、走り出しの
  図面を前にしてから裏の `c.vwx` を前へ出して閉じると、前へ出たのは c の後に開いた `d.vwx`）。覚えておいた
  `fileRef` へ `SwitchToOpenFile` すると、**どの回も `true` で、カレントレイヤも同じハンドルに戻った**。
- **`.<名前>.lck` は閉じると消えた**（保存済み・開いただけの図面）。コピー（`ro コピー 1` など）は元のフォルダに
  `.lck` を作らず、閉じた後もアプリのフォルダ（`C:\Program Files\VW2026\`）にファイルは残らない。
- 古い版のファイルは Windows では作れないので測っていない（#291）。mac では下で測った。

**実測（mac）**: VW 2026（31.6.0）/ macOS 27.0.1（Apple M1 Pro の VM）。同じプローブの `steps-mac.do` を
MCP ブリッジ（`vw_run_probe`）で回した。ビルド `7961f913f452`。見張りは同じ作り（同じ周の #304 で、
mac でも保存の警告の間に見張りが 11〜12 回刻んで OK を押した）。使用中の場面は、**2 つ目の Vectorworks を
`open -n` で起動して `held.vwx` を開かせた**（殻のブリッジがぶつからないよう `--env VWPROBES_MCP_SPOOL=<別の場所>` を付けた）。古い版は
「ファイル > 取り出す > Vectorworks 2024…」で作った。

| 閉じた図面（mac） | 戻り値 | 所要 | 件数 | 確認 |
| --- | --- | --- | --- | --- |
| 保存した直後 | `false` | 39〜61 ms | 3 → 2 | 出ない |
| **`OpenDocumentPath` で開いただけ** | `false` | 42 ms | 3 → 2 | 出ない |
| 裏の図面を `SwitchToOpenFile` で前へ出して（2 回） | `false` | 42 / 32 ms | −1 | 出ない |
| **読み取り専用のファイルを開いたコピー**（`ro コピー 1`・`fIsInMemoryOnly=yes`） | `false` | 44 ms | 3 → 2 | 出ない |
| 同上・矩形を足してから（`ro コピー 2`） | `false` | 42 ms | 3 → 2 | 出ない |
| **使用中のファイルを開いたコピー**（**本物の 2 つ目の Vectorworks が開いている**。`held コピー 1`） | `false` | 41 ms | 3 → 2 | 出ない |
| **古い版を開いた変換後の図面**（`v2024 v2026.vwx`・`fIsInMemoryOnly=yes`） | `false` | 37 ms | 3 → 2 | 出ない |
| **大きな図面**（11.2 万件）・無題・作った同じ呼び出しの中で | `false` | 162 ms | 3 → 2 | 出ない |
| 同上・保存してから・描画の前 | `false` | 146 ms | 3 → 2 | 出ない |
| 同上・`OpenDocumentPath` で開いただけ・描画の前（開くのに 1984 ms） | `false` | 151 ms | 3 → 2 | 出ない |
| 同上・開いてメッセージを 60 秒回し、描画させてから | `false` | **2871 ms** | 3 → 2 | 出ない |

- mac でも、どの図面でも確認は出なかった（`OpenDocumentPath` は 3 件とも確認なしにコピーへ落ちた。#288 と同じ）。
  戻り値は全部 `false` で、全部閉じた。
- 大きな図面は描画の後 2.9 秒、描画の前 0.15 秒。
- 閉じた後に前へ出たのは、Windows と同じく**最後に開いた図面**（裏の `c.vwx` を閉じると `d.vwx`）。覚えた `fileRef` へ
  `SwitchToOpenFile` すると、どの回も `true` でカレントレイヤも戻った。
- `.<名前>.lck` は閉じると消えた。コピー（`ro`・`held`・`v2024`）は元のフォルダに何も足さず、
  閉じた後に `/Applications/VW2026/` にもファイルは残らない（2 つ目の VW の `.held.lck` は残ったまま）。
- 無題・未保存の変更あり・無変更の場面は、この節の上（mac の元の測定）にある。

#### 閉じた図面が残り、終了で保存の確認が出る（#321。mac）

**問い**（[issue #321](https://github.com/min-nano/vectorworks-developer-sdk-reference/issues/321)）:
`CloseDocument()` で閉じた図面について、終了が保存の確認を出す条件・残る場所・避ける手立て。

**環境**: VW 2026（31.6.0、build 872399）/ macOS 27.2.1。プローブ `ghost-close`（本体のビルド `c3a1b4c34d8f`。
最初の 1 回だけ `b501b1358fe8`）を MCP ブリッジで走らせた＝**殻のタイマーの刻みの中**。2026-11-23。

**手順**: 走り出しの新規図面を閉じて 0 枚にしてから、`OpenDocumentPath(nullptr)` で A, B, … を開き、
`SwitchToOpenFile` → `CloseDocument()` で閉じた（「切替なし」と書いた回だけ前面をそのまま閉じた）。変更は
undo イベントの中の矩形（event）。`CloseAllFilesAndQuitVectorworks(true, false)` の間だけ 100 ms の見張りの
タイマー（共通モード）を仕掛け、出た窓の文言を書いて「キャンセル」を押した。最初の回だけ、見張りが確認と同時に
出る飾りの窓を取り違えたので、画面操作で「キャンセル」を押した。回の間は残りが無くなるまで `CloseDocument()`。
GAD は 0 枚になった後の `GetActiveDocument`。「—」は終了を頼んでいない。

| 形 | GAD | 終了の確認 |
| --- | --- | --- |
| A event。A→B | A | 出る |
| A 無題・無変更。A→B | A | 出る |
| A 無題・イベントの外の矩形。A→B | A | 出る |
| A 保存 → `MarkCurrentDocChanged()`。A→B | A | 出る |
| A 保存 → レイヤを足す。A→B | A | 出る |
| A 保存 → event。A→B | A | 出る |
| A 保存 → event → `ClearUndoTableDueToUnsupportedAction()`。A→B | A | 出る |
| A 保存 → event → `EndAndRemoveUndoEvent()`（yes）。A→B | A | 出る |
| A 保存 → event → `DoMenuName("Undo")` が -3（取り消せていない）。A→B | A | 出る |
| A 保存・無変更。A→B | A | 出ない（終了した） |
| A 保存 → event → 上書き保存。A→B | A | 出ない（終了した） |
| A event、切替と閉じる間・閉じた後に 1.5 秒ずつイベントを回す。A→B | A | — |
| B event。切替なしで B→A | `false` | — |
| A event。B→A | `false` | — |
| A を前へ、B を前へ戻して B→A | `false` | — |
| A を前へ、B へ切り替えて閉じ、A | `false` | — |
| A を前へ、B を前へ、A へ切り替えて A→B | A | — |
| 3 枚。A→B→C | B、もう一度 `CloseDocument()` で A | — |
| 3 枚。B→A→C | B、もう一度で A | — |
| 3 枚。A→C→B | A | — |
| 3 枚（A,B event）。A→B→C | B、もう一度で A | B の確認、キャンセル → `CloseDocument()` → A の確認、キャンセル → `CloseDocument()` → GAD `false`、確認なしで終了 |
| 3 枚（A 無題 event、B 保存・無変更）。A→B→C | B | 出ない（終了した） |
| 3 枚。B を閉じ D を開き、C→D→A / D→C→A | `false` / `false` | — |
| A を閉じ D を開き、B→D | `false` | — |
| A を閉じ D を開き、D→B（切替なし / あり） | D（A は出ない） | — |
| 2 枚残した上で N を開いて閉じる | B、もう一度で N（A は出ない） | — |
| A を閉じ、保存済み・無変更の B が開いたまま終了（2 回） | — | 出ない（終了した） |
| A event。A→B、`CloseAllFilesAndQuitVectorworks(false, false)` | A | 出ない（終了した） |
| A event。A→B、メニューの ⌘Q の項目を起こす | A | 出る（キャンセルで残りは同じ） |
| A event。A→B、確認のキャンセルの後、`CloseDocument()`（7 ms）→ 終了 | A → `false` | 出ない（終了した） |
| A 残りのまま、新規を 1 枚開いて閉じる（前の回の残り 1 枚。`b501b1358fe8` で残し `c3a1b4c34d8f` で続けた） | `false` | 出ない（終了した） |
| A 保存 → event。A→B、確認で「保存しない」 | A | 出る。戻った後に終了 |

- 残っている間の口（最初の回）: `GetOpenFilesList` 0 件、`IApplication::GetDocumentsCount` 0、`GetCurrentLayer` nil、
  `IsDocumentReady` `false`、`GetActiveDocument` `true`（`outSaved=no`）。B が開いている間の
  `SwitchToOpenFile(閉じた A の fileRef)` は `false`。隠れた `NNADocumentWindow` は残らない図面も含め全部残り、
  どれも `isDocumentEdited=yes` だった。
- 保存済みの A の GAD のパスは、元のパスではなく `/Applications/VW2026/<ファイル名>`。
- 同じ形でも、閉じた直後に B が前面になる回と、前面なし（1 件）になる回があった。残るかは同じ。
- 片付けの `CloseDocument()` は 0〜22 ms、戻り値 `false`。
- **残った図面で `SaveActiveDocumentPath(新しいパス)`**: 2 回とも SIGSEGV（`EXC_BAD_ACCESS`、
  `GcSave` から `Vectorworks` の中）。1 回目は終了を頼んだ後の起動、2 回目は頼んでいない起動。ファイルはできなかった。

**CLI のプラグインから同じ形を走らせた回（mac）**: VW 2026（31.6.0、build 872399）/ macOS。2026-11-23。
[vectorworks-plugin-command-line-interface](https://github.com/min-nano/vectorworks-plugin-command-line-interface)
の PR #104 のプレリリース（`4c2eab2`・`0b1e0bd`。どちらも片付けあり）を `vw2026 install` で入れ、CLI から呼んだ
（VwSdkProbes も入った状態）。利用者が実機で走らせ、PR に書いた結果
（[`4c2eab2`](https://github.com/min-nano/vectorworks-plugin-command-line-interface/pull/104#issuecomment-7096103371)・[`0b1e0bd`](https://github.com/min-nano/vectorworks-plugin-command-line-interface/pull/104#issuecomment-7116717936)）を写した。
道具・片付け・「片付けのログ」の意味は、下の Windows の節の手順と同じ。変更は UI で描いた矩形（変更ありの回は
`object_counts` で見た）。確認の有無は、人が答えずにプロセスが終わったことと、VW のログに `closing (4)` が無い
ことで見た（`0b1e0bd` のメニューの「終了」だけは、押した約 2 秒後の画面も 1 回見た）。各形 1 回。

| 版 | 形（A を先に開く） | 終了の確認 | 片付けのログ |
| --- | --- | --- | --- |
| `4c2eab2` | 無題 A・B、A を変更。`close` A → B → `quit` | 出ない（6 秒で停止） | 出た |
| `4c2eab2` | 保存済み A・B、A を変更。`close` A → B → `quit` | 出ない（6 秒） | 出た |
| `4c2eab2` | 保存済み A・B、A を変更。`close` A → B → メニューの「終了」 | 出ない | 出た |
| `4c2eab2` | 保存済み A・B、変更なし。`close` A → B → `quit` | 出ない（5 秒） | 出た |
| `4c2eab2` | 保存済み A・B、A を変更。`close` B → A → `quit` | 出ない（6 秒） | 出ない |
| `4c2eab2` | 保存済み 1 枚を変更。`close` → `quit` | 出ない（8 秒） | 出ない |
| `4c2eab2` | 保存済み A・B、A を変更。`close` A → B を UI（⌘W）で閉じる → `quit` | 出ない（6 秒） | 出ない |
| `0b1e0bd` | 無題 A・B、A を変更。`close` A → B → `quit` | 出ない（5 秒） | 出た |
| `0b1e0bd` | 保存済み A・B、A を変更。`close` A → B → `quit` | 出ない（5 秒） | 出た |
| `0b1e0bd` | 保存済み A・B、A を変更。`close` A → B → メニューの「終了」 | 出ない | 出た |
| `0b1e0bd` | 保存済み A・B、A を変更。`close` B → A → `quit` | 出ない（5 秒） | 出ない |
| `0b1e0bd` | 保存済み 1 枚を変更。`close` → `quit` | 出ない（6 秒） | 出ない |
| `0b1e0bd` | 保存済み A・B、A を変更。`close` A → B を UI（⌘W）で閉じる → `quit` | 出ない（5 秒） | 出ない |

- UI で閉じた形では、`quit` の呼び出しの間にも片付けの `quiet closing` は出なかった（ほかの形の `quit` の間は、
  出典に書かれていない）。
- 保存済みの A・B のファイルは、保存のあと・`close` のあと・終了のあとでハッシュが同じ。
- 秒数がどこからどこまでかは、出典に書かれていない。片付けの無い版（`abde98f`）で、UI で閉じた形は走らせていない。

#### 閉じた図面が残り、終了で保存の確認が出る（#323。Windows・VW 2025）

**問い**（[issue #323](https://github.com/min-nano/vectorworks-developer-sdk-reference/issues/323)）:
#321 の形が Windows でも起きるか。一覧が空のときに `GetActiveDocument` が真なら `CloseDocument()` を呼ぶ片付けで、
終了の確認が出なくなるか。

**環境**: VW 2025（30.8.0、build 841679）/ Windows（DirectX の無い仮想環境）。2026-11-23。プローブではなく、
[vectorworks-plugin-command-line-interface](https://github.com/min-nano/vectorworks-plugin-command-line-interface)
の PR #104 のプレリリースを `vw2025 install` で入れ、CLI（`vw2025 call`）から呼んだ＝そのプラグインのタイマーの
刻みの中。版は `abde98f`（片付けなし）・`4c2eab2`・`0b1e0bd`（片付けあり）。利用者が実機で走らせ、PR に書いた
結果（[`4c2eab2`](https://github.com/min-nano/vectorworks-plugin-command-line-interface/pull/104#issuecomment-7097397688)・
[`0b1e0bd`](https://github.com/min-nano/vectorworks-plugin-command-line-interface/pull/104#issuecomment-7114794464)）を写した。

**手順**: 図面は UI の「新規」で作り、変更は四角形ツールの数値入力で描いた矩形（道具 `object_counts` で 1 つあることを
見た）。保存済みの図面は道具 `save` で新しいパスへ保存したもの。道具 `close` は、`GetOpenFilesList` で引いた図面を
`SwitchToOpenFile` で前に出して `CloseDocument()` を呼ぶ。片付けありの版の `close` は、閉じたあとの一覧が空なら、
一覧が空で `GetActiveDocument` が真の間 `CloseDocument()` を呼ぶ（上限 64 回）。道具 `quit` は一覧が空であることを
確かめ（空でなければ断る）、片付けありの版はそのあと同じ片付けをして、`CloseAllFilesAndQuitVectorworks(true, false)`
を呼ぶ。「片付けのログ」は VW のログに、最後の図面を閉じた直後（`close` の中）、先に閉じた図面の
`FILING: quiet closing (31)` がもう一度出たか。`quit` の中については、`quit` の呼び出しの間に同じ行が出たかを見た。
確認の有無は、終了の最中の画面（数秒おきに 1〜2 枚）と、人が答えずに終わったかで見た。各形 1 回。

| 版 | 形（A を先に開く） | 終了の確認 | 片付けのログ |
| --- | --- | --- | --- |
| `abde98f` | 無題 A・B、A を変更。`close` A → B → `quit` | 出る（「名称未設定 1」。`documents` は空。「いいえ」で終了、終了コード 0） | — |
| `abde98f` | 無題 A・B、A を変更。`close` A → B を UI の「閉じる」で閉じる → `quit` | 出ない | — |
| `abde98f` | 3 枚、A・B を変更。`close` A・B → 3 枚目を UI の「閉じる」で閉じる → `quit` | 出ない | — |
| `4c2eab2` | 無題 A・B、A を変更。`close` A → B → `quit` | 出ない | 出た |
| `4c2eab2` | 保存済み A・B、A を変更。`close` A → B → メニューの「終了」 | 出ない（終了コード 0） | 出た |
| `4c2eab2` | 保存済み A・B、A を変更。`close` A → B → `quit` | 出ない（終了コード 0） | 出た |
| `4c2eab2` | 無題 A・B、A を変更。`close` B → A → `quit` | 出ない（画面は見ていない。14 秒で終了） | 見ていない |
| `4c2eab2` | 無題 1 枚を変更。`close` → `quit` | 出ない（画面は見ていない。16 秒で終了） | 見ていない |
| `4c2eab2` | 無題 A・B、A を変更。`close` A → B を UI（Ctrl+W）で閉じる → `quit` | 出ない | 出ない |
| `0b1e0bd` | 無題 A・B、A を変更。`close` A → B → `quit` | 出ない | 出た |
| `0b1e0bd` | 保存済み A・B、A を変更。`close` A → B → メニューの「終了」 | 出ない | 出た |
| `0b1e0bd` | 無題 A・B、A を変更。`close` B → A → `quit` | 出ない | 出ない |
| `0b1e0bd` | 無題 1 枚を変更。`close` → `quit` | 出ない | 出ない |
| `0b1e0bd` | 無題 A・B、A を変更。`close` A → B を UI（Ctrl+W）で閉じる → `quit` | 出ない | 出ない |

- 保存済みの A・B のファイルは、保存のあと・`close` のあと・終了のあとで SHA-256（先頭 16 桁）と更新時刻が同じ
  （`4c2eab2` の `quit` の回・`0b1e0bd` のメニューの「終了」の回）。
- 片付けありの版の UI で閉じた形では、`quit` の呼び出しの間にも片付けの `quiet closing` は出なかった（ほかの形の
  `quit` の間は、出典に書かれていない）。
- `quit` での終了は 11〜15 秒（`0b1e0bd`）。この秒数と上の 14 秒・16 秒が、どこからどこまでを測ったものかは、
  出典に書かれていない。
- `abde98f` の UI で閉じた 2 形は、出典に「UI で閉じる」とだけあり、Ctrl+W かメニューかは書かれていない。
- `0b1e0bd` の無題 A・B を `close` A → B の順に閉じた回は、矩形を確かめるため、閉じる前に A のタブを前面にした。
- `GetActiveDocument` の値は読んでいない（片付けが `CloseDocument()` を呼んだかをログで見た）。

**プローブで直に読んだ回（Windows・VW 2025）**: VW 2025（30.8.0、build 841679）/ Windows 11（DirectX の無い仮想環境）。
2026-11-25。プローブ `ghost-close`（#321 のもの〔PR #322 のコミット `575fc69`〕に、`GetCurrentLayer` の値・カレントレイヤの
図形の数・ファイルの大きさと更新時刻・開いている図面を名前で引く口を足した。PR #328 のコミット `0c654f9`）を、2025 の SDK
（`2025-NNA-eng-win-SDK`）でビルドした殻・本体（ビルド `f61aaaef93fe`）で、ブリッジ＝殻のタイマーの刻みの中から走らせた。
図面は `OpenDocumentPath(nullptr)`、変更は undo イベントの中の矩形。「閉じる」は `DoMenuName("Close", 0)`。
確認は 100 ms の見張りのタイマーが文言を書いた。

宣言の比較: 2025 と 2026 の `ISDK.h` から `CloseDocument`・`GetActiveDocument`・`GetOpenFilesList`・`SwitchToOpenFile`・
`CloseAllFilesAndQuitVectorworks`・`GetCurrentLayer`・`OpenDocumentPath`・`SaveActiveDocumentPath`・`DoMenuName`・
`IsDocumentReady`・`MarkCurrentDocChanged`・`EndUndoEvent` などの行を抜いて `diff`（差なし。`IApplication.h` の行も含め 20 行ずつ）。
`struct SOpenFileInformation` と `IApplication.h` の全体も差なし。

操作の間に 4 秒ずつメッセージを回した回（GAD は一覧が空になった後の `GetActiveDocument`。`GetCurrentLayer` はどれも nil）:

| 形 | GAD | 終了の確認 |
| --- | --- | --- |
| A 保存 → event。A→B、終了 | `true`（`C:\Program Files\VW2025\d-a.vwx`、`outSaved=no`） | 「ファイル「d-a.vwx」で行った変更を保存しますか?」。見張りが「はい」を `BM_CLICK` → 戻らない |
| 同上（`h-a.vwx`。見張りは押さない） | 同上 | 同じ確認。画面で「はい」をクリック → 戻らない |
| A 無題 event。A→B、終了（見張りは押さない） | `true` | 「名称未設定 2」の確認。画面で「はい」をクリック → 戻らない。保存先の窓は出ない |
| A 保存 → event → `DoMenuName("Undo", 0)`。A→B、終了 | `true`（`u-a.vwx`） | 出る。見張りが「キャンセル」→ 戻った（1283 ms）。GAD は `true` のまま、`CloseDocument()` 1 回（439 ms）で `false` |
| 無題 3 枚（A・B event）。A→B→C | B、`CloseDocument()` で A、もう 1 回で `false`（493・446 ms） | — |
| 無題 A・B（event）と保存済みの C。A→B、C を「閉じる」 | `false`（「閉じる」の戻り値 0。新しい窓なし） | — |

- 「はい」の後: 保存済みの 2 回は `d-a.vwx`・`h-a.vwx` の大きさと更新時刻が変わらず、VW のログは `FILING: closing (4)` の後に
  保存の行が無い。プロセスは残り、ホーム画面のまま。1 回目は CPU がほぼ動かず、メッセージには応えた。
  見た長さは 1 回目が約 3 分、2 回目が 2 分前後、3 回目（無題）が 30 秒余り。どれも強制終了した。
- 最後の形の後、GAD が `false` の状態で `CloseDocument()` を呼ぶと（75 ms）、GAD が `true`・空のパスになった。
- 取り消しは、`DoMenuName("Undo", 0)` が 0、状態バーが「取り消し: ghost」。もう一度呼ぶと（次の実行）0 で、状態バーが
  「取り消しできる処理がありません」。画面に矩形は無かった。カレントレイヤを `FirstMemberObj` / `NextObject` で数えると、
  空 1・矩形の後 2・取り消しの後も 2。
- 下の 3 形は同じ起動で続けて走らせた。片付けた後に新規の図面を開いても落ちなかった（2 回）。

メッセージを回さない回（同じ呼び出しの中で続けて操作した）で読めた GAD: 無題 A（event）→ B を A→B の順で閉じる 4 回とも
`true`（A の名前）。うち `CloseDocument()` で片付けて戻った 2 回は `false`（387・467 ms）。B→A の順（1 回）・1 枚だけ（2 回）は
`false`。閉じた A への `SwitchToOpenFile` は `false`。

メッセージを回さない回では VW が 6 回落ちた（イベントログに残った 2 回は 0xc0000005・実行先 0 番地）。落ちた所:

| 回 | 直前まで | 最後に通った所 |
| --- | --- | --- |
| 1 | 起動直後。A→B で残し、`SwitchToOpenFile(A)` | 片付けの `CloseDocument()` |
| 2 | 残して片付けた（GAD `false`） | 続けて新規を開く |
| 3 | 残して片付け、呼び出しを終えた | 次の呼び出しの前後（新規を開く） |
| 4 | 残したまま（片付けなし） | 続けて新規を開く |
| 5 | 残りなし（1 枚閉じ、新規 1 枚に矩形）で呼び出しを終えた | 次の呼び出しの前後 |
| 6 | 2 枚の A を閉じた（一覧は C だけ） | C の「閉じる」 |

後から閉じる形 → 新規を 2 回開いた対照（メッセージを回さない。残りなし）は落ちなかった。メッセージを回した 6 形（起動 4 回）では
1 度も落ちていない。

#### VW 2026・GPU を有効にした Windows で、メッセージを回さずに回し直した（#356）

**環境**: VW 2026（31.6.0.872399）/ Windows 11 ARM64 の VM。**VM の GPU を有効にした後**（VW は `d3d10warp.dll` を
読み込んでいない）。2026-12-06 01:44〜01:48 JST。[issue #356](https://github.com/min-nano/vectorworks-developer-sdk-reference/issues/356)。
プローブ `ghost-close`（ビルド `ad895d774c95`）を MCP ブリッジのスプールから 5 回。**指示の間に `pump` を挟まない**
（1 回の呼び出しの中で続けて操作した）。確認の見張りは `press cancel`（3 回目だけ `press discard`）。`event` は
undo イベントの中で矩形を 1 つ足す。`drop` は名指した図面を `SwitchToOpenFile` で前へ出して `CloseDocument()`。

| 回 | 指示 | 読めたこと |
| --- | --- | --- |
| 1 | 新規の図面（before）＋ new A・new B → drop A → drop B → try A → close → new C → drop C | 件数 3→2→1、GAD は before（一覧に残っている図面）。閉じた A への `SwitchToOpenFile`=no。close で 1→0、GAD=no。C を閉じても GAD=no |
| 2 | before ＋ new A（event）・new B（event）→ drop before → drop A → drop B → try A → close → new C（event） | 件数 3→2→1→0 で **GAD=yes（A＝「名称未設定 15」）**。前面なしの close（`CloseDocument()` 1 回。481 ms）の後 **GAD=yes（before＝「名称未設定 14」）**。続けて new C で落ちない |
| 3 | `new_document=false`（2 の C が前面。14 は残ったまま）→ closemenu（`DoMenuName("Close", 0)`）→ new D → rect | 保存の確認「ファイル「名称未設定 17」で行った変更を保存しますか?」→ 見張りが「いいえ」→ 件数 1→0・2750 ms・刻み 12。**GAD=no**（14 の残りも消えた） |
| 4・5 | 2 と同じ手順（前の周の図面が 1 枚残るので、件数は 1 で止まる） | 落ちない |

- `CloseDocument()` は 5 回とも `0`（`false`）を返して閉じた。所要は 70〜95 ms（ほかの図面が残る）・615〜656 ms（最後の 1 枚）。
  刻みは 0、保存の確認は 1 度も出ない。
- **VW は 5 回とも落ちなかった**（pid は 01:01 の起動から同じ）。

#### VW 2025・GPU を有効にした Windows でも回し直した（#356）

**環境**: VW 2025（30.8.0 build 841679）/ 上と同じ VM（**GPU を有効にした後**。VW 2025 は `d3d10warp.dll` を読み込んでいない）。
2026-12-06 06:58〜07:03 JST。プローブ `ghost-close`（PR #357 の `109e170`。上の回と同じ中身を戻した）を、2025 の SDK で
ビルドした本体（`399d196a6471`。殻 `e9d935ae1799`）でブリッジのスプールから 5 回。指示は上の 5 回と同じ並び（`pump` なし）。

| 回 | 指示 | 読めたこと |
| --- | --- | --- |
| 1 | 上の 1 と同じ | 件数 3→2→1、GAD は before（「名称未設定 1」）。閉じた A への `SwitchToOpenFile`=no。close で 1→0、GAD=no。C を drop して 1→0、GAD=no |
| 2 | 上の 2 と同じ | 件数 3→2→1→0 で **GAD=yes（A＝「名称未設定 6」）**。try A=no。前面なしの close（`CloseDocument()` 1 回。458 ms）の後 GAD=yes（before＝「名称未設定 5」）。新規 C（event）を開いても落ちない |
| 3 | `new_document=false`（2 の C が前面）→ closemenu → new D → rect | 保存の確認「ファイル「名称未設定 8」で行った変更を保存しますか?」→ 見張りが「いいえ」→ `DoMenuName(Close)=0`・件数 1→0・2444 ms、GAD=no |
| 4・5 | 上の 4・5 と同じ（前の周の図面が 1 枚残る） | 件数 4→3→2→1、最後の close で 1→0、GAD=no。落ちない |

- `CloseDocument()` はどれも `0` を返して閉じた。所要は 91〜256 ms（ほかの図面が残る）・541〜975 ms（最後の 1 枚）。
  刻みは 0、保存の確認は closemenu の 1 回だけ。
- **VW は 5 回とも落ちなかった**（pid は 06:57 の起動から同じ）。終わった後に `Ctrl+Q` で終了し、「名称未設定 17」の確認に
  「いいえ」で正常に終わった。

#### 取り消した後に閉じる形と、確認の「保存」（#323。mac・VW 2026）

**問い**（[issue #323](https://github.com/min-nano/vectorworks-developer-sdk-reference/issues/323) の残り）: 上の Windows の
節で測った「取り消した後に閉じる形」と、終了の確認で保存を押したときを、mac で。

**環境**: VW 2026（31.6.0、build 872399）/ macOS 26.6.2（仮想環境）。プローブ `ghost-close`（本体のビルド
`fa6ac6126d1f`。#321 のプローブにファイルのハッシュを出す行を足したもの）を MCP ブリッジで走らせた＝**殻のタイマーの
刻みの中**。2026-12-05。

**手順**: #321 と同じ（走り出しの新規図面を閉じて 0 枚にし、`OpenDocumentPath(nullptr)` で A・B を開き、
`SwitchToOpenFile` → `CloseDocument()`）。A は `SaveActiveDocumentPath` で一時フォルダへ保存し、undo イベントの中で
矩形を描いた（event）。取り消しは `DoMenuName("Undo", 0)`。「図形の数」はカレントレイヤを `FirstMemberObj` /
`NextObject` で数えた数。終了は `CloseAllFilesAndQuitVectorworks(true, false)` で、見張りのタイマーが出た窓の
文言を書き、指定のボタンを押す。ファイルは大きさ・更新時刻・中身のハッシュ（FNV-1a）を前後で比べた。各形 1 回。

| 形 | 図形の数（保存後 → event → 取り消し） | `Undo` の戻り値 | GAD（0 枚の後） | 終了の確認 | 押した後 |
| --- | --- | --- | --- | --- | --- |
| R1: A 保存 → event → 1.5 秒回す → 取り消し → 1.5 秒回す。A→B（同じ呼び出し） | 1 → 2 → 2 | 0 | `true`（`/Applications/VW2026/u-a.vwx`） | 「ファイル「u-a.vwx」で行った変更を保存しますか?」 | キャンセル → 戻った（1229 ms）。GAD `true` のまま。`CloseDocument()`（8 ms）で `false` |
| R1b: A 保存 → event で呼び出しを終え、次の呼び出しで取り消し 2 回 → A→B | 1 → 2 → 2 → 2 | 0・0 | `true`（`/Applications/VW2026/u2-a.vwx`） | 「ファイル「u2-a.vwx」で行った変更を保存しますか?」 | キャンセル → 戻った（1346 ms）。`CloseDocument()`（13 ms）で `false` |
| R2: A 保存 → event。A→B | 1 → 2 | — | `true`（`/Applications/VW2026/s-a.vwx`） | 「ファイル「s-a.vwx」で行った変更を保存しますか?」 | **保存**（窓が出て 1102 ms 後に押した）→ **VW が落ちた**（SIGSEGV） |

- 確認の窓はどれも `NSAlertPanel`（シートではない）で、文言は「保存しない場合、変更は失われます。」、ボタンは
  「保存」「保存しない」「キャンセル」。窓が出たのは終了を頼んでから 101〜205 ms。
- R1・R1b のファイル: `u-a.vwx` は 33690 バイト・ハッシュ `472a5d6056c78d84`、`u2-a.vwx` は 33695 バイト・
  `71d3affbef14e66c` で、保存の直後と片付けの後で同じ（更新時刻も同じ）。
- 取り消しの効き目は画面で見ていない（ブリッジからは絵が見えない）。図形の数は Windows の回と同じく減らなかった。
- R2 の落ち方: クラッシュレポートは `EXC_BAD_ACCESS`（`KERN_INVALID_ADDRESS at 0x86f`）、落ちたスレッドは
  `Vectorworks` の中 6 段 → プローブの `GcQuit`（`CloseAllFilesAndQuitVectorworks` を呼ぶ所）→ 殻の `RunOne` → 殻の
  タイマー。レポートの時刻は 11:34:43、VW のログでは `FILING: closing (4) file: 's-a.vwx'` の 2 秒後に
  `NNAExceptionHandlerDelegate` が出て終わり、間に保存の行は無い。
- R2 の後のファイル: 一時フォルダの `s-a.vwx` は 33685 バイト・`c972c368e7967314`・更新 11:34:41 で、保存の直後と同じ。
  GAD が指していた `/Applications/VW2026/s-a.vwx` はできていない。同じフォルダの `VW Backup` にあるのは、プローブが
  保存したときのバックアップ（`s-a-バックアップ-20261205113441.vwx`。R1・R1b の分も同様）だけ。
- 無題の図面が残った形で「保存」を押す回は走らせていない（R2 で落ちたため）。

### `.sta` を `OpenDocumentPath` へ渡した実測

`.sta` の拡張子を持つファイルのパスを `OpenDocumentPath` へ渡したときのログ:

```
G3: OpenDocumentPath(.sta, false) = true elapsed=467ms
G3: 開いた後のアクティブ文書: /Applications/VW2026/名称未設定 7（saved=no）
```

アクティブ文書のパスは `.sta` ではなく**無題**（`名称未設定 7` / `saved=no`）だった。

- この `.sta` は、直前まで編集していた文書を `SaveActiveDocumentPath` でその名前に保存した
  もので、中にレイヤ `probe-g1-inner` があった。開いた無題文書のカレントレイヤが
  **その `probe-g1-inner`** だった。
- **`.vwx` を渡したときは無題にならなかった**（アクティブ文書のパスが渡したパスそのもので、
  `saved=yes`）。中身の形式を変えた見本では試していない。

### 既に開いているファイルをもう一度開いた実測

いま開いている文書のファイルを `OpenDocumentPath` へ渡すと **`false`**（20ms、件数も
変わらない）。**閉じてから同じパスを渡すと `true`**（529ms）。

- この調査の 1 度目で「`SaveActiveDocumentPath` で保存 → そのパスを開く」と続けて書いて
  この `false` を踏み、`.sta` の判定を 1 周やり直した。

## 未保存の変更ありを読む口を探した（#240）

**問い**（[issue #240](https://github.com/min-nano/vectorworks-developer-sdk-reference/issues/240)）:
開いている図面のうち、**保存済みの図面を変更した状態（未保存の変更あり）**を SDK から
取れるか。[vectorworks-plugin-command-line-interface](https://github.com/min-nano/vectorworks-plugin-command-line-interface)
の `quit` が、終了を頼む前にダイアログなしで「未保存の変更がある図面」を見つけたい。

### 実測: 正解（「閉じる」で保存の確認が出るか）と突き合わせた

**実測**（VW 2026 / macOS arm64。`probes/runtime/doc-dirty-staged/` をローカルの Claude Code
から MCP ブリッジで回した＝**OS タイマーの刻みの中**（殻の `CFRunLoopTimer`）。ビルド
`3ba4ea7d79bb`。プローブは役目を終えたので削除済み）。

**測り方。** 最初の測定（#241）は 1 回の実行の中で「変更 → 読む」を
していたので、VW が変更ありの印をコマンドや undo イベントの終わりに付けるなら読み損ねて
いる疑いがあった（利用者の指摘）。そこで:

- **1 回の実行で 1 段だけ進める。** ケースごとに「設定の実行（図面を開き、保存済みの
  ケースは別名で保存し、操作を 1 つする）→（取り消しのケースだけ）取り消す実行 →
  確かめる実行」と分け、**読むのは前の実行が返った後**にした。どの段の冒頭でも
  `IsCurrentlyBuildingAnUndoEvent()` は `no`（undo イベントは閉じている）。
- **正解を機械で取る。** 確かめる実行で `DoMenuName("Close", 0)`（メニューの「閉じる」。
  内部名 `Close` で引けた）を呼び、`kCFRunLoopCommonModes` のタイマーから
  `NSApp.modalWindow` を見て、保存の確認が出たかとその文言を記録した（出たら
  `abortModal` で閉じた。VW はこれを「保存しない」として扱い、図面は閉じた）。

| ケース | `outSaved` | `fIsInMemoryOnly` | 窓の「編集済み」 | 「閉じる」で保存の確認 |
| --- | --- | --- | --- | --- |
| 保存済み・無変更 | `yes` | `no` | `no` | **出ない**（91 ms で閉じた） |
| 保存済み・undo イベント付きで矩形 | `yes` | `no` | `yes` | **出た** |
| 保存済み・undo イベント付きで矩形 → 次の実行で `DoMenuName("Undo")` | `yes` | `no` | **`no`** | **出た** |
| 保存済み・`MarkCurrentDocChanged()` | `yes` | `no` | **`no`** | **出た** |
| 保存済み・undo イベントの外で矩形 | `yes` | `no` | `no` | **出ない**（90 ms。矩形は黙って捨てられた） |
| 無題（`OpenDocumentPath(nullptr)`）・無変更 | `no` | `yes` | `yes` | **出た** |
| 無題・undo イベント付きで矩形 | `no` | `yes` | `yes` | 出た |
| 無題・`MarkCurrentDocChanged()` | `no` | `yes` | `yes` | 出た |

確認の文言はどれも「ファイル「…」で行った変更を保存しますか? / 保存しない場合、変更は
失われます。 / [保存] / [保存しない] / [キャンセル]」（呼んでから 91〜145 ms で出た）。

- **`outSaved` と `fIsInMemoryOnly` は、全ケース・全段で `outSaved == !fIsInMemoryOnly`** だった。
  保存済みの 5 ケースはどれも `outSaved=yes`（確認が出た 3 ケースも出なかった 2 ケースも同じ値）。
  実行が返った後に読んでも同じ（同じ実行の中で読んだ #241 の 14 局面とも同じ）。値が変わったのは
  保存した瞬間だけ。
- **窓の「編集済み」**: 取り消した後と `MarkCurrentDocChanged()` の後は `no` なのに確認が出た
  （undo イベント付きの変更で `yes`、取り消すと `no`、`MarkCurrentDocChanged()` では動かない）。
  無題の図面は開いた瞬間から `yes`。
- 変更してから取り消して保存時点の中身に戻しても、確認は出た。確認が出なくなったのは保存したときだけ。
- **undo イベントの外の書き込み**では確認が出ず、閉じると矩形は捨てられた（刻みの中で。[Timers and
  Notifications](../Findings/Timers%20and%20Notifications.md) の 4 の 9 の【推定】をここで測った）。
- **無題の図面は、何もしていなくても確認が出た**（「閉じる」で）。
  - #230 では「新規の図面に刻みの中で線を引いただけでは、終了の確認が出なかった」。その図面は
    ブリッジが既に一時ファイルへ保存していた（ブリッジは実行のたびに自分が開いた図面を保存する。#220 から）。
- **取り消された図形は、保存するまで一覧に残った。** 取り消した後も `FirstMemberObj` /
  `NextObject` で数えた図形数は減らず、上書き保存した瞬間に減った（#242 の段ごとの測定）。
  #241 の測定で「取り消しで戻らない」と記録したのは図形数を数えていたためで、そのとき窓の
  「編集済み」は `no` に戻っていた。残っているのは型 `90` の置き石で、`ForEachObjectN` には
  出ない（[Layer Objects](../Findings/Layer%20Objects.md) の 4。#282）。
- 上の測定はすべて OS タイマーの刻みの中で、落ちず、`GetActiveDocument` は 1 回 7〜94 µs（#241）。
  図面 0 枚・起動直後の刻みでも `GetOpenFilesList()` は落ちなかった
  （[Timers and Notifications](../Findings/Timers%20and%20Notifications.md) の 4 の 1・4 の 8）。
- **同じパスへの上書き保存は通った**（`GSError=0`・パスも変わらない。#241・#242）。
- 正解に使ったのは**「閉じる」の確認**で、**終了（`CloseAllFilesAndQuitVectorworks(true)`）の
  確認ではない**。保存済みの「無変更」「`MarkCurrentDocChanged`」「undo の外の変更」の 3 つは
  #230 の終了の実測と一致した（出ない／出る／出ない）。
- Windows では測っていない。

## 指定した図面を保存する・閉じる（前面に依存せず）

**問い**（[issue #243](https://github.com/min-nano/vectorworks-developer-sdk-reference/issues/243)）:
[vectorworks-plugin-command-line-interface](https://github.com/min-nano/vectorworks-plugin-command-line-interface)
の `save` / `close` は、前面の図面ではなく**引数（パス）で指定した図面**を扱う。その図面を
新しいパスへ保存できるか、保存・閉じるの後に前面を元に戻せるか、「閉じる」で保存の確認が
いつ出るか。

**実測**（VW 2026 / macOS arm64。`probes/runtime/doc-save-close/`・`doc-close-confirm/`・
`doc-close-next-tick/`・`doc-open-for-manual/`・`doc-close-front/` をローカルの Claude Code から
MCP ブリッジで回した＝**OS タイマーの刻みの中**から呼んだ。ビルド `f9a1aa1bf5a2` /
`f94a82d23e07` / `4063818092fa` / `392cdb298a31`。保存の確認と警告のボタンは人が押し、
手で開く・手で閉じるの組み合わせは人が操作して目視した。プローブは役目を終えたので削除済み）。

### 手順——`GetOpenFilesList` で引き、`SwitchToOpenFile` で前へ出し、前面を戻す

プローブが呼んだ順:

```cpp
// 1. 前面を覚える（fileRef とカレントレイヤ）
// 2. GetOpenFilesList から、パスが一致する項目の fFileRef を引く
gSDK->SwitchToOpenFile(targetRef);
gSDK->SaveActiveDocumentPath(fileID);   // 保存（新しいパス / 自分のパス）
gSDK->DoMenuName("Close", 0);           // 閉じる（確認が出うる。下記）
// 3. 閉じた後の前面は「元の前面」とは限らない → 覚えた fileRef へ戻す
gSDK->SwitchToOpenFile(originRef);
```

- 裏の図面へ切り替えて保存し、元の図面へ `SwitchToOpenFile` で戻すと、
  アクティブの `fileRef` も**カレントレイヤのハンドルも**元どおりだった。裏の図面を閉じた後に
  戻しても同じ（カレントレイヤは同じハンドル）。
- 前面の図面を「閉じる」と、アクティブは**別の図面**（この実測ではいちばん最近開いた図面）になった。
- 同じファイル名 `same.vwx` を別のフォルダに保存した 2 枚は、`GetOpenFilesList` のパスで
  見分けられた（名前は同じ）。無題の図面のパスは「アプリケーションのフォルダ＋名称未設定 N」
  （`/Applications/VW2026/名称未設定 15` / `16` …）で、N はセッション全体の連番（上記
  「カレント文書と…」のとおり）。開いている間は重ならなかった。その名前のファイルは存在しない。

### `SaveActiveDocumentPath` を新しいパス・既存のファイルへ呼んだ実測

| 保存する図面 | 保存先 | `GSError` | 所要 | ダイアログ | 保存後 |
| --- | --- | --- | --- | --- | --- |
| 無題（未保存） | **まだ無いパス** | **0** | 34 / 25 / 27 / 28 ms | なし | 図面のパスが保存先になり、`fIsInMemoryOnly=no`・`outSaved=yes` |
| 保存済み | **まだ無いパス**（別名保存） | **0** | 21 / 68 ms | なし | **図面のパスが保存先へ移る**。元のファイルはそのまま（大きさ・更新時刻とも不変） |
| 保存済み | 自分のパス（上書き保存） | 0 | 43 ms | なし | パスは変わらない（#240 と同じ） |
| 保存済み | **ディスクにあるが開いていない**ファイル | **50331649**（`0x03000001`） | 5 ms | **なし** | 何も起きない（保存先も図面も不変） |
| 無題 | 同上 | **50331649** | 3 ms | **なし** | 同上 |
| 無題 | **別の図面が開いている**ファイル | **50331649** | （人待ち） | **警告「このファイルはすでに開かれています。」**（OK だけ） | 何も起きない |

- 別名保存した後、元のファイルは保存した時点の中身のまま残り、**別の図面として開き直せた**
  （図形数も保存した時点の 2 つ。開き直した図面には新しい `fileRef` が付く）。
- 開いているファイルが保存先のときは、警告のダイアログが出て、人が OK を押すまで戻らなかった。
- 「消してから保存」は試していない。
- 殻のブリッジの「既にあるファイルへの別名保存は通らなかった」（`plugin/src/McpBridge.cpp`）は
  この 50331649 の場面である。
- 保存先が一時フォルダ（`$TMPDIR` の下）でも通った。
- 親のフォルダはあるが書き込めない場面は、下の「[新しいパスへの保存で、親のフォルダに書き込めないとき（#304）](#新しいパスへの保存で親のフォルダに書き込めないとき304)」。

### 「閉じる」（`DoMenuName("Close", 0)`）で確認が出るかの実測

閉じたかは `GetOpenFilesList` の件数と、対象の `fileRef` が残っているかで見た。戻り値は
**どの回も 0**（閉じても、確認をキャンセルしても）。

| 閉じた図面 | 保存の確認 | 所要 | 結果 |
| --- | --- | --- | --- |
| 新しいパスへ保存した直後（別名保存した図面・無題から保存した図面） | **出ない** | 154 / 110 ms | 閉じた（件数 −1） |
| 裏から呼び出して保存した直後 | **出ない** | 73 ms | 閉じた |
| **開き直して**、自分のパスへ上書き保存した直後 | **出ない** | 81 ms | 閉じた |
| **保存済みのファイルを `OpenDocumentPath` で開いただけ**（何もしていない） | **出た**（「ファイル『q1-untitled.vwx』で行った変更を保存しますか?」） | （人待ち） | キャンセル → **戻る。図面は残る** |
| 同上（別のファイルで再現） | **出た** | （人待ち） | キャンセル → 戻る。図面は残る |
| 無題・無変更 | **出た** | （人待ち） | キャンセル → 戻る。図面は残る |
| **保存した後に矩形を足した**（undo イベントの外） | **出ない** | **73 ms** | **閉じた——足した矩形は黙って捨てられた** |
| **前の実行で**保存して矩形を足し、制御を返してから閉じた | **出ない** | 75 ms | 閉じた（矩形は捨てられた。#242 と同じ） |
| **前の実行で**開き直し、制御を返してから閉じた | **出た** | （人待ち） | キャンセル → 戻る。図面は残る |
| **前の実行で**保存し、制御を返してから閉じた（対照） | 出ない | 83 ms | 閉じた |

- 刻みの中から呼んで落ちなかった。確認が出たときは、**人が押すまで呼び出しから戻らなかった**
  （刻みの中の処理がその間止まる）。**キャンセルすると呼び出しは戻り、図面は残った**
  （件数が減っていない）。
- `OpenDocumentPath` で開いた保存済みの図面は、何もしなくても確認が出た。
  3 回とも再現した（別のファイル・別の走行。**開いた実行が返り、Vectorworks に制御が戻った後に
  閉じても出た**）。開き方と閉じ方を入れ替えて切り分けた:

  | 開き方 ＼ 閉じ方 | 人が「閉じる」（⌘W） | `DoMenuName("Close", 0)` |
  | --- | --- | --- |
  | 人が「開く」で開いた | **出ない**（人の目視） | **出ない**（182 ms で閉じた） |
  | `OpenDocumentPath(<.vwx>, false)` で開いた | **出た**（人の目視。文言は上と同じ） | **出た**（3 回） |

  開いた後に**同じパスへ上書き保存してから**閉じると出なかった。試したのは、そのセッションで
  プローブが保存したばかりの `.vwx` だけ（版の古いファイルでは試していない）。
- 保存した後に `CreateRectangle`（undo イベントの外）した図面は、同じ実行の中で閉じても、
  **制御を返した後の実行で閉じても**確認なしに閉じた。上記「[未保存の変更ありを読む口を探した（#240）](#未保存の変更ありを読む口を探した240)」
  （#242）の「保存済み・undo イベントの外で矩形」と同じ結果。

### Windows での実測（#283）

**問い**（[issue #283](https://github.com/min-nano/vectorworks-developer-sdk-reference/issues/283)）:
上の mac の結果が Windows でも成り立つか。特に無題の図面のパスの形・保存先の衝突・「閉じる」の
確認と、その最中の `SetTimer` の刻みの入り直し。

**実測**（VW 2026 Update 6 / Windows 11 ARM64 の VM・x64 エミュレーション。
`probes/runtime/doc-save-close-win/` をローカルの Claude Code から MCP ブリッジのスプールを
直に叩いて回した＝**殻の `SetTimer` の刻みの中**から呼んだ。ビルド `6f0d1d834668` /
`fea45db5c62e` / `509e303738a4` の 3 周（3 周目は 2 周目の取り違えを直した版）。
**ダイアログは人が押さず、呼び出しの間だけプローブが仕掛けた「見張り」の `SetTimer`（100 ms）の刻みが、出た窓の文字（タイトル・子の
ID / 文字）をログへ書き、1 秒見せてから `BM_CLICK` で押した**（保存の確認は「キャンセル」
だけ）。プローブは役目を終えたので削除済み）。

#### 図面のパスの形（Windows）

```
無題       C:\Program Files\VW2026\名称未設定 2            ← アプリケーションのフォルダ＋名称未設定 N
保存済み   C:\Users\h-ikeda\AppData\Local\Temp\VwSdkProbes-dsw-…\q1-untitled.vwx
'/' で渡す  C:\Users\…\VwSdkProbes-dsw-…\q-slash.vwx        ← '\' になる（IFileIdentifier::Set の時点で）
c:\ で渡す  c:\Users\…\VwSdkProbes-dsw-…\Q-Lower.vwx        ← ドライブ文字も名前の大小もそのまま
8.3 で渡す  C:\Users\h-ikeda\AppData\Local\Temp\VWSDKP~3\q-short.vwx   ← 長い名前に直らない
```

- 無題の図面のパスは `C:\Program Files\VW2026\名称未設定 N`。その名前のファイルは存在しない。
  N は閉じても戻らなかった（同じ起動の中で 1 → 22 まで進んだ。他のセッションが開いた分も
  数に入る）。区切りは `\`、拡張子は付かない。
- 保存済みの図面のパスは、`SaveActiveDocumentPath` に渡した文字列がそのまま
  `GetOpenFilesList` に出た。直ったのは区切りだけ（`/` は `IFileIdentifier::Set` の読み戻しで
  既に `\`）。ドライブ文字の大小（`c:\`）・名前の大小（`Q-Lower.vwx`）・8.3 の短い名前
  （`VWSDKP~3`）は直らなかった。
- `fIsInMemoryOnly` は保存の前 `yes`・後 `no`、`GetActiveDocument` の `outSaved` も保存の後
  `yes`（mac と同じ）。
- **349 文字のパスへの保存**: `GSError=50331649`、6 ms、ダイアログなし、ファイルもできない
  （`LongPathsEnabled=0` の環境）。ちょうど 260 文字は測っていない。

#### 保存先が既にあるときの実測（Windows）

（どれも無題の図面から。`GSError` はすべて **50331649**＝`0x03000001`、図面もファイルも不変）

| 保存先 | ダイアログ | 所要 |
| --- | --- | --- |
| ディスクにあるが開いていない | なし | 3 ms |
| 同上、名前を大文字に（`Q3-BACKGROUND.VWX`） | なし | 14 ms |
| **別の図面が開いているファイル（同じ文字列）** | **警告「このファイルはすでに開かれています。」（OK だけ）** | 2682 ms（OK を押すまで） |
| 同上、`/` 区切りで渡す | **警告**（読み戻しの時点で同じ文字列になるため） | 1484 ms |
| 同上、**小文字のドライブで開いている図面を、その文字列のまま** | **警告** | 1385 ms |
| 同上、**名前を大文字に** | **なし** | 3 ms |
| 同上、**ドライブだけ小文字に** | **なし** | 5 ms |
| 同上、**8.3 で開いている図面を長い名前で**／**長い名前で開いている図面を 8.3 で** | **なし** | 2 / 3 ms |
| **自分のパスを、名前を大文字にして**（上書き保存のつもり） | なし | 7 ms——**上書きにならない** |
| 自分のパス（同じ文字列） | — | `GSError=0`（上書き保存） |

- 警告の最中も見張りの刻みは届いた（11〜12 回。下記「閉じる」と同じ）。

#### 「閉じる」（`DoMenuName("Close", 0)`）の実測（Windows）

- 内部名 `Close` は Windows でも引けた。戻り値はどの回も 0。
- 確認が出ない: 新しいパスへ保存した直後・裏から呼び出して保存した直後・`OpenDocumentPath` で
  開き直して上書き保存した直後（189〜354 ms で閉じた。件数 −1）。
- 確認が出る: **無題・無変更**（「ファイル『名称未設定 9』で行った変更を保存しますか?」）と、
  **`OpenDocumentPath` で開いただけ**の保存済みの図面（「ファイル『q3-background.vwx』で
  行った変更を保存しますか?」）。窓は題 `Vectorworks` の `#32770`、ボタンは
  「はい(&Y)」＝ID 1・「キャンセル」＝ID 6・「いいえ(&N)」＝ID 7（標準の `IDCANCEL`＝2 ではない）、
  補足「保存しない場合、変更は失われます。」。**「キャンセル」を押すと呼び出しは戻り
  （1.6〜1.9 秒、うち 1 秒は見張りが待たせた分）、図面は残る**（件数が減らない）。
- **確認の最中、`SetTimer` の刻みは配られた。** 呼び出しの間だけ仕掛けた見張りは、確認の
  最中に 12〜13 回刻んだ（確認の出ない呼び出しでは 0 回）。**`Close` を呼んだ `SetTimer` の
  刻み自身も入り直した**——プローブの「駆動」タイマー（50 ms）の刻みから `Close` を呼ぶと、
  その呼び出しの最中に同じタイマーが **16 / 19 / 16 回**入り直した（3 周。初回は呼び出しの 0.3〜0.4 秒後
  ＝確認が出た直後）。`CloseAllFilesAndQuitVectorworks` の確認（[Timers and
  Notifications](../Findings/Timers%20and%20Notifications.md) の 4 の 9。#230）でも同じ入り直しを測っている。
  mac は入り直さない（同じ節）。

#### 前面を戻す

- 裏の図面を保存して元の図面へ `SwitchToOpenFile` で戻すと、アクティブの `fileRef` も
  **カレントレイヤのハンドルも**元どおり（mac と同じ）。裏の図面を閉じた後に戻しても同じ。
- **前面の図面を閉じると、前へ出たのは別の図面**（元の前面ではない。3 例とも、直前まで裏に
  あった作業用の図面が出た）。そこから元の図面へ `SwitchToOpenFile` で戻すと、`fileRef` も
  カレントレイヤのハンドルも元どおり（mac と同じ。3 周目で確かめた——1・2 周目は測り方の誤りと上限で読めなかった）。

#### 9 枚目の図面を開いた実測（Windows）

- 8 枚開いた状態で `OpenDocumentPath(<.vwx>, false)` を呼ぶと、警告「これ以上用紙を開けません。
  新たに用紙を開くには現在開いている用紙を1枚以上閉じてください。」（OK だけ）が出て、押すまで
  戻らない。戻り値は `false`。
- **`OpenDocumentPath(nullptr, false)`（新規）だと、同じ警告を出したうえで `true` を返した**
  ——図面は開いておらず、前面も元のまま。プローブはこれで「新しい図面」を走り出しの図面と
  取り違え、そちらを保存して閉じてしまった。
- 上限は 8 枚（1 周目は 8 枚まで開け、2 周目は他のセッションの図面が残っていて 8 枚の状態から 9 枚目で止まった）。mac で
  同じ上限があるかは測っていない（#243 の実測は 8 枚に届いていない）。

### 大きな図面の保存・閉じるの所要（#290。mac。Windows は下の節。実務の図面は測っていない）

**問い**（[issue #290](https://github.com/min-nano/vectorworks-developer-sdk-reference/issues/290)）:
`close` / `save` は戻った直後に `GetOpenFilesList` を読んで成否を決める。大きな図面でも、それは
呼び出しの中で終わっているか。最中にイベントを回すか。どれだけかかるか。応答なしになるか。

**実測**（VW 2026（31.6.0）/ macOS 27.0.1 arm64 の**仮想マシン**・メモリ 8 GB・スワップなし。
`probes/runtime/doc-large/`（役目を終えたので削除済み）を MCP ブリッジで回した＝**OS タイマーの刻みの中**から
呼んだ。ビルド `9f0bc62d52c5` / `406201b53c5d`）。**測った図面は 2 種類で、どちらも実務の図面ではない**:
VW 同梱ライブラリのコピー（270 MB。図形 5 個で、大半はテクスチャなどのリソース）と、プローブが
作った合成の図面（図形は多いが 51 MB まで）。

**戻った直後の状態と、最中のタイマー**

- 閉じる・上書き保存・別名保存のすべての回で、戻った直後の
  `GetOpenFilesList` は最終の状態だった（閉じた図面は消え、保存した図面はパスが新しく
  `fIsInMemoryOnly=no`）。保存したファイルの大きさ・更新時刻・ハッシュは、戻った直後と、ランループを
  最長 13 秒回した後とで同じだった。
- ダイアログが出ない限り、最中に仕掛けた 100 ms のタイマーは、共通モード・
  既定のモードとも**すべての回で 0 回**だった。最も長い回では 8.5 秒、何も刻まない。

**所要**（呼び出しの実時間。ms）

| 図面 | ファイル | 別名保存 | 上書き保存 | 閉じる（描画前） | 閉じる（描画後） | 開く |
| --- | --- | --- | --- | --- | --- | --- |
| 同梱ライブラリ（図形 5） | 270 MB | 284 | **1860** | 102 | — | 2739（通知の応答待ちを含む） |
| 合成: 矩形 10 万・シンボル 1 万 | 12.8 MB | 284 / 326 | 372 | 583 / 598 | — | 1843 |
| 合成: 矩形 20 万・シンボル 2 万（22.4 万件） | 24〜26 MB | 614 / 661 | 686〜860 | 1092 / 1172 | **5760〜8549**（5 回） | 2212〜4024 |
| 合成: 矩形 40 万・シンボル 4 万 | 51 MB | 1035 / 1893 | 1335 | 2306 / 2729 | — | 7210 |
| 対照: 無題から保存した小さな図面 | 42 KB | 43 | 19 | 112 | — | — |

- 図形を 4 倍にすると、閉じるのも保存もほぼ 4 倍になった。270 MB でも図形が 5 個なら閉じるのは 102 ms だった。
  図形数との比例は 3 点だけの観察である。
- 同じ図面を同じ刻みの中で「開く→保存→閉じる」と 1092 / 1172 ms、ランループを 40 秒回して描かせてから
  だと 6709 / 8549 ms（5〜7 倍）。理由は確かめていない。回した時間が足りず描き終わる前に閉じた
  965 ms の回もある。

**描画**（22.4 万件の図面を開いて保存した後、ランループを 40 秒回した。2 回）

- 刻みが初めて届くのが **14.4 / 14.8 秒後**、次が 16.5 秒後、その次が **25.1 秒後**。以後は 100 ms 間隔に
  戻った。その間、メインスレッドで `MTKView` の描画がメインキューから走っていた（`sample` で確認）。
- 乱数の頂点で作った 1000 頂点の自己交差した多角形 1000 個の図面は、保存は
  812 ms で通ったのに、その後の描画（`gluTessEndPolygon`）が **30 分以上終わらず**、`SIGTERM` でも止まらな
  かった。

**応答なし（mac）**

- 判定は WindowServer の `CGSEventIsAppUnresponsive` を別スレッドから読んだ（非公開の口）。対照として
  メインスレッドを止めると、**イベントが溜まっていなければ 8 秒止めても `no`、自分へマウス移動を送ると
  5.9 秒で `yes`** になった。
- ここで測った保存（最長 1.9 秒）では 1 度も出ていない。
  閉じる（描画後の 5.8〜8.5 秒）と描画の間は、イベントが溜まっていれば `yes` になった（11.5〜25.4 秒など）。

**ファイルの書かれ方**

- **別名保存は保存先へ直に書いた。** 書いている最中の大きさが見えた（270 MB で 114 MB → 199 MB → 265 MB →
  確定）。
- **上書き保存は `<名前>-VWTMP.swap` へ書いてから置き換えた。** 元のファイルは最後まで元の中身のままで、
  置き換えの瞬間に **1 度だけ、パスにファイルが無い時点を見た**（1 回。`size=-1`）。
- ロック `.<名前>.lck` は図面のパスに付いて動いた（別名保存で新しいパスへ移り、閉じる途中で消える）。
- **保存すると同じフォルダに `VW Backup/<名前>-バックアップ-<日時>.vwx` ができた**（270 MB の図面なら
  270 MB のコピー）。環境設定で変わるかは確かめていない。

**測っていないもの・測れなかったもの**

- **実務の図面は測らないまま打ち切った。** 調査用に用意できないため（#290 の判断。Windows も同じ）。参照・
  レンダリングされたビューポート・数百 MB の図形データは入っていない。
  合成の図面にビューポートを 6 枚足して隠線消去を指定したが、`UpdateViewport` は 8 ms で戻りファイルも
  約 0.2 MB しか増えなかった。
- 所要は仮想マシンの値である。
- **図形 220 万件の合成図面では OS ごと再起動した。** 再起動の前に `shutdown` の記録が無く、panic の
  レポートも OOM のログも残っていない（原因は確定していない）。22.4 万件を
  描いた時点で VW の RSS が最大 2792 MB（描かなかった 44 万件では 2447 MB）、機械は 8 GB・スワップなし。

### 大きな図面の保存・閉じるの所要（Windows。#290。実務の図面は測っていない）

**実測**（VW 2026（31.6.0.872399）/ Windows 11 Pro 10.0.26200 ARM64 の**仮想マシン**・x64 エミュレーション・
**3D アクセラレーションなし**（描画は WARP）・メモリ 8 GB・ページファイルあり。`probes/runtime/doc-large/` を
ブリッジで回した＝**`SetTimer` の刻みの中**から呼んだ。ビルド `1c82910f9ec1`）。図面は mac と同じ同梱
ライブラリ（270 MB）と合成の図面（定義 100 個。mac の合成とは定義の数が違うかもしれないので、件数で見る）。

**戻った直後の状態と、最中のタイマー**

- 閉じる・上書き保存・別名保存のすべての回で、戻った直後の
  `GetOpenFilesList` は最終の状態だった（閉じた図面は消え、保存した図面はパスが新しく
  `fIsInMemoryOnly=no`）。ファイルの大きさ・更新時刻・ハッシュは、戻った直後とメッセージを回した後
  （270 MB は 0.5〜3 秒、11 万件は 2 秒）とで同じだった。
- 100 ms のタイマーは保存・閉じるの**すべての回で 0 回**（最長は描画後の閉じるの 10.6 秒）。
  刻んだのはダイアログが出ている間だけで、窓が出る直前から 100 ms ごとに刻んだ（保存の確認。開くときの
  「プロダクト保護されています」も同じ）。

**所要**（呼び出しの実時間。ms。ダイアログは見張りが 1 秒見せてから押した）

| 図面 | ファイル | 別名保存 | 上書き保存 | 閉じる（描画前） | 閉じる（描画後） | 開く |
| --- | --- | --- | --- | --- | --- | --- |
| 同梱ライブラリ（図形 5） | 270 MB | 2298 | **4540〜5096**（4 回） | — | 413 / 609 | 7612 / 7875（確認の窓の 1 秒を含む） |
| 合成: 11.2 万件（矩形 10 万・シンボル 1 万） | 11.3〜11.8 MB | 1230 / 1909 | 1206〜1769（6 回） | 961〜1449（3 回） | **9278 / 10636 / 12505** | 6967〜14111（4 回） |
| 合成: 22.2 万件（矩形 20 万・シンボル 2 万） | 22.4〜22.9 MB | 2269 | 2348 / 2387 | 2210 / 2220 | 測れず（下記） | 9473〜12310（3 回） |
| 合成: 44.2 万件（矩形 40 万・シンボル 4 万） | 44.5〜45 MB | 4957 | 5000 / 5023 | 4101 / 5113 | — | 21681 |
| 対照: 矩形 10 個 | 33〜48 KB | 79 | 61 | 385 / 1061 | — | 1118 |

- 図形を 4 倍にすると、閉じるのも保存もほぼ 4 倍（mac と同じ。3 点だけの観察）。270 MB でも図形が 5 個なら
  閉じるのは 0.4〜0.6 秒。
- 描画された図面を閉じると約 10 倍かかった（11.2 万件で 1 秒台 → 9.3〜12.5 秒）。mac は 5〜7 倍。この VM は
  ソフトウェア描画。
- 270 MB の上書き保存では、`-VWTMP.swap` が 1.7〜1.9 秒で現れ、3.5〜3.6 秒で置き換わり、戻るのは 4.5〜5.1 秒
  （呼び出しの後半の約 1〜1.5 秒はファイルに触っていない）。

**閉じる呼び出しの中の描画**（どちらも 1 回の観察）

- **保存の確認が出るまでに 31.8 秒かかった。** 11.2 万件の図面を開いて、描画させずに同じ刻みの中で閉じた
  （開いただけでも確認が出るのは[上の表](#指定した図面を保存する閉じる前面に依存せず)のとおり）。
  矩形 10 個の対照では 0.6 秒。その間 `SetTimer` は刻まない。確認をキャンセルして戻ったのは 34.6 秒後。
- **空の図面を閉じるのに 6.9 秒かかった。** 後ろに描画前の 11.2 万件の図面があり、それが前面へ出た。
  ほかの図面が無ければ閉じるだけの呼び出しは 0.4〜1 秒。
- どちらも描画を見て確かめてはいない。同じ 11.2 万件でも「開く→保存→閉じる」と確認を出さずに閉じれば 1.1 秒、
  矩形 10 個では起きない。

**描画**（11.2 万件を開き、メッセージを 60 秒回した。2 回）

- **刻みが初めて届くのが 26.3 / 21.5 秒後**（開く呼び出しの 7.0 / 14.1 秒の後の別の時間）。以後は 100 ms 間隔に
  戻った。
- **22.2 万件の描画は測れなかった。** 2 回とも 60 秒回す途中で、システムのコミットが上限（13.0 GB）の 95% に
  達し、**こちらの見張りが VW を止めた**（落ちたのではない）。コミットは VW なしで 5.0 GB、VW を起動しただけで
  8.5 GB。ソフトウェア描画の分だけ多く要るのかは確かめていない。

**VM の GPU を有効にした後（#356）**

（VW 2026（31.6.0.872399）。同じ VM で GPU を有効にした後（VW は `d3d10warp.dll` を読み込んでいない）。
2026-12-06 01:48〜01:58 JST。[issue #356](https://github.com/min-nano/vectorworks-developer-sdk-reference/issues/356)。
`doc-large`（ビルド `ad895d774c95`）を MCP ブリッジのスプールから 4 回。メモリの見張りは置かず、
システムのコミットを 5 秒ごとに読んだ。）

| 図面 | 作る（矩形 / シンボル） | 別名保存 | 描かせた後の最初の刻み | 閉じる（描画後） | 開く | 開いた後の最初の刻み | 上書き保存 |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 11.2 万件（矩形 10 万・シンボル 1 万） | 5301 / 3296 | 1162（11,290,960 B） | 28914 | **16075 / 19174 / 17136** | 8659 / 5760 | **31441 / 36231** | 1654 / 1498 |
| 22.2 万件（矩形 20 万・シンボル 2 万） | 11786 / 6308 | 2385（22,346,670 B） | **74458** | **33669 / 50329** | 14992 | **84078** | 3394 |

（ms。「最初の刻み」は `follow` / `pump` でメッセージを回し始めてから、`SetTimer` の刻みが最初に届くまで。）

- 11.2 万件の別名保存の最中、`IsHungAppWindow=yes` が 51 ms 目から出た。描かせた後の最初の刻みを待つ間の
  応答なしは 17.1〜26.0 秒、開いた後は 19.8〜28.6 秒。
- 開いて描画前に閉じようとすると、保存の確認「ファイル「l112.vwx」で行った変更を保存しますか?」が出て、見張りが
  キャンセルした（閉じない）。開いたままもう一度開くと `false`（もう開いている）。そこで上書き保存してから閉じた。
- 22.2 万件: 描かせた後の閉じる 33.7 秒 → 開く 15.0 秒 → 最初の刻み 84.1 秒（メッセージを回すのを 60 秒で
  打ち切る作りだが、刻みが届くまで戻らなかった）→ 上書き保存 3.4 秒 → 閉じる 50.3 秒。
- **システムのコミット**: 走らせる前は VW の private 4.1 GB・コミット 10.7 / 13.3 GB（80%）。22.2 万件の間に最大
  98%（14.0 / 14.3 GB）まで上がり、ページファイルが 15.3 GB まで伸び、その後 14.2 GB。**VW は落ちなかった。**

**応答なし（Windows）**

- 判定は別スレッドから `IsHungAppWindow`（200 ms ごと）と、.NET の `Process.Responding` と同じ
  `SendMessageTimeout(WM_NULL, SMTO_ABORTIFHUNG, 5 秒)`。対照にメインスレッドを 12 秒止めると、
  **こちらから入力を送らなくても** `IsHungAppWindow=yes` が 4.8 秒、`Responding=no` が 5.0 秒で出た（mac は
  イベントが溜まっていないと出ない）。
- 測定の直前にメッセージを回した回では、270 MB の上書き保存（5.05 / 5.10 秒）で
  呼び出しの 4.8 / 5.0 秒目に `yes`、描画後の閉じる（9.3 / 10.6 秒）で 8.9 / 4.9 秒目に `yes`。閉じるの 10.6 秒の回は
  5.1 秒目にいったん `no` へ戻り、10.1 秒目に再び `yes` になった。それより短い呼び出しでは出なかった。
- **測り方の影響**: ログの `Responding=no` が 5 秒ちょうどに出ている回がある。見張りの
  スレッドの `join` が、送った `WM_NULL` の時間切れまでメインスレッドを止める（1.3 秒の保存の後にも出た）。
  また `IsHungAppWindow` は最後にメッセージを回してからの時間で決まるので、**同じ刻みの中の前の処理の時間も
  含む**。刻みの中で連続して呼ぶ `follow 0` の回の応答なしの列は、この影響を含む。

**ファイルの書かれ方**は mac と同じ

- **別名保存は保存先へ直に書いた**（270 MB で 8.8 MB → 32 MB → … → 確定の順に見える。確定は 0.88 秒で、
  呼び出しが戻るのは 2.3 秒）。
- **上書き保存は `<名前>-VWTMP.swap` へ書いてから置き換えた。** 測った回では、パスにファイルが無い時点は
  **見なかった**（mac は 1 回見た）。
- `.<名前>.lck` は図面のパスに付いて動き、閉じる途中で消えた。`VW Backup/` のコピーも同じようにできた。

**測っていないもの**

- **実務の図面は mac と同じく測らないまま打ち切った**（参照・レンダリングされたビューポート・数百 MB の図形データ）。
- 所要は 3D アクセラレーションのない ARM の VM でのエミュレーションの値である。

## 利用者の図面を上書き保存する——ダイアログが出る場面と、保存先の文字列（#288）

**問い**（[issue #288](https://github.com/min-nano/vectorworks-developer-sdk-reference/issues/288)）:
#243・#283 で試したのはプローブが保存したばかりの `.vwx` だけだった。古い版のファイル・読み取り
専用のファイル・ほかで開かれているファイルを、OS タイマーの刻みの中から自分のパスへ上書き保存
すると何が起きるか。保存先 `to` の形と、「すでに開かれています」の比べ方。取り消しの段は
[Undo](../Findings/Undo.md)。

**この節の表は mac の実測**（VW 2026。保存したファイルのヘッダは `VW31.6.0` / macOS。`probes/runtime/save-dialogs/`
をブリッジの刻みの中から走らせた。ビルド `4bfd53247661` / `ed22904f34e7` / `017577ba80d6`。プローブは役目を終えたので削除済み）。**Windows は測れた範囲を
下の「Windows——測れた範囲」に分けて書いた**（3D アクセラレーションの無い VM で、測れない場面がある）。
保存の呼び出しの間だけ共通モードの `CFRunLoopTimer`（100 ms）を仕掛け、**出た窓の文字をログへ書いて
「OK」を押した**。人が開く場面は `open -a`（Finder で開くのと同じ入口）で開き、開くときの確認は
画面の操作で押した（人の手ではない）。

### 古い版・読み取り専用・使用中のファイルを開いた実測

| ファイル | 人が開く（`open -a`） | `OpenDocumentPath(<P>, false)` | 開いた図面のパス | `fIsInMemoryOnly` |
| --- | --- | --- | --- | --- |
| **古い版**（「取り出す > Vectorworks 2024」で作った） | **確認**「このファイルは古いバージョンの Vectorworks で作成されました。ファイルは変換され、以下の新しい名前で開かれます。 `:v2024 v2026.vwx`」（設定…(S) / キャンセル / OK） | **確認なし**（343 ms） | `/Applications/VW2026/v2024 v2026.vwx` | **yes** |
| **読み取り専用**（`chmod a-w`） | **確認**「ファイルがロックされています。このファイルのコピーを新しい名前で開きますか?」（いいえ(N) / はい(Y)） | **確認なし**（305 ms） | `/Applications/VW2026/ro コピー 1` | **yes** |
| **ほかの Vectorworks が開いている** | **確認**「このファイルは現在、Vectorworksのコンピューター（Vectorworksの仮想マシン）で使用中です。 新しい名前でファイルのコピーを開きますか?」（詳細... / いいえ(N) / はい(Y)） | **確認なし**（412 ms） | `/Applications/VW2026/held コピー 1` | **yes** |

- 図形は元のファイルのまま読めた（`list` で確かめた）。元のファイルは大きさ・更新時刻・ハッシュとも不変。
- `OpenDocumentPath` は確認を出さずにコピーで開き、戻り値は `true` だった。
- 変換後の名前のファイル（`v2024 v2026.vwx`）は、開いた時点では**元のフォルダにできない**。

### 同じ名前のコピーを 2 枚開いた実測（#326）

**Windows**: VW 2025（30.8.0 build 841679）/ Windows 11 Pro 10.0.26300（ARM64 の仮想マシン）。2026-12-04。VW は High で動く。
プローブ `copy-names`（PR #331 のコミット `4457fa7`。2025 の SDK でビルドした本体 `cb801d773684`）を、ブリッジの `vw_run_probe`
（`new_document=true`）で 3 回走らせた。1 回目（本体 `ff456b963fcd`・コミット `f05e31e`）は古い版の見本を取り違え、2 回目は見本を作れず、
3 回目で古い版まで測れた。無題・読み取り専用・使用中の結果は 3 回とも同じ形だった。

手順（コードの要点）:

1. 無題: `OpenDocumentPath(nullptr, false)` で 3 枚（U1〜U3）→ 2 枚目を閉じて U4 → U4 を閉じて U5 → 全部閉じて U6。U6 を `a\ro.vwx` へ保存して見本にする。
   開くたびに `CreateLayer` で固有の名前のレイヤ（目印 `cn-<連番>-<札>`）を足す。
2. 種類ごとに、`<作業用>\a\<名前>.vwx`（A）・`<作業用>\b\<名前>.vwx`（B）・`<作業用>\a\<別の名前>.vwx`（X）・もう一度 A（A2）を
   `OpenDocumentPath(<P>, false)` で開き、`GetOpenFilesList` のパス・`fFileRef`・`fIsInMemoryOnly` を並べる。
   開いた全部へ `SwitchToOpenFile(fileRef)` → 前面の目印のレイヤを読む（行きと帰りの 2 往復）。
   A を `CloseDocument()` で閉じて同じことをし、A をもう一度開く（A3）。B を `<作業用>\out\<名前>-saved.vwx` へ `SaveActiveDocumentPath`。
3. 読み取り専用は属性で（`permissions` で書き込みを外す）。使用中はプローブ自身が `FileAccess.ReadWrite`・`FileShare.Read` で握る。
4. 古い版の見本: 1 回目は `Libraries` の中の小さな `.vwx` のうち、先頭の最初の `VW<版>` が 30 未満のもの
   （`Defaults\ConnectCAD\Device\Devices.vwx`。先頭は `VW27.0.0 VW30.0.0`——2022 で作り 2025 で保存したもの）を選んだ。
   2 回目は新規の図面を `ExportDocument(<P>, version)` で書き出した。3 回目は 2 回目に書けた `export-29.vwx` を
   `%TEMP%\VwSdkProbes-copy-names-old.vwx` に置いた。

無題（1 回目）:

| 段 | 開いている無題（fileRef: パス） |
| --- | --- |
| 走り出し | 2: 名称未設定 1 |
| U1〜U3 | 5: 名称未設定 2・6: 名称未設定 3・7: 名称未設定 4 |
| U2 を閉じて U4 | 5・7・**8: 名称未設定 5** |
| U4 を閉じて U5 | 5・7・**9: 名称未設定 6** |
| 全部閉じて U6 | **10: 名称未設定 7** |

- 2 回目は「名称未設定 8」から始まった（同じ起動の続き）。

読み取り専用・使用中（1 回目。`<作業用>` は `%TEMP%\VwSdkProbes-copy-names-17963406474`）:

| 開いたもの | 読み取り専用のパス | 使用中のパス | 所要 |
| --- | --- | --- | --- |
| A `a\ro.vwx` / `a\held.vwx` | `C:\Program Files\VW2025\ro コピー 1` | `…\held コピー 1` | 804 / 839 ms |
| B `b\ro.vwx` / `b\held.vwx` | `ro コピー 2` | `held コピー 2` | 929 / 1038 ms |
| X `a\other.vwx` / `a\held2.vwx` | `other コピー 1` | `held2 コピー 1` | 1031 / 1181 ms |
| A2（A をもう一度） | `ro コピー 3` | `held コピー 3` | 905 / 1098 ms |
| A を閉じた後の A3 | `ro コピー 4` | `held コピー 4` | 858 / 894 ms |

- どれも `OpenDocumentPath` は `true`・確認なし・`fIsInMemoryOnly=yes`。
- B を保存すると、B だけがそのパス・`fIsInMemoryOnly=no` になった（`GSError=0`）。
- `SwitchToOpenFile` はすべて `true` で、前へ出た図面の目印は名指した図面のものと一致した（A を閉じる前と後）。

古い版の見本:

| 回 | 見本 | `OpenDocumentPath` |
| --- | --- | --- |
| 1 | `Devices.vwx`（先頭の版を 27 と読んだ。実は 2025 で保存） | 4 つとも `false`（1〜9 ms）。図面は増えない |
| 2 | `ExportDocument` で作る（下） | —（30 未満の版が読めず、見本なしで終えた） |
| 3 | `ExportDocument(…, 29)` の書いたファイル | 開けた（下） |

`ExportDocument`（2 回目。前面は新規の無題 1 枚。保存した版は先頭の `VW<版>` で読んだので、どれも 0）:

| `version` | 戻り値 | 所要 | ファイル | 先頭の文字 |
| --- | --- | --- | --- | --- |
| 29 | `true` | 69 ms | 30,685 バイト | `VectorWorks 220` |
| 2024 | `false` | 0 ms | 無い | — |
| 28 | `true` | 40 ms | 30,619 バイト | `VectorWorks 217` |
| 2023 | `false` | 0 ms | 無い | — |

- 2025 が保存した `.vwx` の先頭は `VW27.0.0 VW30.0.0`（`Devices.vwx`）の形だった。
- `ISDK.h:2711` の宣言 `ExportDocument(IFileIdentifier* fileID, short version)` に説明のコメントは無い（`sdk-grep`）。

古い版（3 回目。`<作業用>` は `%TEMP%\VwSdkProbes-copy-names-17963420956`。見本は 29 の書き出し）:

| 開いたもの | パス | fileRef | 所要 |
| --- | --- | --- | --- |
| A `a\old.vwx` | `C:\Program Files\VW2025\old_v2025.vwx` | 46 | 1237 ms |
| B `b\old.vwx` | **`C:\Program Files\VW2025\old_v2025.vwx`**（A と同じ） | 47 | 1029 ms |
| X `a\old2.vwx` | `old2_v2025.vwx` | 48 | 984 ms |
| A2（A をもう一度。A は開いている） | **`old_v2025B.vwx`** | 49 | 990 ms |
| A を閉じた後の A3 | **`old_v2025.vwx`**（B と同じ） | 50 | 1305 ms |
| 読み取り専用の A・B・A2・A3 | `oldro_v2025.vwx`・`oldro_v2025.vwx`・`oldro_v2025B.vwx`・`oldro_v2025.vwx` | 51〜54 | 965〜1063 ms |

- どれも `true`・確認なし・`fIsInMemoryOnly=yes`。重なった 2 枚（46 と 47、47 と 50、51 と 52、52 と 54）への `SwitchToOpenFile` は
  どれも `true` で、目印は名指したほうのものだった。
- B（47）を `out\old-saved.vwx` へ保存すると、47 だけがそのパス・`fIsInMemoryOnly=no` になり、50 は `old_v2025.vwx` のまま残った。

**mac**: VW 2026（31.6.0(872399)）/ macOS 26.6.2（仮想マシン）。2026-12-05。プローブ `copy-names`（PR #331 のコミット `5d6fb02`。
公開ビルドの本体 `d911ef67ce5c`）を、ブリッジの `vw_run_probe`（`new_document=true`）で同じ起動の中で 3 回走らせた。手順は Windows と同じ
（使用中の段だけ、mac ではプローブが握らず、一時ディレクトリの `VwSdkProbes-copy-names-held.txt` に書いたファイルを開く）。
走り出しの一覧には、前の調査（#303）で開いた保存済みの `c1.vwx`（fileRef 2）が 1 枚残っていた。

| 回 | 古い版の見本 | 使用中の見本 | 結果 |
| --- | --- | --- | --- |
| 1 | 置かない（プローブが作る） | 置かない | 無題・読み取り専用は測れた。古い版は見本なしで失敗（下） |
| 2 | 1 回目に書けた `export-29.vwx` を `$TMPDIR/VwSdkProbes-copy-names-old.vwx` に置いた | 置かない | 全段を通った |
| 3 | 同上 | 他人の名前の `.lck` を手で置いた 3 つ（下） | 全段を通った |

`ExportDocument`（1 回目。前面は新規の無題 1 枚）:

| `version` | 戻り値 | 所要 | ファイル | 先頭の文字 |
| --- | --- | --- | --- | --- |
| 30 | `true` | 961 ms | 41,365 バイト | `VectorWorks 223` |
| 2025 | `false` | 0 ms | 無い | — |
| 29 | `true` | 23 ms | 41,340 バイト | `VectorWorks 220` |
| 2024 | `false` | 0 ms | 無い | — |

- プローブは書き出しの版を先頭の `VW<版>` で読むので、どれも 0 と読み、`Libraries` の中も 31 しか見つからず「古い版の見本が無い」で終えた
  （Windows の 2 回目と同じ）。
- 先頭は `00 00 09 e0 … 00 20` の後に `VectorWorks 220` と、シリアルの一部（`EMXJAZ-G1P0ZB`）が続く。VW 2026 が保存した `.vwx` の先頭は
  `VW31.6.0 VW31.6.0`。

無題（3 回の各回。fileRef: パス）:

| 段 | 1 回目 | 2 回目 | 3 回目 |
| --- | --- | --- | --- |
| 走り出し | 5: 名称未設定 2 | 18: 名称未設定 10 | 39: 名称未設定 17 |
| U1〜U3 | 6〜8: 名称未設定 3〜5 | 19〜21: 11〜13 | 40〜42: 18〜20 |
| U2 を閉じて U4 | 9: 名称未設定 6 | 22: 14 | 43: 21 |
| U4 を閉じて U5 | 10: 名称未設定 7 | 23: 15 | 44: 22 |
| 全部閉じて U6 | 11: 名称未設定 8 | 24: 16 | 45: 23 |

- どれも `OpenDocumentPath(nullptr)` は `true`（258〜309 ms）、`fIsInMemoryOnly=yes`。

読み取り専用（`<作業用>` は `$TMPDIR/VwSdkProbes-copy-names-<エポック秒>`）:

| 開いたもの | 1 回目 | 2 回目 | 3 回目 | 所要 |
| --- | --- | --- | --- | --- |
| A `a/ro.vwx` | `/Applications/VW2026/ro コピー 1` | `ro コピー 5` | `ro コピー 9` | 415〜565 ms |
| B `b/ro.vwx` | `ro コピー 2` | `ro コピー 6` | `ro コピー 10` | 415〜467 ms |
| X `a/other.vwx` | `other コピー 1` | `other コピー 2` | `other コピー 3` | 418〜463 ms |
| A2（A をもう一度） | `ro コピー 3` | `ro コピー 7` | `ro コピー 11` | 444〜449 ms |
| A を閉じた後の A3 | `ro コピー 4` | `ro コピー 8` | `ro コピー 12` | 410〜436 ms |

- 各回の終わりにはプローブが開いたものをすべて閉じた（「消えた=yes」）。それでも次の回は続きの番号から始まった。
- どれも `true`・確認なし・`fIsInMemoryOnly=yes`。B を保存すると B だけがそのパス・`fIsInMemoryOnly=no` になった（`GSError=0`）。

古い版（2・3 回目。見本は 29 の書き出し。2 回目の fileRef）:

| 開いたもの | パス | fileRef | 所要 |
| --- | --- | --- | --- |
| A `a/old.vwx` | `/Applications/VW2026/old v2026.vwx` | 30 | 444 ms |
| B `b/old.vwx` | **`/Applications/VW2026/old v2026.vwx`**（A と同じ） | 31 | 430 ms |
| X `a/old2.vwx` | `old2 v2026.vwx` | 32 | 450 ms |
| A2（A をもう一度。A は開いている） | **`old v2026B.vwx`** | 33 | 440 ms |
| A を閉じた後の A3 | **`old v2026.vwx`**（B と同じ） | 34 | 445 ms |
| 読み取り専用の A・B・A2・A3 | `oldro v2026.vwx`・`oldro v2026.vwx`・`oldro v2026B.vwx`・`oldro v2026.vwx` | 35〜38 | 415〜437 ms |

- 3 回目も同じ名前になった（fileRef 55〜63）。どれも `true`・確認なし・`fIsInMemoryOnly=yes`。
- 重なった 2 枚（30 と 31、31 と 34、35 と 36、36 と 38。3 回目も同じ組）への `SwitchToOpenFile` はどれも `true` で、目印は名指したほうのものだった。
  ほかの種類も、2 往復のすべてで一致した。
- B（31）を `out/old-saved.vwx` へ保存すると、31 だけがそのパス・`fIsInMemoryOnly=no` になり、34 は `old v2026.vwx` のまま残った。

使用中の代わりに置いたもの（3 回目）: 2 回目の `ro-saved.vwx`（VW 2026 が保存したもの）を `a/held.vwx`・`b/held.vwx`・`a/held2.vwx` に
写し、隣に `.held.lck` / `.held2.lck`（`<User>otheruser</User>`・`<Computer>other-mac</Computer>`・`<LockedTime>3879314534</LockedTime>`。
VW の書く形と同じ XML）を置いた。見張り（#303 の AX のヘルパー。「はい(Y)」を押す）を 60 秒仕掛けた。

| 開いたもの | パス | fileRef | 所要 |
| --- | --- | --- | --- |
| A `a/held.vwx` | **元のパスのまま**（`fIsInMemoryOnly=no`） | 51 | 719 ms |
| B `b/held.vwx` | 元のパスのまま | 52 | 443 ms |
| X `a/held2.vwx` | 元のパスのまま | 53 | 426 ms |
| A2（A をもう一度。A は開いている） | **`false`**・新しい図面なし | — | 48 ms |
| A を閉じた後の A3 | 元のパスのまま | 54 | 416 ms |

- 確認の窓は 1 枚も出なかった（見張りが 0 枚）。走らせた後、置いた `.lck` は無くなっていた（閉じたので消えた）。
  手で置いた `.lck` では使用中にならない（上の「ロックファイル」の節と同じ）ので、これは使用中の測定ではない。

### `fIsInMemoryOnly=yes` の図面を自分のパスへ上書き保存した実測

| 前面の図面 | 保存先 | `GSError` | ダイアログ | どうなるか |
| --- | --- | --- | --- | --- |
| 古い版から開いた図面 | 元のファイル | 50331649（`0x03000001`） | なし（9 ms） | 何も起きない |
| 読み取り専用から開いた図面 | 元のファイル | 50331649 | なし（11 ms） | 何も起きない |
| 使用中のファイルから開いた図面 | 元のファイル | 50331649 | なし（14 ms） | 何も起きない |
| 古い版・読み取り専用から開いた図面と**無題**の図面（使用中のコピーは試していない） | **`GetOpenFilesList` の自分のパス** | **0** | なし | **`/Applications/VW2026/` にファイルができ、図面がそこへ移る**（`fIsInMemoryOnly=no`）。拡張子も足されない（`ro コピー 1`）。隣に `VW Backup/` もできる |
| 同上 | まだ無いパス | 0 | なし | そのパスへ移る（元のファイルは不変） |
| ふつうの保存済みの図面 | 自分のパス（文字列はそのまま） | 0 | なし（15〜29 ms） | 上書きされる |
| 保存済み・**ファイルをディスクから移した / 消した** | **自分のパス** | 50331649 | **警告「指定したファイルが見つかりません。または間違ったファイル名が指定されています。 （ファイルの終りを確認することができませんでした。）」（OK だけ）**（2 回。押すまで戻らない） | 何もできない（図面は残る。`GetOpenFilesList` のパスも変わらない）。移した先のファイルも不変 |
| 保存済み・**開いた後でファイルを読み取り専用にした**（`chmod a-w`） | **自分のパス** | **0** | **警告「ファイルの保存に失敗しました。ファイル保存中に原因不明のエラーが発生しました。保存操作を再試行してください。」（OK だけ）**（2.1〜2.2 秒後に出る。2 回） | **`GSError` は 0 で、ファイルは置き換わっている**（大きさとハッシュが変わる。読み取り専用のまま） |
| 同上の 2 回目の保存 | 自分のパス | **0** | **同じ警告**（4.1 秒後） | ファイルは置き換わる。**そのうえ図面のパスが `/Applications/VW2026/a.vwx` へ変わり、`outSaved=no`**。次の保存はアプリのフォルダへ書く（試して消した）。元のフォルダの `.a.lck` は閉じても残った。そのファイルを開き直すと、足した図形があった |

- 無題の図面で `GetOpenFilesList` のパスをそのまま保存先に渡し、プローブが `/Applications/VW2026/` に実際に
  書いた（確かめて消した）。
- 開いた後で親のフォルダを書き込めなくした場面とロック・ACL は「上書き保存の前に『書き込めない』と判定する（#293）」にある。
- ほかの利用者・ほかの計算機が開いている場面は**試していない**（1 台の Mac で Vectorworks を 2 つ
  起動した）。
- 読み取り専用のフォルダの中の、書き込める図面の上書きは、警告が 2 枚出てファイルは変わらない（#293）。

### ロックファイル `.<名前>.lck`

図面を開いている間、**ファイルの隣に隠しファイル `.<拡張子を除いた名前>.lck`** ができ、閉じると消えた。

```xml
<FileLock>
  <FileLockInformation>
    <User>Vectorworks</User>
    <Computer>Vectorworksの仮想マシン</Computer>
    <LockedTime>3876653709</LockedTime>
  </FileLockInformation>
</FileLock>
```

- `LockedTime` の 3876653709 は、1904 年起点の現地時刻の秒として読むと測った日時の JST に合った。
- 他人の名前で同じ形の `.lck` を手で置いて開くと、**確認なしに開き、中身を自分の名前へ書き換えた**。
  本物のもう 1 つの Vectorworks が開いていれば確認が出た。
- SIGTERM で終了させると（保存の確認を「保存しない」で抜けると）`.lck` は消えた。

### 保存先 `to` の形（無題の図面から）

| 保存先 | `GSError` | ダイアログ | どうなるか |
| --- | --- | --- | --- |
| 拡張子なし `noext` | 0 | なし | **そのままの名前で保存**（拡張子は足されない） |
| `name.txt` / `name.sta` / `name.dwg` / `NAME.VWX` | 0 | なし | **その名前で保存。中身はどれも Vectorworks の形式**（先頭に `VW31.6.0`）。`.dwg` に変換はされない |
| 既にある `NAME.VWX` を大小だけ変えた `name.vwx` | 50331649 | なし | 何も起きない（APFS は大小を区別しないので「既にある」） |
| **親のフォルダが無い** `nofolder/x.vwx` | 50331649 | なし | 何も起きない（**フォルダは作られない**） |
| 親が**ファイル** `afile/x.vwx` | 50331649 | なし | 何も起きない |
| 親が**書き込めないフォルダ** | 50331649 | なし | 何も起きない |
| **`/` で終わるパス**（フォルダ） | **50331652**（`0x03000004`） | なし | 何も起きない。`IFileIdentifier::Set` の読み戻しが空になる |
| `bad?name.vwx` / `bad:name.vwx` / `trail.vwx.` | 0 | なし | **その名前のまま保存**（Windows は `%3F`・`%3A` に化ける。下記） |

- `.sta` で保存したファイルをテンプレートとして開けるかは試していない。
- **保存すると、保存先の隣に `VW Backup/<名前>-バックアップ-<年月日時分秒>.<拡張子>` ができた**
  （この機械の環境設定で。拡張子が無いと名前は `.` で終わる）。

### 「このファイルはすでに開かれています。」が出る文字列の比べ方（mac）

別の図面が `…/比較がぎ-a.vwx`（NFC）を開いている状態で、無題の図面から保存した。

| 渡した文字列 | ファイルがディスクにある | **ファイルを移した / 消した後** |
| --- | --- | --- |
| **同じ文字列** | **警告**（OK だけ。50331649） | **警告**（同じ。**ファイルが無くても出る**） |
| 大文字と小文字だけ違う（`…-A.vwx`） | なし（50331649。既にあるため） | **なし。`GSError=0` で保存される** |
| **NFD** | なし（50331649） | **なし。`GSError=0` で保存される** |
| `/private` を付けた `/private/var/…`（同じファイル） | なし（50331649） | 試していない |

- ファイルを移した後に大小違い・NFD 違いで保存すると、**同じファイルを指す図面が 2 枚開いたまま**に
  なった（`GetOpenFilesList` に別の文字列で 2 行並ぶ）。
- **読み戻しの文字列は渡したまま**（NFD は NFD のまま。`GetOpenFilesList` にもそのまま出る）。
- 同じファイルでも入口で文字列が変わった。`open -a` で開くと `/private/var/folders/…`、
  `SaveActiveDocumentPath` に `/var/folders/…` を渡すと `/var/folders/…`（シンボリックリンクを直さない）。
- **自分のパスの文字列違い**（ファイルあり）: 大小違い・NFD・`/private` 付きは、どれも
  **50331649・ダイアログなしで上書きにならない**。一覧の文字列そのままなら通る（Windows と同じ）。

### Windows——測れた範囲（#288）

**環境**: VW 2026（31.6.0）。Windows 11 ARM64 の UTM 仮想マシン（x64 エミュレーション・`Red Hat VirtIO GPU DOD`。
**3D アクセラレーションが無く `d3d10warp.dll` で描く**）。**アカウントが管理者で VW も昇格して動いている**ので、
`Program Files` や `System32` へも保存が通る（普通の利用者の権限では測っていない）。ビルド `c618d7104b26`。
`SetTimer`（100 ms）で出た窓の文字を読み、キャンセルか OK を押した。

**mac と同じだったもの**

| 場面 | 結果 |
| --- | --- |
| 拡張子なし・`.txt`・`.sta`・`.dwg`・`NAME.VWX` | `GSError=0`。その名前のまま。`.dwg` のヘッダも `VW31.6.0` |
| 既にある `NAME.VWX` へ `name.vwx`（大小違い） | 50331649・ダイアログなし（5 ms） |
| 親のフォルダが無い / 親がファイル | 50331649・ダイアログなし（2 ms） |
| 親が書き込めないフォルダ（Everyone に Write の拒否 ACL） | 50331649・ダイアログなし（4 ms） |
| `\` で終わるパス / 相対パス | 50331652（`0x03000004`）。読み戻しが空 |
| 別の図面が開いている同じ文字列のパス | 警告「このファイルはすでに開かれています。」（OK だけ）→ 50331649 |
| `OpenDocumentPath` で読み取り専用を開く | 確認なし（1240 ms）。`C:\Program Files\VW2026\ro コピー 1`・`fIsInMemoryOnly=yes`。図形は読める |
| そのコピーから元のファイルへ / まだ無いパスへ | 50331649（ファイルは不変）/ 0（そこへ移り `fIsInMemoryOnly=no`） |
| 無題の図面を一覧のパスへ | 0。**`C:\Program Files\VW2026\名称未設定 36` ができ `VW Backup\` もできる**（昇格しているため。測って消した） |
| `.<名前>.lck` | 開いている間できて、閉じると消える。XML は同じ形（`User` / `Computer` / `LockedTime`） |

**人が開く入口**: `Vectorworks2026.exe <ファイル>` は、動いている VW にファイルを渡した（2 つ目の窓は
出ず、増えたプロセスは 1 分ほどで消えた）。読み取り専用のファイルには mac と同じ確認
「ファイルがロックされています。このファイルのコピーを新しい名前で開きますか?」（はい(Y) / いいえ(N)）が
出て、「はい」で `ro コピー 1` として開いた（窓の題で確認）。

**Windows だけのもの**

- **開いている図面のファイルは、移すことも消すこともできなかった。** `rename` / `remove` は共有違反で断られ、
  親のフォルダの改名は拒否された。外から読むだけなら `FileShare.ReadWrite | Delete` を付けると開ける
  （`FileShare.Read` だと断られる）。
- **ドライブごと消すと別の警告が出た。** `subst` のドライブへ保存してからドライブを外し、自分のパスへ
  保存すると「**ディスクの空き容量がありません。**」（OK だけ。押すまで戻らない）→ 50331649。`outSaved=yes`
  のまま・一覧のパスも変わらない。**別のパスへの保存は通った**（ダイアログなし）。ネットワークドライブの
  切断で同じになるかは測っていない。
- **`\` 以外の区切りは名前に化けた。** `…\save-dialogs/to/slash.vwx` は `GSError=0` で、
  **`…\save-dialogs%5Cto%5Cslash.vwx`（親のフォルダの直下のファイル）**に保存された。`bad?name.vwx` は
  `bad%3Fname.vwx`、`bad:name.vwx` は `bad%3Aname.vwx`（`GSError=0`）。**渡したパスにファイルはできない。**
- `trail.vwx.`（末尾の点）は `trail.vwx` ができ、図面のパスの文字列は点付きのまま。`CON.vwx` はふつうに
  保存された。
- **NFD は別のファイルになった。** NFC の `比較がぎ-a.vwx` を別の図面が開いている状態で、NFD の同じ名前へ
  保存すると `GSError=0` で 2 つ目のファイルができ、一覧にも見た目が同じ 2 行が並ぶ（NTFS は区別する）。
- **大小違いは、既にあるので** 50331649・ダイアログなし。「すでに開かれています」は出ない（#283 と同じ）。
- **開いた後で読み取り専用にしたファイルは、断られずに置き換わった。** 自分のパスへの保存が `GSError=0`
  （2113 ms。ダイアログなし）で、**元のファイルは読み取り専用のまま `later-20261104080904.bak` へ退避**され
  （名前の時刻は UTC）、新しいファイルは書き込める。
  mac では上の表のとおりダイアログが出て、`.bak` は残らない。
- **クラッシュで残った `.lck` は開くのを妨げなかった。** 確認なしで開き（`fIsInMemoryOnly=no`）、閉じると消えた。

**測れなかったもの**（この VM の描画で落ちるため。[#291](https://github.com/min-nano/vectorworks-developer-sdk-reference/issues/291) で試し直した結果は下の節）

- **古い版のファイル**（この機械に無い。同梱ライブラリの保存時の版はどれも `VW31.x`）。
- **ほかの Vectorworks が開いているファイル**（上の通り、起動してもファイルは動いている VW へ渡る）。代わりに
  外部プロセスが排他で握った状態で測ろうとしたが、3 回とも測る前に VW が落ちた（下）。**因果は分からない。**
- メニューからの操作（`GetMenu` が無く、メニューは独自描画。「取り消し」の文字もプローブから読めない）。

**測っている間の落ち方**（どれも `0xc0000005`。記録のあるもの 6 回）

| 回数 | 落ちた場所 | いつ |
| --- | --- | --- |
| 4 | **実行先 0**・`d3d10warp.dll` だけが積まれたスレッド | 新規図面を開くとき、ブリッジが走らせる前など（排他ハンドルあり・なしの両方） |
| 2 | `Vectorworks2026.exe+0x2206628`（メインスレッド。読み込み先 `0x5a`） | ブリッジが走らせる前（排他ハンドルあり） |

前者は、読み取り専用の確認を押した後に排他ハンドルなしでも同じ形で落ちた
（[Plug-in Modules](../Findings/Plug-in%20Modules.md) の #270 と同じ VM）。後者は 2 回だけで、原因は分からない。

### Windows——ほかの Vectorworks が開くファイルと、測れなかった残り（#291）

**問い**（[issue #291](https://github.com/min-nano/vectorworks-developer-sdk-reference/issues/291)）: #288 で測れなかった場面が mac と同じか。

同じ VM（3D アクセラレーションなし）で試し直した。描画で落ちない Windows は用意できなかった。ビルド `23e37e593b0c` / `e362000704e2`。

**2 つ目の Vectorworks を起動できるか**（`TMP` / `TEMP` を分けて起動した）

| 起動のしかた | 結果 |
| --- | --- |
| `Vectorworks2026.exe`（引数なし。動いている VW あり） | 窓を出さずに消える（1 分以内。終了コードは下の #302 の追試で 0） |
| 普通の利用者のトークン（`SAFER_LEVELID_NORMALUSER`）で同じ | 20 秒ほどは見えるが、窓を出さずに消える。`%LOCALAPPDATA%\CrashDumps` に 16 MB のダンプが残った（`libcef.dll` の中のアクセス違反。下の #302 の追試で読んだ） |

mac の `open -n` に当たる起動の引数は見つけられていない（`--new` のような引数を試すところまではしていない）。別の利用者の
セッションでは、アカウントを作らないと試せないので試していない。

**2 つ目の起動を追った**（#302。2026-11-07。VW 31.6.0(872399)。1 つ目は昇格した普通の起動）

2 つ目を同じ利用者・同じトークンで 7 回起こし、窓・子プロセス・名前付きのオブジェクト・終了コードを外から追った。

| 起こし方 | 結末 |
| --- | --- |
| 引数なし（2 回） | 終了コード 0、11.7 秒・12.3 秒。可視の窓は 1 枚も出ない |
| 環境変数 `APPDATA` を空のフォルダへ | 0・13.1 秒。そのフォルダには何も書かれなかった |
| `--user-data-dir=<空のフォルダ>` | 0・13.0 秒。CEF はそのフォルダを使った（キャッシュが作られた） |
| 引数なしで、途中（6.0 / 9.5 / 11.5 秒）にミニダンプを取る | 0・`0xC0000005`・0 |
| ファイルを引数に（#302 の D1） | 1 つ目がそのファイルを開いた（読み取り専用の確認を 1 つ目が出した） |

- 2 つ目の経過: 1.1 秒で GDI+・IME の隠れた窓、1.4 秒で CEF の窓（`Chrome_WidgetWin_0`）、
  2 秒で CEF の子プロセス（GPU・ユーティリティ）を起こし、`api.vectorworks.net` の `product-connections` へ POST して 200 が返った
  （標準エラーに curl の記録が出る）。その後は可視の窓を出さずに約 10 秒待ち、終わった。`VW User Log.txt` には 1 行も書かれなかった。
- 待っている間の主スレッドのスタックは、MFC の起動（`mfc140u.dll`）から `ProxyWebSupport.dll` を経て `libcef.dll` の中だった（6・9.5・11.5 秒のどれも同じ）。
  記号が無いので、何を待っているかまでは読めなかった。
- #293 の 16 MB のダンプ（SAFER のトークンで起こしたもの）は `0xC0000005`・`libcef.dll+0x36732b`・アドレス 0x10 への書き込みだった。
  今回はミニダンプを取った 1 回が同じ終了コードだった（ダンプのためにスレッドを止めている）。
- 1 つ目は Web キャッシュ（`%APPDATA%\Nemetschek\Vectorworks Web Cache\2026`）の `lockfile` を排他で握り、題がそのパスの
  `Chrome_MessageWindow`（メッセージ専用の窓）を持っていた。2 つ目に別の `--user-data-dir` を渡して CEF が別のフォルダを使っても、同じように終わった。
  どの起動でも 2 つ目の CEF は最後まで初期化していた（`DevTools listening` が出る）。
- 1 つ目が持つ名前付きのオブジェクトのうち VW 固有のものは `Event \Sessions\1\BaseNamedObjects\VECTORWORKS SERVER THREAD` だけだった。
  2 つ目がそれを開くのは 300 ms ごとの観察では見えなかった。実行ファイルの文字列に、複数の起動を許す引数らしいものは見つからなかった。

**使用中の代わり**（別のプロセスが `FileShare` を絞って握る。VW 自身も開いている間は書き込みの共有を許していない——#283）

| 握り方 | `OpenDocumentPath(<P>, false)` | 開いた図面 | 元のファイルへの保存 |
| --- | --- | --- | --- |
| **書き込み・共有は読み取りのみ**（`FileAccess.ReadWrite`・`FileShare.Read`） | **`true`・確認なし** | **`C:\Program Files\VW2026\held コピー 1`・`fIsInMemoryOnly=yes`** | **50331649・ダイアログなし（12 ms）。ファイルは不変** |
| 同じ VW が別の文字列で開いている（`…\.\d3.vwx` を開いたまま `…\d3.vwx`。#294） | `true`・確認なし（6325 ms） | `C:\Program Files\VW2026\d3 コピー 1`・`fIsInMemoryOnly=yes` | — |
| 排他（`FileShare.None`） | **`false`**・確認なし（5810 ms） | 開かない | 50331649・ダイアログなし（46 ms） |

- 排他で読めないときに `false` になる場面は、mac では試していない。
- 書き込みで握られたファイルを `Vectorworks2026.exe <P>` で動いている VW へ渡すと、
  進捗の窓「ファイルを開いています: held.vwx / ステップ 1 / 11: 読み込み...」のあとで:

  > ファイルは現在読み込み専用になっています（別のアプリケーションが使用している可能性があります）。このファイルのコピーを新しい名前で開きますか？（はい(Y) / いいえ(N)）

  「はい」で窓の題 `held コピー 2`（1 は上の `OpenDocumentPath` の分）。mac の「…のコンピューターで使用中です」は
  出なかった（2 つ目の VW が相手なら出るかは測れていない）。**この「はい」の 20 秒後に VW は落ちた**（下）。

**測れなかったもの**

- **古い版のファイル。** 作るには「ファイル > 取り出す > Vectorworks 2024」が要るが、メニューを開くと落ちた（下）。`DoMenuName` は
  `Export MiniCAD File`（ワークスペースの `UniversalName`）も `Save` も **-3** で受け付けない（同じ呼び方で `Undo` と `Close` は通る）。
  この機械に古い版のファイルは無い（#288）。mac で作ったファイルを持ち込む道は試していない。
- **メニューの「取り消し」「保存」、メニューの操作の後の取り消しの段、「取り消し」の文字。** [Undo](../Findings/Undo.md) に書いた。

**測っている間の落ち方**（3 回。どれも `0xc0000005`・フォールトのオフセット 0）

| いつ | 何をした直後 |
| --- | --- |
| 07:06 | 「ファイル」メニューをクリックした直後（メニューは画面に出なかった） |
| 07:27 | `Vectorworks2026.exe <P>` の確認で「はい」を押して開いた約 20 秒後 |
| 07:54 | 図面のタブをクリックして切り替えた直後（キーボードの Ctrl+S は効かなかった） |

**ブリッジとプローブからの操作だけなら、同じ日の 2 時間で 1 度も落ちていない**（図面を数十枚開いて閉じた）。落ちたのはどれも画面の
操作の後である。

**キーボードなら落ちないかも試したが、届かなかった。** 起動してから落ち着くと**ホーム画面が図面の上にかぶさり**、そのあいだ
`DoMenuName("Undo", 0)` は **-3** で、Ctrl+S は図面のファイルを更新しなかった。ホーム画面を閉じるには画面の操作が要る。
起動の直後（「開発元不明のプラグイン」のダイアログの最中）も `DoMenuName("Undo", 0)` は -3 で、`Close` は通る。
なお **`vw_run_probe` は `new_document=false` の周でも図面を一時ファイルへ新しい名前で保存し直した**（`bridge-<時刻>-1.vwx` が変わる）。

### Windows——DirectX を有効にした後の古い版・メニューの操作（#354）

**問い**（[issue #354](https://github.com/min-nano/vectorworks-developer-sdk-reference/issues/354)）: #288 / #291 で落ちて測れなかった
メニューの操作・古い版のファイル・使用中のファイルを、DirectX を有効にした同じ VM で測る。

**環境**: VW 2026（31.6.0 Build 872399）/ Windows 11 Pro 10.0.26300 ARM64 の UTM 仮想マシン・x64 エミュレーション。
仮想 GPU は `Red Hat VirtIO GPU 3D controller`（以前の `Red Hat VirtIO GPU DOD` から変えた）。VW 2026 のプロセスは
`d3d11.dll` / `d3d12.dll` / `D3D12Core.dll` を読み込み、`d3d10warp.dll` は読み込んでいなかった。VW は昇格して動く。2026-12-06。
プローブ `save-dialogs`（PR #355。#291 のものに `exportold <P> [版]`＝`ISDK::ExportDocument` を足した）をスプールから走らせ、
メニューは画面から押した（人の手ではない）。ビルド `e872be791bbc`。VW 2025（30.8.0 build 841679）を同じ計算機で同時に動かした。

**メニューの操作**

| 操作 | 結果 |
| --- | --- |
| 「ファイル」メニューを開く（図面あり） | 開いた。落ちない |
| 「取り出す」のサブメニュー | 開いた（`Jw_cad(JWW) 取り出し…` から `Parasolid X_T（3D）取り出し…` まで）。落ちない |
| 「保存」（保存済みの図面） | ダイアログなしで保存（`fs` で大きさと更新時刻が変わった）。3 回 |
| 「開く…」→ ファイルの選択 | 共通のファイルダイアログ（題「開く:Vectorworks」）。3 回 |
| 「編集」→「取り消し」 | 効いた（取り消しの段は [Undo](Undo.md#保存が積む取り消しの段288)）。項目の文字は「取り消し」（Ctrl+Z） |
| 図面のタブの切り替え | 切り替わった。落ちない |
| 「終了」 | 正常終了（ログに `SHUTDOWN`） |

この節の測定の間、VW 2026 は 1 度も落ちなかった（ホーム画面から「新規用紙」を押した直後に数秒だけ応答なしになったことはある）。

**古い版の見本**（新規の図面に矩形 1 つ）

| 呼び出し | 結果 | ファイルの先頭 |
| --- | --- | --- |
| `ExportDocument(fileID, 29)` | `true`（2010 ms） | `VectorWorks 220` |
| `ExportDocument(fileID, 30)` | `true`（65 ms） | `VectorWorks 223` |

VW 2025 で新規の図面を「別名で保存」した `held25n.vwx` も見本にした。

**古い版を開く**

| 開き方 | ファイル | 確認 | 開いた図面のパス | `fIsInMemoryOnly` |
| --- | --- | --- | --- | --- |
| `OpenDocumentPath(<P>, false)` | `old29.vwx`（29 の書き出し） | なし（2847 ms） | `C:\Program Files\VW2026\old29_v2026.vwx` | yes |
| 同上 | `held25n.vwx`（**VW 2025 が開いている**） | なし（2114 ms） | `C:\Program Files\VW2026\held25n_v2026.vwx` | yes |
| メニューの「開く…」 | `human29.vwx`（29 の書き出しの写し） | **確認**「このファイルは古いバージョンの Vectorworksで作成されました。 ファイルは変換され、以下の新しい名前で開かれます。 `:human29_v2026.vwx`」（設定…(S) / OK / キャンセル） → OK | `C:\Program Files\VW2026\human29_v2026.vwx` | yes |
| 同上 | `held25n.vwx`（VW 2025 が開いている） | 同じ確認（`:held25n_v2026.vwx`）→ OK。続く確認なし | `held25n_v2026.vwx`（タブと窓の題） | — |
| `Vectorworks2026.exe <P>`（VW 2026 が動いている） | `cli29.vwx`（29 の書き出しの写し） | 動いている VW に同じ確認（`:cli29_v2026.vwx`）→ OK | 窓の題 `cli29_v2026.vwx` | — |

- 29 の書き出しを開いても、元のファイルのそばに `.<名前>.lck` はできなかった（`tree`）。VW 2025 が開いている間、
  `held25n.vwx` のそばには VW 2025 の `.held25n.lck`（`User` / `Computer` / `LockedTime`）があった。

**古い版のコピーを保存する**

| 図面 | 保存 | 結果 |
| --- | --- | --- |
| `old29_v2026.vwx`（`OpenDocumentPath` で開いた） | `save`（一覧のパスの文字列のまま `SaveActiveDocumentPath`） | `GSError=0`（63 ms）・ダイアログなし。`C:\Program Files\VW2026\old29_v2026.vwx` ができ、`fIsInMemoryOnly=no` になった。元の `old29.vwx` は不変（ハッシュ同じ） |
| `held25n_v2026.vwx`（同上） | `saveto` 元のファイル `held25n.vwx` | `GSError=50331649`（8 ms）・ダイアログなし・`outSaved=no`。元のファイルは不変 |
| `human29_v2026.vwx`（人が開いた） | メニューの「保存」 | **保存のダイアログ**（題「保存:Vectorworks」。フォルダは元のファイルのフォルダ `…\VwSdkProbes-save-dialogs`、名前 `human29_v2026`）。キャンセルした |

**外部のプロセスが握ったファイルを人が開く**（`ex4.vwx`。新規の図面に矩形 1 つを `saveto` で保存したもの。別の
PowerShell が `[IO.File]::Open(<P>, 'Open', 'ReadWrite', <共有>)` で握ったまま、VW 2026 の画面から開いた）

| 共有 | 開き方 | 出たもの | その後 |
| --- | --- | --- | --- |
| `Read` | メニューの「開く…」 | 「ファイルは現在読み込み専用になっています（別のアプリケーションが使用している可能性があります）。このファイルのコピーを新しい名前で開きますか？」（はい(Y) / いいえ(N)） | 「はい」で窓の題 `ex4 コピー 1`。その後 60 秒以上、VW は動いていた（`Responding=True`） |
| `None` | メニューの「開く…」 | 「このファイルを開く権限がありません。」「ファイルの所有者か管理者に問い合わせて権限を取得してください。」（OK） | 開かない |
| `None` | `Vectorworks2026.exe <P>`（VW 2026 が動いている） | 動いている VW に同じ「権限がありません」の窓 | 開かない。2 つ目のプロセスは残らなかった |

`ex4 コピー 1`（`Read` の回に開いたもの）でメニューの「保存」:

| 図面 | 結果 |
| --- | --- |
| 開いたまま（変更なし。2 回） | 何も出ない。アプリのフォルダ・元のフォルダのどちらにも新しいファイルは無かった（過去 3 分に書かれた `.vwx` を探した） |
| 矩形を Shift+→ で動かした後 | 保存のダイアログ（題「保存:Vectorworks」。フォルダは `…\VwSdkProbes-save-dialogs`、名前 `ex4 コピー 1`）。キャンセルした |

その後「閉じる」で保存の確認が出て「いいえ」で閉じた。

**VW 2025 の側**

- 引数で `held25.vwx`（29 の書き出しの写し）を渡して VW 2025 を起動すると、VW 2025 にも同じ形の確認
  （`:held25_v2025.vwx`）が出た。「キャンセル」を押すと、VW 2025 はそのまま終了した（ログは `SHUTDOWN`。1 回）。
- 引数なしで起動し直すと、「Vectorworks ファイルの関連付け」の確認が出た（既定の「いいえ、そのままにしておきます」で OK）。
  以前の「グラフィックカード設定の問題」の警告は出なかった。

**測れなかったもの**: 同じ版（VW 2026）が別に開いている「使用中」（2 つ目の VW 2026 はこの計算機では起動できない。上の #291）。

### 上書き保存の前に「書き込めない」を判定する呼び出しを試した（#293）

**問い**（[issue #293](https://github.com/min-nano/vectorworks-developer-sdk-reference/issues/293)）: 保存済みの図面を自分のパスへ
上書き保存する前に、どの OS の呼び出しで「ダイアログが出る」を当てられるか。ファイルのロック・ACL・親のフォルダの場面で、
上書き保存は何をするか。

**環境（Windows）**: VM は上の「Windows——測れた範囲」と同じ。ビルド `23e37e593b0c`。プローブは `probes/runtime/save-writable/`。
開いて保存した後に `attrib` / `icacls` で書き込めなくし、図形を足して一覧の文字列のまま保存した。ダイアログは見張りが読んで
OK を押した。ACE は `Everyone` に `(WD,AD,WEA,WA)`（エクスプローラーの「書き込み」の拒否と同じ形。`SYNCHRONIZE` を拒むと
開けなくなるので `W` にはしない）。

| 場面（開いた後に） | ダイアログ | `GSError` | 所要 | ファイル | 図面の状態 |
| --- | --- | --- | --- | --- | --- |
| 何もしない（基準） | なし | 0 | 78 ms | 置き換わる | ふつう |
| ファイルに読み取り専用の属性（#288 と同じ） | なし | 0 | 2425 ms | **置き換わる。元は `f-20261105221930.bak` へ退避**（時刻は UTC）。新しいファイルは属性なし。2 回目は 341 ms で `.bak` は増えない | ふつう |
| ファイルに書き込み拒否の ACL | なし | 0 | 316 ms | **置き換わる。`.bak` は残らない。新しいファイルに拒否の ACE は無い**（`icacls` で確認）。2 回目も同じ | ふつう |
| ファイルに書き込みと削除の拒否の ACL（`DE` を足す） | なし | 0 | 334 ms | 同上 | ふつう |
| **親のフォルダに `(WD,AD)` の拒否** | **2 枚**（下） | **0** | 7492 ms（2 回目 4873 ms） | **変わらない**（大きさ・ハッシュとも。`.bak` も `VWTMP` もできない） | **図面のパスも `outSaved=yes` も変わらないが、「閉じる」で保存の確認が出る**（変更が保存されていない） |
| 親のフォルダに `(WD,AD,DC)` の拒否 | 2 枚（同じ） | 0 | 5113 ms | 変わらない | 同上 |

親のフォルダに足せないときに出る 2 枚（どちらも OK だけ。押すまで戻らない）:

1. 「ファイルの保存中に内部エラーが発生しました。もう一度保存操作を実行してみてください。」＋「保存先フォルダにVWTMPまたは .bakと付いたコピーが保存されました。コード: "0x03"」（**文言と違ってコピーはできていない**）
2. 「ファイルの保存に失敗しました。取り出し先ドライブに書き込みアクセス権があるか、または十分な空き容量があるかを確認してください。」

- **`GSError` は 0 で、`outSaved` も `yes` のまま**、ファイルは変わっていない。
- **`VW Backup\` は親のフォルダの下の別のフォルダ**で、親への拒否（継承なし）は及ばず、そちらには書かれた。
- `.<名前>.lck` は開いたときに作られている。親に足せなくなっても閉じれば消えた（権限を戻してから閉じた。拒否のまま閉じる場面は試していない）。

**OS への問い合わせの答えとの対応**（`oscheck`。呼ぶ前に聞いたときの値）

| 場面 | ファイル: `READONLY` | `_waccess(W_OK)` | `CreateFileW(GENERIC_WRITE)` | `AccessCheck(FILE_GENERIC_WRITE)` | 親: `CreateFileW(FILE_ADD_FILE)` | 親: `AccessCheck(FILE_ADD_FILE)` | 親: 一時ファイルを作る | **ダイアログ** |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 何もしない | no | 0 | **32（共有違反）** | 許す | ok | 許す | ok | なし |
| 読み取り専用の属性 | **yes** | **-1（`EACCES`）** | **5** | 許す | ok | 許す | ok | なし |
| ファイルに拒否の ACL | no | 0（**ACL を見ていない**） | **5** | **拒む** | ok | 許す | ok | なし |
| 親に `(WD,AD)` の拒否 | no | 0 | 32 | 許す | **5** | **拒む** | **5** | **2 枚** |
| 親に `(WD,AD,DC)` の拒否 | no | 0 | 32 | 許す | **5** | **拒む** | **5** | **2 枚** |

- ダイアログの有無と一致したのは親のフォルダの 3 つの答えだけ。`_waccess` は読み取り専用の属性だけに反応し、ACL では 0 だった。
- `CreateFileW(GENERIC_WRITE)` は、何もしない場面でも 32（共有違反。VW が開いている間ずっと握っている。#283）。
  読み取り専用と ACL の 5 はこの共有違反より先に出たが、どちらもダイアログは出ない。
- 親の `CreateFileW(FILE_ADD_FILE)` はファイルを作らずに聞ける（`FILE_FLAG_BACKUP_SEMANTICS` で開く）。`GetFileAttributesW` はフォルダの
  書き込みを教えない（読み取り専用の属性はフォルダでは効かない）。

**昇格しない利用者**（`SaferComputeTokenFromLevel` の `SAFER_LEVELID_NORMALUSER` で VW を起動した。`BUILTIN\Administrators` は
拒否のみ。この VM は UAC が切られているので整合性レベルは High のまま。ビルド `23e37e593b0c`）

表と問い合わせの答えは、上の 5 場面とも同じだった（所要も同じ程度）。足して確かめたのは次の 2 つ。

- **そもそも権限の無いフォルダ。** `C:\vw293n`（`Users` は読み取りと実行だけ）の中で:

  | ファイル | 呼ぶ前の答え | 開く | 保存 |
  | --- | --- | --- | --- |
  | `f.vwx`（ファイルにも権限なし） | `CreateFileW(GENERIC_WRITE)`=5・ACL 拒む。**`_waccess`=0**・`READONLY=no` | **確認なしにコピーで開く**（`f コピー 1`・`fIsInMemoryOnly=yes`） | （コピーなので上書きにならない） |
  | `g.vwx`（**ファイルは書ける**・親に足せない） | 開く前の `CreateFileW(GENERIC_WRITE)`=ok・ACL 許す。親は 5・拒む | ふつうに開く（`fIsInMemoryOnly=no`） | **3 枚**（上の 2 枚に「バックアップフォルダを作成することができませんでした: C:\vw293n\VW Backup\」）・`GSError=0`・17.8 秒・**ファイルは変わらない** |
  | 無題 → `C:\vw293n\new.vwx` | — | — | 50331649・ダイアログなし（別名保存は断られる。#288 と同じ） |

  `g.vwx` はファイル自身は書けるのに上書きできなかった。
- **読み取り専用にしたファイルの 2 回目の保存は、たまに失敗した。** 1 回目（`.bak` へ退避して置き換える）の次の保存が、
  7 回中 2 回、**警告**「ファイルの保存に失敗しました。保存先のファイルは現在使用されている、または名前の変更や削除を実行する
  権限がない可能性があります。」（OK だけ）で `GSError=0`・ファイルは変わらず、隣に **`f-VWTMP.swap`** が残り、続けて保存しても
  同じ警告が出た（確かめたのは 3 回目まで。図面は保存の確認が出る状態のまま）。間に `dir` を挟むかどうかとは関係が無かった
  （挟んだ 4 回で 2 回・挟まない 3 回で 0 回。回数が少ない）。**原因は分からない。** 昇格した VW の 1 回では出ていない。
  読み取り専用でないファイルの続けての保存では出ていない。

**環境（mac）**: VW 2026。macOS 27.0.1（Apple M1 Pro の仮想マシン）。本体のビルド `daf3cecc305c`。開いて保存した後に `chmod` / `chflags` で書き込めなくし、図形を足して一覧の文字列のまま保存した。
ダイアログは見張りが読んで OK を押した（所要には押すまでの約 1 秒が入る）。A〜3b は `steps-mac.do`、「閉じる」・`.lck`・親のロックは続けて足した手順で測った。

| 場面（開いた後に） | ダイアログ | `GSError` | 所要 | ファイル | 図面の状態 |
| --- | --- | --- | --- | --- | --- |
| 何もしない（基準） | なし | 0 | 18 ms | 置き換わる | ふつう |
| ファイルを `chmod a-w`（#288 と同じ） | **1 枚**「ファイルの保存に失敗しました。ファイル保存中に原因不明のエラーが発生しました。保存操作を再試行してください。」（2.2 秒後） | 0 | 3247 ms | **置き換わる**（大きさとハッシュが変わる。`-r--r--r--` のまま） | ふつう。2 回目は #288 の表 |
| **ファイルに Finder のロック**（`chflags uchg`） | **1 枚**「ファイルの保存に失敗しました。保存先のファイルは現在使用されている、または名前の変更や削除を実行する権限がない可能性があります。」（9.2 秒後） | 0 | 10261 ms | **変わらない**（ハッシュも）。**隣に `f-VWTMP.swap` が残る** | パスも `outSaved=yes` も変わらないが、**「閉じる」で保存の確認が出る** |
| 同上の 2 回目の保存 | **同じ 1 枚**（11.2 秒後） | 0 | 12251 ms | 変わらない。`f-VWTMP.swap` が新しい内容になる（33071 → 42439 バイト） | **図面のパスが `/Applications/VW2026/f.vwx`（`fIsInMemoryOnly=yes`）へ変わり、`outSaved=no`**。そこにファイルはできない。閉じても元のフォルダに `.f.lck` と `f-VWTMP.swap` が残る |
| ファイルに書き込み拒否の ACL（`everyone deny write`） | **なし** | 0 | 16 ms（2 回目 14 ms） | **置き換わる。新しいファイルに ACE は無い**（`ls -le`）。保存の後の `access` は 0 | ふつう |
| **親のフォルダを `chmod a-w`** | **2 枚**（下。3.1 秒後と 4.3 秒後） | 0 | 5435 ms（2 回目 5444 ms） | **変わらない**。`VWTMP` も `.bak` も残らない | パスも `outSaved=yes` も変わらないが、**「閉じる」で保存の確認が出る** |
| 親のフォルダに追加を拒否する ACL（`deny add_file,add_subdirectory`） | 2 枚（同じ） | 0 | 5344 ms | 変わらない | パスも `outSaved=yes` も変わらない（「閉じる」は試していない） |
| 親のフォルダに Finder のロック（`chflags uchg`） | 2 枚（同じ） | 0 | 5344 ms（2 回目 5348 ms） | 変わらない | 同上 |

親のフォルダに足せないときの 2 枚は、Windows の 2 枚と同じ文言である（「ファイルの保存中に内部エラーが発生しました。…」と「ファイルの保存に失敗しました。取り出し先ドライブに…」。どちらも OK だけ。**文言と違ってコピーは残っていない**）。

- 親に足せないと、ファイル自身が `open(O_WRONLY)` できても保存は失敗した。ロックの場面には隣に `f-VWTMP.swap` が残った。
  `chmod a-w` のモードは保存の後も保たれ、ACL の ACE は消えた。
- **`VW Backup/` は親のフォルダの下の別のフォルダ**で、親のフォルダを書き込めなくしても（ロックでも）書かれ続けた。
- **`.f.lck`**: 親に足せないまま閉じる（`CloseDocument`）と残る。ロックで図面のパスがアプリのフォルダへ移った後も残る（#288 と同じ）。権限を戻してから閉じれば消える。
  ロックの 1 回目の後に閉じても `f-VWTMP.swap` は残る（`.f.lck` は消える）。
- `/Applications/VW2026/f.vwx` は手順の最後まで作られなかった（図面のパスが指しているだけ）。

**OS への問い合わせの答えとの対応**（`oscheck`。呼ぶ前に聞いたときの値。開いている図面でも `open(O_WRONLY)` は Windows の 32 のようには止まらない）

| 場面 | ファイル: `access(W_OK)` | `UF_IMMUTABLE` | モード | `open(O_WRONLY)` | 親: `access(W_OK)` | 親: `UF_IMMUTABLE` | 親: 一時ファイルを作る | **ダイアログ** |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 何もしない | 0 | no | 644 | ok | 0 | no | ok | なし |
| ファイルを `chmod a-w` | **-1（`EACCES`）** | no | **444** | 13 | 0 | no | ok | **1 枚** |
| ファイルのロック | **-1（`EPERM`）** | **yes** | 644 | 1 | 0 | no | ok | **1 枚** |
| ファイルに拒否の ACL | **-1（`EACCES`）** | no | 644 | 13 | 0 | no | ok | **なし**（`access` と食い違う唯一の行） |
| 親を `chmod a-w` | 0 | no | 644 | ok | **-1（`EACCES`）**（755→555） | no | 13 | **2 枚** |
| 親に拒否の ACL | 0 | no | 644 | ok | **-1（`EACCES`）**（755 のまま） | no | 13 | **2 枚** |
| 親のロック | 0 | no | 644 | ok | **-1（`EPERM`）** | **yes** | 1 | **2 枚** |

- `access(W_OK)` は ACL でもロックでも -1 を返した。ロックは `EPERM`。
- ACL の行は、親のモードは 755 のまま。

### リンクを指す図面・削除を拒む ACE の上書き保存（Windows。#298）

**問い**（[issue #298](https://github.com/min-nano/vectorworks-developer-sdk-reference/issues/298)）: #293 の判定を通っても、図面のパスがシンボリックリンクのとき・ファイルの
削除が拒まれているときにダイアログで止まるか。mac は下の「リンクを指す図面の上書き保存（mac。#298）」と「sticky ビットのフォルダの上書き保存（mac。#298）」。

**環境**: 上の「Windows——測れた範囲」と同じ VM・昇格した VW。ビルド `3e4d0b8a0845`・`e8ea9ca551e5`。`mklink` と `icacls` は VW の子プロセスで行った。ACE は `Everyone`（`*S-1-1-0`）に付けた。
ダイアログは見張りが読んで押した（「古いバージョン」の確認だけはキャンセルを押した）。普通の利用者の権限では測っていない。

**ファイルのシンボリックリンクを開く**

| 渡したパス | `ExistsOnDisk` | `GetFileSize` | `OpenDocumentPath(…, false)` | `OpenDocumentPath(…, true)` |
| --- | --- | --- | --- | --- |
| 実体（対照） | yes | 32682 | — | `true` |
| 絶対パスのリンク | yes | **0** | **`false`・0〜12 ms・ダイアログなし** | **`false`。** 確認「このファイルは古いバージョンのVectorworksで作成されました。…新しい名前で開かれます。:d_v2026.vwx」→ キャンセルで「認識できないファイルです。…」 |
| 相対パスのリンク（同じフォルダの実体） | yes | **0** | — | 同上 |
| ハードリンク（対照） | yes | 32763 | — | `true`・パスは渡した文字列 |

- 確認で OK を押した先は測っていない。メニューの「開く」と、エクスプローラーからの起動も測っていない（この VM は画面の操作で落ちる。`Vectorworks2026.exe <パス>` は実体のパスでも開かなかったので判定に使えなかった）。
- ハードリンクの図面を上書きすると、**ダイアログなしで `d.vwx` だけが新しいファイルになり、`f.vwx` は古いまま**だった。

**ファイルのシンボリックリンクへ保存する**（無題の図面から。`d.vwx` → `…\real\f.vwx`）

| 場面 | ダイアログ | `GSError` | 図面のパス | ファイル |
| --- | --- | --- | --- | --- |
| 既にある図面を指すリンクへ | なし | **50331649** | 変わらず（無題） | リンクも先も変わらない |
| **実体の無いリンクへ（1 回目）** | なし | 0 | **リンクの文字列** | **リンクは残り、先の `f.vwx` ができる。** `.d.lck` と `VW Backup\` はリンクのあるフォルダにできる |
| **同じ文字列で上書き（2 回目）** | **なし** | **0** | リンクの文字列のまま | **`d.vwx` は通常のファイルになり、`f.vwx` は 1 回目のまま**（`GetFinalPathNameByHandleW` は `…\d.vwx` へ変わる） |
| 2 回目の前にリンクの先のフォルダへ `(WD,AD)` の拒否 | **なし** | 0 | 同上 | **同上**（`f.vwx` は変わらず、`d.vwx` が置き換わる） |
| 2 回目の前に**リンクのあるフォルダ**へ `(WD,AD)` の拒否 | **2 枚**（#293 の親に足せないときと同じ文言） | 0 | 同上 | **変わらない。リンクは残る。**「閉じる」で保存の確認が出る |
| 1 回目の後に閉じて、リンクを開き直す | なし | — | — | `OpenDocumentPath(…, false)` は `false`。**先のパスなら開ける**（図面のパスは先の文字列） |

**親のフォルダがジャンクション・シンボリックリンク**（`…\jn` → `…\real`。`…\jn\f.vwx` を開いて、図形を足して上書き）

| 場面 | ダイアログ | `GSError` | 図面のパス | ファイル |
| --- | --- | --- | --- | --- |
| ジャンクション（基準） | なし | 0 | `…\jn\f.vwx` のまま | `…\real\f.vwx` が置き換わる。ジャンクションは残る |
| フォルダのシンボリックリンク（基準） | なし | 0 | `…\sym\f.vwx` のまま | `…\real\f.vwx` が置き換わる。リンクは残る |
| ジャンクションの**先のフォルダ**に `(WD,AD)` の拒否 | **2 枚**（同じ文言） | 0 | 同上 | 変わらない |
| **ジャンクションそのもの**に `(WD,AD)` の拒否（`icacls /L`） | **なし** | 0 | 同上 | `…\real\f.vwx` が置き換わる |

**ファイルの削除を拒む ACE**（開いて保存した後に `icacls` で付けた。書き込みは許したまま）

| 場面 | ダイアログ | `GSError` | 所要 | ファイル | 図面の状態 |
| --- | --- | --- | --- | --- | --- |
| 親に `(DC)` の拒否だけ | なし | 0 | 55 ms | 置き換わる | ふつう |
| ファイルに `(DE)` の拒否だけ | なし | 0 | 50 ms（2 回目 71 ms） | 置き換わる。**新しいファイルに ACE は無い** | ふつう |
| **ファイルに `(DE)`、親に `(DC)` の拒否** | **1 枚**「ファイルの保存に失敗しました。保存先のファイルは現在使用されている、または名前の変更や削除を実行する権限がない可能性があります。」（OK だけ） | 0 | 3776 ms（2 回目も同じ警告・3399 ms） | **変わらない。隣に `f-VWTMP.swap` が残る**（2 回目で 32589 → 43464 バイト。閉じても残る） | パスも `outSaved=yes` も変わらないが、**「閉じる」で保存の確認が出る** |

**OS への問い合わせの答えとの対応**（呼ぶ前に聞いたときの値。**親は図面のパスの文字列から切り出した**）

| 場面 | 親: `CreateFileW(FILE_ADD_FILE)` | 親: `AccessCheck(FILE_ADD_FILE)` | 親: 一時ファイルを作る | **ダイアログ** |
| --- | --- | --- | --- | --- |
| リンクの先のフォルダに足せない | ok | 許す | ok | **なし**（先のフォルダへ聞くと 5・拒む。**解決した先で聞くと外れる**） |
| リンクのあるフォルダに足せない | **5** | **拒む** | **5** | **2 枚**（先のフォルダへ聞くと ok・許す） |
| ジャンクションの先のフォルダに足せない | **5** | 許す（**ジャンクション自身の ACL を見ている**） | **5** | **2 枚** |
| ジャンクションそのものに拒否 | **5** | 拒む | ok | **なし**（`CreateFileW` が外れる。一時ファイルは当たる） |

| 場面 | ファイル: `AccessCheck(DELETE)` | ファイル: `CreateFileW(DELETE・共有すべて)` | 親: `AccessCheck(FILE_DELETE_CHILD)` | **ダイアログ** |
| --- | --- | --- | --- | --- |
| 何もしない | 許す | 32 | 許す | なし |
| 親に `(DC)` の拒否だけ | 許す | 32 | 拒む | なし |
| ファイルに `(DE)` の拒否だけ | 拒む | 32 | 許す | なし |
| **両方** | **拒む** | **5** | **拒む** | **1 枚** |

- `CreateFileW(DELETE)` が 5 を返したのは両方を拒んだ行だけで、ほかは 32（図面を開いている間）。ジャンクションの下の削除の拒否は測っていない。
- リンクのパスの `GetFileAttributesW` は `FILE_ATTRIBUTE_REPARSE_POINT`（0x420）を返す（リンクを追わない）。ジャンクションの親は 0x410。

### リンクを指す図面の上書き保存（mac。#298）

**環境**: VW 2026（31.6.0）。macOS 27.0.1（#293 と同じ仮想マシン）。本体のビルド `9f420d0c0b8f`。`/var/folders/…/T/VwSdkProbes-save-links` の下で、MCP ブリッジから走らせた。ダイアログは見張りが読んで押した。足せないフォルダは `chmod a-w` で作った。手順は `steps-mac.do` と、続けて足した手順。

**開く**（`OpenDocumentPath`）

| 渡したパス | 戻り値 | ダイアログ | 図面のパス |
| --- | --- | --- | --- |
| 1 段のリンク（絶対パス。`d.vwx` → `…/real/f.vwx`） | `true`（表示なし 664 ms・表示あり 520 ms） | なし | **`…/real/f.vwx`** |
| 1 段のリンク（相対パス。`d.vwx` → `../real/f.vwx`） | `true` | なし | **`…/real/f.vwx`**（`..` は残らない） |
| 親もリンク（`sym/d.vwx`。`sym` → `lnk`、`lnk/d.vwx` → `…/real/f.vwx`） | `true` | なし | **`…/real/f.vwx`** |
| **2 段のリンク**（`a.vwx` → `b.vwx` → `f.vwx`） | **`false`**（表示なし 13 ms） | 表示なしはなし。表示ありは確認「このファイルは古いバージョンのVectorworksで作成されました。…:b v2026.vwx」→ キャンセルで「認識できないファイルです。…」 | 変わらない |
| 実体の無いリンク | `false`（0 ms） | なし | 変わらない |
| 親のフォルダがリンク（`sym/f.vwx`。`sym` → `real`） | `true` | なし | **`…/sym/f.vwx`**（文字列のまま） |

- 2 段のときの確認に出た名前は `b`。`ExistsOnDisk` は yes、`GetFileSize` は実体の大きさを返す。確認で OK を押した先は測っていない。

**開いたリンクの図面を上書きする**（開いた後にフォルダを変え、図形を足して、一覧の文字列のまま保存）

| 場面 | ダイアログ | `GSError` | 所要 | 図面のパス | ファイル |
| --- | --- | --- | --- | --- | --- |
| 基準 | なし | 0 | 24 ms（2 回目 12 ms） | `…/real/f.vwx` のまま | **`f.vwx` が置き換わる。リンクは残る。** `.f.lck` と `VW Backup` は先のフォルダにできる |
| **リンクの先のフォルダに足せない** | **2 枚**（#293 の親に足せないときと同じ文言） | 0 | 5540 ms | 同上 | **変わらない**（ハッシュも）。リンクは残る |
| リンクのあるフォルダに足せない | **なし** | 0 | 19 ms | 同上 | 置き換わる |
| 親のフォルダがリンク（基準） | なし | 0 | 18 ms | `…/sym/f.vwx` のまま | `…/real/f.vwx` が置き換わる。リンクは残る |
| **親のフォルダがリンクで、その先に足せない** | **2 枚**（同じ文言） | 0 | 5446 ms | 同上 | 変わらない |

**リンクの文字列を渡して保存する**（`SaveActiveDocumentPath` の保存先。`d.vwx` → `…/real/f.vwx`）

| 場面 | ダイアログ | `GSError` | 所要 | 図面のパス | ファイル |
| --- | --- | --- | --- | --- | --- |
| 無題 → 既にある図面を指すリンク | なし | **50331649** | 2 ms | 無題のまま | 変わらない（リンクでない既にあるファイルも同じ。1 ms） |
| **無題 → 実体の無いリンク** | なし | 0 | 23 ms | **`…/real/f.vwx`** | **先の `f.vwx` ができる。リンクは残る。** `.f.lck` と `VW Backup` は先のフォルダにできる |
| **同じリンクの文字列で上書き（2 回目）** | なし | 0 | 19 ms | 同上 | **`f.vwx` が置き換わる。リンクは残る**（Windows はリンクが通常のファイルになる） |
| 保存済み（別のパス）→ 実体の無いリンク | なし | 0 | 16 ms | `…/real/f.vwx` | 先の `f.vwx` ができる。元のファイルは残る |
| 無題 → 実体の無いリンク・**先のフォルダに足せない** | なし | **50331649** | 1 ms | 無題のまま | 何もできない |
| 無題 → 実体の無いリンク・**リンクのあるフォルダに足せない** | なし | 0 | 25 ms | `…/real/f.vwx` | 先の `f.vwx` ができる |
| 2 回目の前に**先のフォルダに足せなく**する | **2 枚**（同じ文言） | 0 | 5331 ms | 同上 | 変わらない |
| 2 回目の前に**リンクのあるフォルダに足せなく**する | なし | 0 | 19 ms | 同上 | 置き換わる |
| **無題 → 実体の無い 2 段のリンク**（`a.vwx` → `b.vwx` → `f.vwx`） | なし | 0 | 19 ms | **`…/b.vwx`** | **`b.vwx` が通常のファイル（モード 755）に置き換わる。`f.vwx` はできない。** `a.vwx` は残る |

**OS への問い合わせの答えとの対応**（`access(W_OK)`。親は渡した文字列から切り出した）

| 場面 | リンクの文字列で聞く: 親 | 図面のパスで聞く: 親 | **ダイアログ** |
| --- | --- | --- | --- |
| リンクの先のフォルダに足せない | **0**（**外れる**） | **-1（`EACCES`）** | **2 枚** |
| リンクのあるフォルダに足せない | **-1**（**外れる**。出ない場面を断る） | 0 | なし |
| 親のフォルダがリンクで、その先に足せない | — | **-1**（`access` がリンクを追う） | **2 枚** |

ファイルへの `access(W_OK)` は、どの場面も 0 だった（モード 644）。`stat` と `access` はリンクを追うので、モードも先のファイルのものになる。

### sticky ビットのフォルダの上書き保存（mac。#298）

**環境**: 上のリンクの節と同じ。`/Users/Shared` の下に、人が `sudo` で用意した（ファイルは `root` が持ち主でモード 666。VW は `vectorworks`（uid 501）で動いている）。開いて図形を足し、一覧の文字列のまま保存した。

| 親のフォルダ | ファイルの持ち主 | ダイアログ | `GSError` | 所要 | ファイル |
| --- | --- | --- | --- | --- | --- |
| **`root`・1777（sticky）** | **`root`** | **1 枚**「ファイルの保存に失敗しました。保存先のファイルは現在使用されている、または名前の変更や削除を実行する権限がない可能性があります。」（OK だけ） | **0** | 8316 ms（2 回目 8215 ms） | **変わらない**（ハッシュも）。**隣に `f-VWTMP.swap` が残る**（2 回目で 35906 → 41094 バイト。**閉じても残る**）。`VW Backup` もできる |
| 同上（リンク経由で開いた図面） | `root` | **1 枚**（同じ文言） | 0 | 8322 ms | 同上（`g-VWTMP.swap`） |
| **自分・1777（sticky）** | `root` | なし | 0 | 25 ms | 置き換わる。**持ち主が自分に変わる**（モード 666 は保たれる） |
| `root`・777（sticky なし） | `root` | なし | 0 | 26 ms | 同上 |
| `root`・1777（sticky） | 自分（別名の保存で新しく足したファイル） | なし | 0 | 新規 20 ms・上書き 15 ms / 18 ms | 新規はモード 644 でできる。上書きは置き換わる |

- ダイアログの文言は Windows の「ファイルに `(DE)`、親に `(DC)` の拒否」と同じで、**`.swap` が残るのも同じ**。親に足せないときの 2 枚の警告（#293）とは別の文言で、枚数も違う。
- 図面のパスも `outSaved=yes` も変わらない。図面のパスはアプリのフォルダへ移らなかった（2 回とも）。
- **OS への問い合わせ**: 3 つの場面とも `access(W_OK)` はファイルも親も 0、`open(O_WRONLY)` も親に一時ファイルを作るのも ok だった。ダイアログの有無と一致したのは次の値だけである。

| 親: `S_ISVTX` | 親: `st_uid` | ファイル: `st_uid` | `geteuid` | **ダイアログ** |
| --- | --- | --- | --- | --- |
| **yes** | **0** | **0** | 501 | **1 枚** |
| yes | 501 | 0 | 501 | なし |
| no | 0 | 0 | 501 | なし |
| yes | 0 | 501 | 501 | なし |

**`DoMenuName("Close", 0)` の保存の確認について**: 失敗した後は出るが、**リンクでない図面を開いて何も変えずに閉じても出た**（`close` が保存の確認で止まる。上書き保存が通った後は出ない）。

### 保存先のパスの形——UNC・`\\?\`・相対・`.` と `..`（#294）

**問い**（[issue #294](https://github.com/min-nano/vectorworks-developer-sdk-reference/issues/294)）: ドライブ文字から
始まる絶対パス以外の形を `SaveActiveDocumentPath` に渡すと、どこにどの名前で保存されるか。図面のパスの文字列に
`.`・`..` は残るか。同じ文字列での上書きと「閉じる」は通るか。

**環境（Windows）**: 上の「Windows——測れた範囲」と同じ VM・昇格した VW。ビルド `23e37e593b0c`。`$T` は一時ディレクトリの作業用
フォルダ、UNC は既定の管理共有 `\\localhost\C$\…`（共有を新しく作らずに済むのでこれで測った。共有名やサーバーの違いは
測っていない）。プローブは `probes/runtime/save-paths/`（指示ファイルの手順で動く）。

| 渡した形 | `IFileIdentifier` の読み戻し | `GSError` | 図面のパス（`GetOpenFilesList`） | 実際のファイル |
| --- | --- | --- | --- | --- |
| UNC `\\localhost\C$\…\p294\unc.vwx` | そのまま | 0（初回 6322 ms・以後 650〜820 ms） | **渡した UNC のまま**（`fIsInMemoryOnly=no`） | `$T\p294\unc.vwx`。`VW Backup\` も隣にできる |
| `\\?\C:\…\lp.vwx` | **`\\%3F\C:\…\lp.vwx`**（`?` が化ける） | **50331649** | 変わらず（無題のまま） | できない |
| `\\?\UNC\localhost\C$\…\lpunc.vwx` | **`\\%3F\UNC\localhost\…`** | **50331649** | 変わらず | できない |
| `\\.\C:\…\dev.vwx` | そのまま | 0 | **`\\.\C:\…\dev.vwx`** | `$T\p294\dev.vwx` |
| ドライブ相対 `C:drel.vwx` | **空** | **50331652** | 変わらず | できない（作業フォルダ `C:\Program Files\VW2026` にも無い） |
| ルート相対 `\Users\…\p294\root.vwx` | **`Users\…\p294\root.vwx`**（先頭の `\` が落ちる） | **50331649** | 変わらず | できない |
| `…\p294\x\..\dd.vwx` | **`…\p294\dd.vwx`**（畳む） | 0 | **`…\p294\dd.vwx`** | `$T\p294\dd.vwx` |
| `…\p294\nox\..\dd2.vwx`（**`nox` は無い**） | **`…\p294\dd2.vwx`**（字面で畳む） | 0 | `…\p294\dd2.vwx` | `$T\p294\dd2.vwx`（`nox` は作られない） |
| `…\p294\x\..\..\p294\d6.vwx` | `…\p294\d6.vwx` | 0 | `…\p294\d6.vwx` | `$T\p294\d6.vwx` |
| `…\p294\.\d.vwx` | **そのまま（`.` が残る）** | 0 | **`…\p294\.\d.vwx`** | `$T\p294\d.vwx` |
| `…\p294\.\x\..\d4.vwx` | `…\p294\.\d4.vwx`（`..` だけ畳む） | 0 | `…\p294\.\d4.vwx` | `$T\p294\d4.vwx` |
| **`…\p294\x\.\..\d5.vwx`** | **`…\p294\x\d5.vwx`**（`..` が `.` を消す） | **0** | **`…\p294\x\d5.vwx`** | **`$T\p294\x\d5.vwx`**（OS の解釈なら `$T\p294\d5.vwx` のはず。**黙って別のフォルダに保存される**） |
| 260 文字超: `C:\…`（313 文字）・UNC（325 文字）・`\\?\C:\…` | そのまま（`\\?\` は `%3F` に化ける） | 50331649 | 変わらず | できない（親のフォルダは `\\?\` で先に作ってあった） |

- **ダイアログはどの行でも出ない。**
- 読み戻し（`\\%3F`・空・先頭の `\` の欠け・`.` の扱い）は `fileID->Set` の直後、保存の前に読めた。
- **UNC・`\\.\`・`.` を含むパスは、同じ文字列での上書き（2 回）と「閉じる」（`DoMenuName("Close", 0)`）がどれも通った**
  （`GSError=0`・ダイアログなし）。`..` は畳まれた文字列が図面のパスなので、渡した `x\..\dd.vwx` のままでも一覧の文字列でも通る。
- `…\x\..\dd.vwx` で保存した図面を開いている状態で、別の図面から
  `…\dd.vwx` を渡すと「すでに開かれています」（OK だけ）→ 50331649。
- `…\.\d3.vwx` を開いている状態で:

  | 別の図面から渡した文字列 | 結果 |
  | --- | --- |
  | `…\.\d3.vwx`（同じ文字列） | 警告「このファイルはすでに開かれています。」→ 50331649 |
  | `…\d3.vwx`（同じファイル） | ダイアログなし・50331649（既にあるため。上書きはされない） |

- `…\.\d3.vwx` を開いたまま `…\d3.vwx` を `OpenDocumentPath` すると、確認なし（6325 ms・戻り値 `true`）で
  `C:\Program Files\VW2026\d3 コピー 1`（`fIsInMemoryOnly=yes`）になった。
- `\\?\` を付けた 260 文字超のパスも保存されなかった（表の最後の行）。
- 別の計算機の共有は測っていない（この VM に相手が無い）。普通の利用者の権限では管理共有に届かないので、UNC の行は昇格した
  VW の結果である。

**環境（mac）**: VW 2026。macOS 27.0.1（Apple M1 Pro の仮想マシン）。本体のビルド `daf3cecc305c`。`$T` は一時ディレクトリの作業用フォルダ
（`/var/folders/…/T/VwSdkProbes-save-paths`）。手順は `steps-mac.do` と、続けて足した手順（下の「足して測った」）。

| 渡した形 | `IFileIdentifier` の読み戻し | `GSError` | 図面のパス（`GetOpenFilesList`） | 実際のファイル |
| --- | --- | --- | --- | --- |
| `…/p294/x/../dd.vwx` | **`…/p294/dd.vwx`**（畳む） | 0（42 ms） | **`…/p294/dd.vwx`** | `$T/p294/dd.vwx` |
| `…/p294/nox/../dd2.vwx`（**`nox` は無い**） | **`…/p294/dd2.vwx`**（字面で畳む） | 0 | `…/p294/dd2.vwx` | `$T/p294/dd2.vwx`（`nox` は作られない） |
| `…/p294/x/../../p294/d6.vwx` | `…/p294/d6.vwx` | 0 | `…/p294/d6.vwx` | `$T/p294/d6.vwx` |
| `…/p294/./d.vwx` | **そのまま（`.` が残る）** | 0 | **`…/p294/./d.vwx`** | `$T/p294/d.vwx` |
| `…/p294/./x/../d4.vwx` | `…/p294/./d4.vwx`（`..` だけ畳む） | 0 | `…/p294/./d4.vwx` | `$T/p294/d4.vwx` |
| **`…/p294/x/./../d5.vwx`** | **`…/p294/x/d5.vwx`**（`..` が `.` を消す） | **0** | **`…/p294/x/d5.vwx`** | **`$T/p294/x/d5.vwx`**（`$T/p294/d5.vwx` はできない。**黙って別のフォルダに保存される**） |
| `…/p294//s.vwx` | **`…/p294/s.vwx`**（畳む） | 0 | `…/p294/s.vwx` | `$T/p294/s.vwx` |
| `//var/…/p294//s2.vwx`（先頭と途中） | **`/var/…/p294/s2.vwx`**（どちらも畳む） | 0 | `/var/…/p294/s2.vwx` | `$T/p294/s2.vwx` |

- **同じ文字列での上書きと「閉じる」は、確かめた形（`x/../`・`./`・`//`・`x/./../`・先頭の `//`）のすべてで通った**
  （`GSError=0`・ダイアログなし・12〜26 ms）。`x/../`・`./`・`//` は一覧の文字列での上書きも通った。
- 保存の後で、渡した文字列を OS に聞くと「無い」と出た形がある。`nox/../dd2.vwx` は `nox` が無いので、`x/./../d5.vwx` は OS の解釈の
  `p294/d5.vwx` が無いので `stat` が失敗する（`GSError` は 0。ファイルは読み戻しの場所にある）。
- `…/x/../dd.vwx` で保存した図面を開いている状態で、別の図面から `…/dd.vwx` を渡すと
  警告「このファイルはすでに開かれています。」（OK だけ）→ 50331649。
- `…/./d3.vwx` を開いている状態で（Windows と同じ）:

  | 別の図面から渡した文字列 | 結果 |
  | --- | --- |
  | `…/./d3.vwx`（同じ文字列） | 警告「このファイルはすでに開かれています。」→ 50331649 |
  | `…/d3.vwx`（同じファイル） | ダイアログなし・50331649（8 ms。既にあるため。ハッシュは変わらず上書きされない） |

**足して測った（`OpenDocumentPath`。同じビルド）**

| 開いている図面 | 渡した文字列 | 戻り値 | 所要 | どうなるか |
| --- | --- | --- | --- | --- |
| `…/./e3.vwx` | `…/e3.vwx`（同じファイル・別の文字列） | `true` | 357 ms | **確認なしに `/Applications/VW2026/e3 コピー 1`（`fIsInMemoryOnly=yes`）**。「閉じる」で保存の確認が出る |
| `…/e4.vwx` | `…/./e4.vwx`（同じファイル・別の文字列） | `true` | 297 ms | 同じく `e4 コピー 1`。もう一度渡すと `e4 コピー 2` |
| `…/./e6.vwx` | `…/./e6.vwx`（**同じ文字列**） | **`false`** | 15 ms | 何も起きない（ダイアログなし・一覧は不変） |
| （閉じている） | `…/./e6.vwx` | `true` | 581 ms | **`.` が残ったパスで開く**（`fIsInMemoryOnly=no`）。その文字列のまま上書きも通る |
| （閉じている。`e7.vwx` は `p294b/` にある） | `…/p294b/x/./../e7.vwx` | **`false`** | 0 ms | 開かない（ダイアログなし。`p294b/x/e7.vwx` は無い） |

### 途中の段の末尾が `.` か空白の保存先（Windows。#299）

**問い**（[issue #299](https://github.com/min-nano/vectorworks-developer-sdk-reference/issues/299)）: 無題の図面を新しいパスへ保存するとき、途中の段の
末尾が `.` か空白だと、どこにどの名前で保存されるか。

**環境**: 上と同じ VM・昇格した VW。ビルド `3e4d0b8a0845`。`$T` は作業用フォルダ。プローブは `probes/runtime/save-trailing/`（調査の後に消した）。
読み戻しはどの行も渡した文字列のまま。「保存の前にある」は先に作っておいたフォルダで、末尾が `.` か空白のものは `\\?\` で作った。

| 渡した形 | 保存の前にある | `GSError` | 図面のパス（`GetOpenFilesList`） | 実際のファイル |
| --- | --- | --- | --- | --- |
| `…\x.\a.vwx` | どちらも無い | 50331649 | 変わらず（無題のまま） | できない。`x` も `x.` も作られない |
| `…\x..\a.vwx` | どちらも無い | 50331649 | 変わらず | できない。作られない |
| `…\x \a.vwx` | どちらも無い | 50331649 | 変わらず | できない。作られない |
| **`…\x.\a.vwx`** | **`x`** | **0** | **`…\x.\a.vwx`（`.` が残る）** | **`…\x\a.vwx`**（`GetFinalPathNameByHandleW` も `…\x\a.vwx`） |
| `…\x..\a.vwx` | `x` | 50331649 | 変わらず | できない（`x` には入らない） |
| `…\x \a.vwx` | `x` | 50331649 | 変わらず | できない（`x` には入らない） |
| `…\x.\a.vwx` | `x.`（`x` は無い） | 50331649 | 変わらず | できない（`x.` には入らない） |
| `…\x..\a.vwx` | `x..`（`x` は無い） | 0 | `…\x..\a.vwx` | `…\x..\a.vwx` |
| `…\x..\a.vwx` | `x..` と `x` | 0 | `…\x..\a.vwx` | `…\x..\a.vwx`（`x` には入らない） |
| `…\x \a.vwx` | `x `（`x` は無い） | 0 | `…\x \a.vwx` | `…\x \a.vwx` |
| `…\x \a.vwx` | `x ` と `x` | 0 | `…\x \a.vwx` | `…\x \a.vwx`（`x` には入らない） |

- **`GetFullPathNameW` の答えはファイルの場所と一致した**: `x.\a.vwx` → `x\a.vwx`・`x .\a.vwx` → `x \a.vwx`。`x..\`・`x...\`・`x \`・`x  \`・`x. \` は変わらない。
- **同じ文字列での上書きと「閉じる」は通った**（`GSError=0`・ダイアログなし。`x.\`・`x..\` は 2 回、`x \` は 1 回）。`VW Backup\` と `.a.lck` は実際のフォルダにできる。
- `…\x.\e.vwx` を開いている状態で（実体は `…\x\e.vwx`）:

  | 操作 | 結果 |
  | --- | --- |
  | 別の図面から `…\x.\e.vwx`（同じ文字列）へ保存 | 警告「このファイルはすでに開かれています。」（OK だけ）→ 50331649 |
  | 別の図面から `…\x\e.vwx`（同じファイル）へ保存 | ダイアログなし・50331649（既にあるため。上書きされない） |
  | `…\x\e.vwx` を `OpenDocumentPath` | `true`・確認なし（3270 ms）で `C:\Program Files\VW2026\e コピー 1`（`fIsInMemoryOnly=yes`） |

- 閉じた後に `…\x.\e.vwx` を `OpenDocumentPath` すると `true` で、**`x.\` が残ったパスで開く**（`fIsInMemoryOnly=no`）。その文字列のまま上書きも通る。
  `…\x\e.vwx` で開いた自分の図面を `…\x.\e.vwx` へ保存すると、ダイアログなし・50331649（上書きにならず、ファイルは変わらない）。
- **末尾の `.`・空白は、パスの末尾に来ると落ちた。** `GetFullPathNameW` は区切りで終わらない `…\x.`・`…\x..`・`…\x...` をどれも `…\x` にする。**親のフォルダの文字列を切り出して OS に聞くと、別のフォルダの答えが返る**:
  - `x..` だけがあるときの `…\x..`、`x ` だけがあるときの `…\x ` への `GetFileAttributesW` は 2（無い）。
  - **足せないフォルダ: `x..` と `x` の両方があり、`x..` にだけ `(WD,AD)` の拒否を付けると、`…\x..` への `CreateFileW(FILE_ADD_FILE)` と `AccessCheck` は `x` を見て「許す」と答えるのに、保存は 2 枚のダイアログ（#293 の親に足せないときと同じ文言）で止まった**（`GSError=0`・ファイルは変わらない）。親に一時ファイルを作る手（`…\x..\~名前`）だけは 5 を返した。
- 無題の図面のパス（`C:\Program Files\VW2026\名称未設定 9`、`fIsInMemoryOnly=yes`）をそのまま渡すと、書き込める場所なら `GSError=0` で
  `名称未設定 9` というファイルがアプリのフォルダにでき、`fIsInMemoryOnly=no` になった（昇格した VW。手順の誤りで踏んだ）。

### 新しいパスへの保存で、親のフォルダに書き込めないとき（#304）

**問い**（[issue #304](https://github.com/min-nano/vectorworks-developer-sdk-reference/issues/304)）: 無題の図面を
`SaveActiveDocumentPath` で**まだ無いパス**へ保存する。親のフォルダはあるがファイルを足せないとき、ダイアログが出るか。
CLI の `save` は上書き保存を持たず、新しいパスへの保存だけにする（#288・#293・#298 で上書き保存のダイアログを
前もって確かめきれなかったため）。

**実測（Windows）**: VW 2026（31.6.0）/ Windows 11 ARM64 の VM。**アカウントが管理者で VW も昇格して動いている**（#288）。
`probes/runtime/newpath-close/` の `steps-win-304.do` / `steps-win-304b.do` をブリッジで回した（刻みの中から呼んだ）。
ビルド `a188da4237a8`。どれも無題の図面に矩形を 1 つ作ってから保存した。見張りが窓の文言を書き、1 秒見せてから OK を押した。

| 場面（保存先の親のフォルダ） | `GSError` | 所要 | ダイアログ | ファイル |
| --- | --- | --- | --- | --- |
| 書ける（基準） | 0 | 109 ms | なし | できる |
| **`Everyone:(WD)` の拒否**（`FILE_ADD_FILE` だけ。フォルダは作れる） | **50331649** | 2 ms | **なし** | できない |
| `Everyone:(WD,AD)` の拒否（#293 と同じ形。#288 の「Write の拒否」もここ） | 50331649 | 5 ms | なし | できない |
| **読み取り専用のボリューム**（64 MB の VHD を `attributes volume set readonly`）の下のフォルダ・根 | 50331649 | 1 / 4 ms | なし | できない |
| **読み取り専用の共有**（`\\localhost\p304ro`。`net share /GRANT:Everyone,READ`。NTFS は書ける） | 50331649 | 4193 ms | なし | できない |
| フォルダに読み取り専用の属性（`attrib +r`。フォルダには効かない） | 0 | 60 ms | なし | できる |
| **`Everyone:(AD)` の拒否**（**サブフォルダの追加**だけを拒む。ファイルは足せる） | **0** | 2365 / 2258 ms | **警告**（下。OK だけ。押すまで戻らない） | **できる**。`VW Backup` はできない |
| 同上・続けて上書き保存（`save`） | 0 | 1477 ms | **同じ警告**（保存のたびに出る） | 置き換わる |
| 同上・**`VW Backup` を前もって作ってある** | 0 | 172 ms | **なし** | できる。`VW Backup\new-バックアップ-<時刻>.vwx` もできる |
| **`VW Backup` という名前のファイルがある**（拒否なし） | 0 | 1476 ms | **同じ警告** | できる |

警告の文言（題 `Vectorworks` の `#32770`、ボタンは OK＝ID 1 だけ）:

> バックアップフォルダを作成することができませんでした: C:\Users\…\p304\ad\VW Backup\

- ディレクトリに対する `icacls` の `WD` は `FILE_ADD_FILE`、`AD` は `FILE_ADD_SUBDIRECTORY`。
  最初の周では `AD` だけを拒否して「`FILE_ADD_FILE` の拒否」のつもりでいたが、保存が通って警告が出たので取り違えに気付いた。
  エクスプローラーの「書き込み」の拒否は両方を含む（#293 の `(WD,AD)`）。
- 警告が出ても `GSError` は 0 で、図面は保存先へ移り（`outSaved=yes`）、ファイルもできていた。警告が出たのは、保存の 1.1〜1.2 秒後（上書き保存では 0.3 秒後）。
- 「保存の前のバックアップ」の設定を切った場合は測っていない。基準の書けるフォルダでも初回の保存で `VW Backup` ができた回がある。
- **呼ぶ前の OS への問い合わせ**（`oscheck`。保存先の親について）:

  | 場面 | `CreateFileW(FILE_ADD_FILE, BACKUP_SEMANTICS)` | `AccessCheck(FILE_ADD_FILE)` | 一時ファイルを作る | 結果 |
  | --- | --- | --- | --- | --- |
  | 書ける | ok | 許す | ok | 保存できる |
  | `(WD)` / `(WD,AD)` の拒否 | **5** | **拒む** | **5** | 断られる（ダイアログなし） |
  | 読み取り専用のボリューム | **ok** | **許す** | **19**（`ERROR_WRITE_PROTECT`） | 断られる |
  | 読み取り専用の共有 | **5** | 許す（NTFS の ACL しか見ない） | 5 | 断られる |
  | `(AD)` の拒否 | ok | 許す | ok | **保存できて警告** |

  - 読み取り専用のボリュームでは `CreateFileW` も `AccessCheck` も「書ける」と答え、一時ファイルを作る手だけが 19 を返した。
  - 警告の場面（`VW Backup` を作れない）は、どの問い合わせでも「書ける」側だった。
- 昇格しない利用者では測っていない（#293 の非昇格の測定では、権限の無いフォルダへの新しいパスの保存は 50331649・ダイアログなし）。

**実測（mac）**: VW 2026（31.6.0）/ macOS 27.0.1（Apple M1 Pro の VM）。`steps-mac.do` の #304 の部分を
`vw_run_probe` で回した。ビルド `7961f913f452`。作り方は Windows と同じ（無題の図面に矩形 1 つ、見張りが文言を書いて 1 秒後に OK）。

| 場面（保存先の親のフォルダ。mac） | `GSError` | 所要 | ダイアログ | ファイル |
| --- | --- | --- | --- | --- |
| 書ける（基準） | 0 | 30 ms | なし | できる。**初回の保存で `VW Backup/new-バックアップ-<時刻>.vwx` もできた** |
| `chmod a-w` | **50331649** | 1 ms | **なし** | できない |
| **`chmod +a "everyone deny add_file"`**（ファイルの追加だけを拒む） | **50331649** | 1 ms | **なし** | できない |
| **`chflags uchg`**（Finder のロック） | 50331649 | 0 ms | なし | できない |
| **読み取り専用でマウントしたディスクイメージ**（`hdiutil attach -readonly`）の下のフォルダ・根 | 50331649 | 1 / 1 ms | なし | できない |
| **`chmod +a "everyone deny add_subdirectory"`**（ファイルは足せる） | **0** | 1320 ms | **警告**（231 ms 後に出る。OK だけ。押すまで戻らない） | **できる**。`VW Backup` はできない |
| 同上・矩形を足して続けて上書き保存（`save`） | 0 | 1113 ms | **同じ警告**（101 ms 後） | 置き換わる |
| **`VW Backup` という名前のファイルがある** | 0 | 1115 ms | **同じ警告**（102 ms 後） | できる |

警告の文言（`NNADialogWindow`、シートではない。ボタンは OK だけ）:

> バックアップフォルダを作成することができませんでした: /var/folders/…/p304/addsub/VW Backup/

- 断られた場面はどれも、図面は無題のまま（`fIsInMemoryOnly=yes`・`outSaved=no`）、保存先のフォルダは空のまま。
- 所要の 1.1〜1.3 秒の大半は見張りが OK を押すまでの 1 秒で、警告そのものは保存の 0.1〜0.2 秒後に出る（Windows は 1.1〜1.2 秒後）。
- **呼ぶ前の OS への問い合わせ**（`oscheck`。保存先の親について）:

  | 場面 | `access(W_OK)` | 一時ファイルを作る | 結果 |
  | --- | --- | --- | --- |
  | 書ける | 0 | ok | 保存できる |
  | `chmod a-w` | **−1・`EACCES`** | `EACCES` | 断られる（ダイアログなし） |
  | `deny add_file` | **−1・`EACCES`** | `EACCES` | 断られる |
  | `chflags uchg` | **−1・`EPERM`**（`st_flags` に `UF_IMMUTABLE`） | `EPERM` | 断られる |
  | 読み取り専用のディスクイメージ | **−1・`EROFS`** | `EROFS` | 断られる |
  | **`deny add_subdirectory`** | **−1・`EACCES`** | **ok** | **保存できて警告** |
  | `VW Backup` という名前のファイル（拒否なし） | 0（基準と同じ） | ok | **保存できて警告** |

  - `deny add_subdirectory` だけでも `access(W_OK)` は −1 を返した。
  - `VW Backup` という名前のファイルがある場面では `access` は 0 だった。
- 管理者でない利用者・ネットワークのボリュームは測っていない。
