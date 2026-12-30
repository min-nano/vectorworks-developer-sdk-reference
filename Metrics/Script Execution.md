# スクリプトの実行 — 計測記録

結論は [Findings「Script Execution」](../Findings/Script%20Execution.md)。

> ここには計測の手順と結果だけを置く。結論・解釈は Findings にある。

[issue #350](https://github.com/min-nano/vectorworks-developer-sdk-reference/issues/350) の調査。

## 測った環境

- VW 2026（Vectorworks Architect 2026）/ macOS / Apple Silicon。2026-12-05。
- 実機確認プラグイン（VwSdkProbes）のプローブ `script-errors`（PR #351）を、MCP ブリッジの
  `vw_run_probe` で新規の空図面に走らせた（ブリッジの受け付けは OS タイマーの刻みの中）。
- 走らせた回:

| 回 | 本体のビルド ID | プローブの版 | 節 |
| --- | --- | --- | --- |
| 1 | `8a08638093e8` | 2399cc5 | P01〜P12・C01〜C03・W01〜W07・A01〜A04・U01〜U03・V01〜V05・X01〜X03（X03 で固まった） |
| 2 | `ca6922faf5b0` | afe7736 | 1 回目の全部に、各節の前後の `Error Output`・A05・A06・V06 を足した（X03 は足跡簿により飛ばした） |
| 3 | `9fdbf048ff30` | f2e5c35 | 2 回目に C04・C05 を足し、X03 を外した |
| 4 | `9107c489f2d9` | 432241c | 3 回目に D01 を足した |

- 重なる節の結果（戻り値・ダイアログの有無・出力・`Error Output`）は回をまたいで同じだった。
  所要は 3 回目の値（4 回目も同じ範囲）。
- 1 回目は、包みの節の「包みの結果の行」の判定が `RunEx` のロガーだけを見ていたため `無` と出た
  （出力は `Begin` のロガーに `SXRESULT …` として届いていた）。2 回目で両方を見るように直し、`有` になった。

## プローブの手順

- エンジンは `IPythonScriptEnginePtr(IID_PythonScriptEngine)` と
  `IVectorScriptEnginePtr(IID_VectorScriptEngine)`。どちらも取れた。
- Python の 1 回: `ScriptContext_Begin(src, &beginLogger)` → （A の節だけ）
  `ScriptContext_AddVariable` / `AddVariableDef` → `ScriptContext_RunEx(&runLogger)`。2 つのロガー
  （`IPythonLogger`）を分け、`LogStdOut` / `LogStdErr` の呼ばれた回数・バイト数・中身を記録した。
- VectorScript の 1 回: `ExecuteScript(src)`。`CompileScript(src, showDialogs, ok, &line, &text)`。
- 各呼び出しの間だけ**見張り**のタイマー（共通モードの `CFRunLoopTimer`、100 ms ごと）を仕掛け、
  新しい窓の題・部品・文字を記録し、出てから約 1 秒後に「OK」を押した。
- 戻った後に `IsCurrentlyBuildingAnUndoEvent()` を読み、開いていれば `EndUndoEvent()` で閉じた。
- 2 回目から、各節の前後で `IApplicationFolders::GetUserFolder` → `GetFullPath` ＋ `Error Output` の
  更新時刻と中身を読み、変わっていれば中身を記録した。場所は
  `/Users/<user>/Library/Application Support/Vectorworks/2026/Error Output`。
- 包み（W・A04・U）は [Findings](../Findings/Script%20Execution.md#呼び方-包んで走らせる) の形
  （結果の行の頭は `SXRESULT `）。

## Python（P）

| 節 | ソース | 所要 | Begin のロガー | `Error Output` |
| --- | --- | --- | --- | --- |
| P01 | `print('hello')`・`vs.Rect(0,0,10,10)`・`print(vs.NumObj(vs.ActLayer()))` | 22 ms | stdout `hello\n1\n` | 変わらない |
| P02 | 3 行目 `y = x / 0` | 13 ms | stdout `before\n`・stderr `Traceback … File "<string>", line 3, in <module>\nZeroDivisionError: division by zero` | 変わらない |
| P03 | 2 行目 `undefined_name_sx` | 12 ms | stderr `… line 2 … NameError: name 'undefined_name_sx' is not defined` | 変わらない |
| P04 | 2 行目 `def f(:` | 15 ms | stderr `File "<string>", line 2 … SyntaxError: invalid syntax`（stdout なし） | 変わらない |
| P05 | `if True:` の次に字下げの無い行 | 15 ms | stderr `… line 2 … IndentationError: expected an indented block` | 変わらない |
| P06 | `vs.Rect('a','b','c','d')` の後に `print('after')` | 17 ms | stdout `after\n`（stderr なし） | `Error: The object described has zero size. It cannot be created.` |
| P07 | `vs.Rect(0)` の後に `print('after')` | 18 ms | stdout `after\n`・stderr `File "<string>", line 2, in <module>\n  File "<string>", line 1, in <module>\n`（×2。例外名なし） | `Error: Invalid number of parameters to the callback function. : index = 1 name=p1`・同 `index = 2 name=p2` |
| P08 | `print('日本語の出力 ✓')`・`print('a','b',sep='\|',end='!\n')` | 12 ms | stdout `日本語の出力 ✓\na\|b!\n`（呼ばれた 6 回・28 バイト） | 変わらない |
| P09 | 100 文字 × 20,000 行の `print` | 24 ms | stdout 呼ばれた 40,000 回・2,000,000 バイト。stderr `elapsed=0.011` | 変わらない |
| P10 | `import json`・`sx_state_global = 42`・`sys.sx_state_attr = 'kept'` | 18 ms | stdout `set\n` | 変わらない |
| P11 | P10 の後に読む | 13 ms | `global=None`・`json in sys.modules=False`・`sys attr='kept'`・`__name__='__main__'` | 変わらない |
| P12 | `vs.AlrtDialog('sx: probe alert')` の前後に `print` | 1,253 ms | stdout `before\nafter\n` | 変わらない |

- どの節も `ScriptContext_Begin=0`・`RunEx=0`。**`RunEx` のロガーはどの節でも呼ばれた回数 0。**
- P12 だけ窓が出た: 題 `""`・`NNADialogWindow`・文字 `sx: probe alert`・ボタン「OK」。出てから
  約 570 ms で見張りが見つけ、約 1.6 秒で押すと戻った（見張りの刻み 8〜11 回）。ほかの節は窓 0。
- 戻った後の undo の記録: P01・P07 は**開いている**（`EndUndoEvent=yes`）、ほかは閉じている。

## CompileScript（C）

| 節 | エンジン | ソース | `showDialogs` | 窓 | `ok` | 行 | `outErrorText` | `Error Output` |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| C01 | Python | `print('ok')` | false | 0 | yes | -2 | 空 | 変わらない |
| C02 | Python | 2 行目 `def f(:` | false | 0 | no | -2 | 空 | **空に書き換わった** |
| C03 | VectorScript | 3 行目 `ThisIsNotAValidCall(;` | true | 1（「スクリプトエラー」） | no | -2 | 空 | 下記の構文エラーの形 |
| C04 | VectorScript | 成功（`Rect`） | **false** | **1**（「コンパイルに成功しました。」） | yes | -2 | 空 | 変わらない |
| C05 | VectorScript | 成功（`Rect`） | true | 1（同じ） | yes | -2 | 空 | 変わらない |
| V05 | VectorScript | 3 行目 `ThisIsNotAValidCall(;` | **false** | **0** | no | -2 | 空 | 下記の構文エラーの形 |

- 「コンパイルに成功しました。」の窓: 題 `""`・`NNADialogWindow`・ボタン「OK」だけ。出てから
  約 100 ms で見つかり、押すと戻った（所要 1,150〜1,245 ms）。

## 包み（W）

| 節 | 利用者のソース | 所要 | `SXRESULT` の中身（要点） |
| --- | --- | --- | --- |
| W01 | P01 と同じ | 26 ms | `status: ok`・`stdout: "hello\n3\n"` |
| W02 | 2 行目 `def f(:` | 23 ms | `status: syntax`・`type: SyntaxError`・`line: 2`・`offset: 7`・`message: invalid syntax`・`text: "def f(:\n"` |
| W03 | 関数 `g` の中（2 行目）で 0 除算、4 行目で呼ぶ | 21 ms | `status: error`・`type: ZeroDivisionError`・`line: 2`・traceback に `File "<script>", line 4` と `line 2, in g` |
| W04 | `vs.Rect('a','b','c','d')` | 21 ms | `status: ok`（`Error Output` は P06 と同じ文） |
| W05 | `print('before')`・`sys.exit(3)` | 22 ms | `status: exit`・`code: "3"`・`stdout: "before\n"` |
| W06 | `名前 = '日本語'`・`print(名前 + ' ✓')`・`raise ValueError('理由: ' + 名前)` | 23 ms | `status: error`・`type: ValueError`・`message: 理由: 日本語`・`line: 3`・`stdout: "日本語 ✓\n"` |
| W07 | `x = 0` と `x += 1  # padding …` の行を並べたもの（1,048,632 バイト。包みは 1,399,310 バイト） | 79 ms | `status: ok`・`stdout: "lines 15888\n"` |

- どの節も窓 0。`SXRESULT` の行は `Begin` のロガーの stdout に 1 回（本文と改行の 2 呼び出し）で来た。

## AddVariable（A）

| 節 | 渡したもの | 走らせたソース | 結果 |
| --- | --- | --- | --- |
| A01 | `AddVariable("sx_var", <引用符・\・改行・CR・タブ・日本語・{g}・%s を含む文字列>)` | `print(len(sx_var))` ほか | stderr `File "<string>", line 2000\n    vs.sx_var = 'a\'b"c\\d\n … SyntaxError: EOL while scanning string literal` に続けて `NameError: name 'sx_var' is not defined` |
| A02 | `AddVariable("sx_big", <1,048,580 文字>)` | `print(len(sx_big))` | 同じく 2000 行目の `SyntaxError: EOL …`（値の中の改行の位置）＋ `NameError` |
| A03 | `AddVariableDef("sx_def", "1 + 2")` | `print(repr(sx_def))` | `NameError: name 'sx_def' is not defined` |
| A04 | `AddVariable("sx_user_src", "print('before')\nfor\n")`、包みの `__sx_src = sx_user_src` | 包み | 2000 行目の `SyntaxError: EOL …` ＋ `NameError`。包みの結果の行は出ない |
| A05 | `AddVariable("sx_line", "a'b\"c\\d 日本語")`（改行なし） | `print(vs.sx_line.encode('utf-8').hex())`・`'sx_line' in globals()` | 16 進 `61276222635c6420e697a5e69cace8aa9e`（期待と一致）・`global=False` |
| A06 | `AddVariableDef("sx_def2", "1 + 2")` | `print(repr(vs.sx_def2))` | `def=3` |

- `AddVariable` の戻り値はどれも 0。

## undo（U）

| 節 | 呼び出し元が記録を開いたか | 包みのソース | 走らせた後 | `EndUndoEvent` の後 | 取り消し 1 回目 | 2 回目 |
| --- | --- | --- | --- | --- | --- | --- |
| U01 | 開いた（`kUndoSwapObjects`） | `vs.Layer('sx-u1-a')`・`vs.Rect`・`vs.Layer('sx-u1-b')` | building=yes・a 有・b 有 | building=no | a 無・b 無 | a 無・b 無 |
| U02 | 開いた | `vs.Layer('sx-u2-a')`・`raise RuntimeError`・`vs.Layer('sx-u2-b')` | building=yes・a 有・b 無 | building=no | a 無・b 無 | 同じ |
| U03 | 開かない | `vs.Layer('sx-u3-a')`・`vs.Layer('sx-u3-b')` | **building=yes**・a 有・b 有 | building=no | a 無・b 無 | 同じ |

- 取り消しは `DoMenuName("Undo", 0)`（戻り値 0）。

## 何も作らないスクリプト・既存の図形を変えるスクリプトの取り消し（E・M）

[#359](https://github.com/min-nano/vectorworks-developer-sdk-reference/issues/359)。プローブ `script-undo-noop`（PR #364。役目を終えたので消してある）を、
`vw_run_probe` で新規の空図面に走らせた。2026-12-06。

| OS | 本体のビルド ID | 所要 | 備考 |
| --- | --- | --- | --- |
| Windows（VW 2026。上の「Windows（VW 2026）」と同じ VM） | `e16a6d73a251` | 2.11 s | M は取り消し 1 回。取り消しの後の状態を**取り消しの前に**読んでいた（下記） |
| macOS（VW 2026。UTM の仮想マシン） | `fc557609d94b` | 1.20 s | 取り消しの後で読むように直した版。M は変更ごとに下ごしらえを作り、取り消し 3 回 |

手順:

- 包みは上の W と同じ形（`compile` / `exec` を Python の中で行い、例外を捕まえて `SURESULT {…}` を `print`）。
  `ScriptContext_Begin` → `ScriptContext_RunEx`。
- 記録を開くときは `SetUndoMethod(kUndoSwapObjects)` → `NameUndoEvent`。取り消しは `DoMenuName("Undo", 0)`（戻り値はどれも 0）。
- 状態は、レイヤの名前の一覧（`GetDrawingHeaderFristMember` から辿る）・各レイヤの図形の数・名前で引いた矩形
  （`GetNamedObject`）の外接の左端・クラス・線の太さ。
- **E**: 「利用者の操作」として、レイヤ `su-Ex-a`、続けて `su-Ex-b` を作るスクリプトを 1 段ずつ（記録を開いて走らせ
  `EndUndoEvent`）積み、それから何も作らないスクリプトを走らせて閉じ、取り消しを 2 回掛けた。

| 節 | スクリプト | 閉じ方 | 走らせた後 |
| --- | --- | --- | --- |
| E1 | `print('hello')` | 記録を開いて `EndUndoEvent` | building=yes |
| E2 | `print('x'`（構文エラー。包みが `syntax` を返す） | 同じ | building=yes |
| E3 | `vs.GetObject('su-no-such-object')`（`0` が返る） | 同じ | building=yes |
| E4 | `y = x / 0`（`ZeroDivisionError`） | 同じ | building=yes |
| E5 | `print('hello')` | 記録を開いて `EndAndRemoveUndoEvent` | building=yes |
| E6 | `print('hello')` | 記録を開かない | **building=no** |

- mac: E1〜E6 のすべてで、**取り消し 1 回目で `su-Ex-b` が消え、2 回目で `su-Ex-a` が消えた**。
- Windows: E1〜E6 のすべてで、ログの「取り消し 1 回目」の行は b 有、「2 回目」の行は b 無・a 有、次の節の頭では
  a も無かった（Windows の版は、取り消しの後の状態を `DoMenuName` を呼ぶ前に読んでいた。各行は 1 つ前の取り消しの
  後の状態にあたる）。レイヤの数は 3 → 2 → 1（`レイヤ-1` だけ）で、残ったレイヤの図形の数は 2 のまま。

- **M**（mac）: 変更ごとに、レイヤ `su-<節>` と矩形 `su-<節>-r`（線の太さ 10）を作る下ごしらえを 1 段で積み、変更する
  スクリプトを走らせて閉じ、取り消しを 3 回掛けた。クラス `su-cls` は先に 1 段で作った。
  節は M1 `vs.HMove(h, 100, 0)`・M2 `vs.SetName(h, '<名前>x')`・M3 `vs.SetClass(h, 'su-cls')`・M4 `vs.DelObject(h)`・
  M5 `vs.SetLW(h, 50)`。それぞれ記録を開く（M1〜M5）と開かない（M1n〜M5n）。
  - 10 通りのすべてで、**取り消し 1 回目で変更が戻り、2 回目で下ごしらえ（レイヤと矩形）が消え、3 回目は
    この節のものに変化が無かった**。
  - 記録を開かない節は、走らせた後 `building=yes` で、プローブが `EndUndoEvent` で閉じた。
  - 戻った値: 左端 120 → 20・クラス `su-cls` → `一般`（`None` の表示名。M1 の下ごしらえだけ `None` と読めた）・
    線の太さ 50 → 10・名前 `…x` → 元の名前・消した矩形が戻った。
  - M4・M4n は、`vs.DelObject` の後のレイヤの図形の数が下ごしらえの 2 から **3** に増えて読め、取り消し 1 回目で 2 に戻った
    （矩形は名前で引けなくなっていた）。
- **M**（Windows。下ごしらえは 5 つの矩形を 1 段で作り、各変更の後に取り消し 1 回）: 10 通りのすべてで、次の節の頭
  （取り消しの後）では矩形が下ごしらえの値に戻っていた（左端 20・名前 `su-r2`・クラス `None`・`su-r4` 有・線の太さ 10）。
  最後の状態は下ごしらえと同じで、レイヤ `su-M` の図形は 6 のまま。記録を開かない節は走らせた後 `building=yes`。

## 対象の図面（D01）

4 回目。ブリッジが開いた新規の図面を A とし、プローブの中で `OpenDocumentPath(nullptr, false)` で
新規の図面 B を開いた。どちらの図面にもスクリプトでレイヤを 1 枚ずつ作らせ、各図面へ
`SwitchToOpenFile` で切り替えて `SxLayerExists`（レイヤの名前の一覧）で有無を読んだ。

- 開く前の `GetOpenFilesList`: `ref=2`・`ref=9`（A。アクティブ）。B を開いた後: `ref=2`・`ref=9`・
  `ref=10`（B。アクティブ）。`OpenDocumentPath=yes`。
- スクリプトは包み（Python）で `vs.Layer('<名前>')` の後に `vs.GetObject('sx-d1-py')` を `print`、
  VectorScript は `ExecuteScript` で `Layer('<名前>')`。

| 手順 | アクティブ | Python が作ったレイヤ | VectorScript が作ったレイヤ | `vs.GetObject('sx-d1-py')` |
| --- | --- | --- | --- | --- |
| D01a: `SwitchToOpenFile(A)=yes` の後 | A（`ref=9`） | `sx-d1-py` | `sx-d1-vs` | `FDDC7800` |
| D01b: `SwitchToOpenFile(B)=yes` の後 | B（`ref=10`） | `sx-d2-py` | `sx-d2-vs` | `0` |

D01b の後のレイヤの有無:

| 図面 | `sx-d1-py` | `sx-d1-vs` | `sx-d2-py` | `sx-d2-vs` |
| --- | --- | --- | --- | --- |
| `ref=2` | 無 | 無 | 無 | 無 |
| `ref=9`（A） | 有 | 有 | 無 | 無 |
| `ref=10`（B） | 無 | 無 | 有 | 有 |

- どの手順でも、ダイアログは出ず（新しい窓=0）、戻った後の undo の記録は開いていた
  （`EndUndoEvent=yes` で閉じた）。`Error Output` は更新されなかった。
- 前後で読んだ `NSApp` の `mainWindow` / `keyWindow` はどれも無かった（`(無)`）。
- 片付け: `SwitchToOpenFile(B)=yes` → `CloseDocument=no` → `SwitchToOpenFile(A)=yes`。その後の
  一覧は `ref=2`・`ref=9`（A。アクティブ）で、B は閉じていた。

## VectorScript（V・X02）

| 節 | ソース | 窓 | `ExecuteScript` | 所要 | `Error Output` |
| --- | --- | --- | --- | --- | --- |
| V01 | `Rect(0,0,10,10)` | 0 | 0 | 7 ms | 変わらない（戻った後の undo の記録は開いている） |
| V02 | 3 行目 `ThisIsNotAValidCall(;` | 1 | **1** | 1,153 ms | `Line #3:    ThisIsNotAValidCall(;` ＋ 位置の印 ＋ `{ Error: Identifier not declared. }` ＋ `{ Error: Expected a RUN statement at the end of the script }` |
| V03 | `j := 10 DIV i`（`i = 0`。5 行目） | 0 | 0 | 1 ms | `Error on line=5: P I - Division by zero.` |
| V04 | `a[k] := 1`（`k = 5`、`ARRAY[1..2]`。5 行目） | 1 | **0** | 1,146 ms | `Error on line=5: P K - Index outside array limits.` |
| V06 | 3 行目 `NoSuchProcedureSx(1);` | 1 | 1 | 1,243 ms | `Line #3:    NoSuchProcedureSx(1);` ＋ 位置の印 ＋ `{ Error: Identifier not declared. }` ＋ RUN の行の誤り |
| X02 | `HMove(h, 1, 1)`（`h` は NIL。5 行目） | 0 | 0 | 1〜2 ms | `Error on line=5: P H - Handle variable is NIL.` |

- V02・V04・V06 の窓: 題 `Vectorworks`・`NNADialogWindow`・文字「スクリプトエラーが起こりました。詳細については
  「エラー情報」を参照してください。」・ボタン「OK」「エラー情報の表示...」。出てから約 100 ms で見つかり、
  「OK」を押すと戻った（見張りの刻み 11〜12 回）。
- `Error Output` の改行は LF、構文エラーの引用行の末尾だけ CRLF。中身は毎回置き換わった（追記されない）。
- 1 回目の X02 の後（16:28）に読んだ `Error Output` の中身は `\nError on line=5: P H - Handle variable is NIL.\n`
  （48 バイト）だった。2 回目の開始時にも同じ中身が残っていた。

## Python の `vs.*` の失敗（X01）

- ソース: `h = vs.GetObject('sx-no-such-object')`・`print(repr(h))`・`print(repr(vs.GetName(h)))`・
  `vs.HMove(h, 1, 1)`・`print('after')`。
- 所要 16〜26 ms・窓 0・stdout `h=0\nname=''\nafter\n`・stderr なし。
- `Error Output`: `Error: Handle variable is NIL.` が 2 回（`GetName` と `HMove`）。

## 包みの無い `sys.exit(3)`（X03。1 回目だけ）

- ソース: `import sys`・`print('before')`・`sys.exit(3)`。16:28 に節に入り（足跡簿に `X03 begin`）、
  戻らなかった。ブリッジへの問い合わせ（`vw_lock_status`）も返らなかった。
- 16:50 の時点で Vectorworks の主プロセスは状態 `R`・CPU 100.1%。画面には題 `Vectorworks`・324×130 の
  窓が 2 枚あり、中身は描かれていなかった（AX の部品 0）。
- `sample <pid> 3` の主スレッド（1,956 サンプルすべて同じ）:

```text
ClockTick → RunProbeTool → RunProbesQuietly → RunOne → vw_payload_run → VwProbeBody
  → SxPy → SxRunPython → (Vectorworks) → PyRun_SimpleStringFlags
    → _PyErr_PrintEx → Py_Exit → exit (libsystem_c)
      → __cxa_finalize_ranges
        → libredshift-core.dylib（+0x9e1420〜0x9e1438・+0x999eec〜0x999f24・+0x1167878〜0x11678ac）
```

- `kill -9` で終了させた。クラッシュレポートは作られなかった。

## Windows（VW 2026）

- VW 2026（31.6.0.872399）/ Windows 11 ARM64 の仮想マシン（VW は x64 のエミュレーション）。2026-12-06。
  `vw_run_probe` で新規の空図面に 2 回走らせた（ブリッジのスプールへ要求ファイルを直に置いた）。

| 回 | 時刻（JST） | 本体のビルド ID | プローブの版 |
| --- | --- | --- | --- |
| W1 | 00:58 | `4ac38e4611ee` | 54a300a |
| W2 | 02:15 | `3b47cd122f1a` | 2d58a4c（`ErrorOut.txt` を読む） |

- **Windows では `Error Output` は作られず、同じユーザーフォルダの `ErrorOut.txt` に書かれた**
  （`C:\Users\<ユーザー>\AppData\Roaming\Nemetschek\Vectorworks\2026\ErrorOut.txt`）。W1 はプローブが
  `Error Output` を見ていたので `有無=無`、W2 は `ErrorOut.txt` を見て、下の表のとおり読めた。改行は CRLF。
- 節（P・C・W・A・U・V・D・X01・X02）の結果は W1 と W2 で同じ（戻り値・ダイアログの有無・出力）。W2 の値を載せる。
  X03（包みの無い `sys.exit(3)`）はプローブから外したままで、走らせていない。

| 節 | Windows の結果 | mac との違い |
| --- | --- | --- |
| P01〜P12 | 戻り値はすべて 0。出力と traceback は `Begin` のロガーへ、`RunEx` のロガーには 0 回。`print` 1 回が 2 回の呼び出し。P09（2 MB）は 4 万回・Python 側 63 ms。P11 は `global=None`・`json in sys.modules=False`・`sys attr='kept'`。P12 の `vs.AlrtDialog` は窓が 886 ms で出て、見張りが押すと戻った（刻み 11） | 所要が長い（P 66〜262 ms） |
| P06・P07・W04・X01 の `ErrorOut.txt` | 「Error: The object described has zero size. It cannot be created.」・「Error: Invalid number of parameters to the callback function. : index = 1 name=p1」（2 件）・「Error: Handle variable is NIL.」（2 件） | 同じ文 |
| C01〜C05 | C02（Python の構文エラー）は `ok=no`・行 `-2`・本文は空、`ErrorOut.txt` を空に書き換え。C03 はダイアログ・`ok=no`。**C04（`showDialogs=false` の成功）も「コンパイルに成功しました。」のダイアログ**（215 ms で出た） | 同じ |
| W01〜W07 | 包みの結果の行はすべて有・ダイアログ無し。W02 は行 2・桁 7、W03 は行 2（関数の中）、W05 は `exit` / `"3"`、W06 は日本語のまま、W07（1 MB）は ok | 所要 74〜189 ms・1 MB で 366 ms |
| A01〜A06 | A01・A02・A04 は `SyntaxError: EOL while scanning string literal` ＋ `NameError`。A03 は `NameError`（グローバルには無い）。A05 は `vs.sx_line` で一致・`global=False`。A06 は `def=3` | **構文エラーの行番号が 2002**（mac は 2000） |
| U01〜U03 | 3 つとも、`EndUndoEvent` の後の取り消し 1 回でレイヤ 2 枚（U02 は 1 枚）が消え、2 回目は変わらない | 同じ |
| V01〜V06 | 下の表 | 同じ |
| D01 | アクティブにした図面にだけレイヤができ、裏の図面からの `vs.GetObject` は `0` | 同じ |

| 節 | 窓 | `ExecuteScript` | 所要 | `ErrorOut.txt` |
| --- | --- | --- | --- | --- |
| V01 成功 | 0 | 0 | 9 ms | 書き換わらない |
| V02 構文エラー | 1（327 ms で出た） | 1 | 1428 ms | `Line #3:    ThisIsNotAValidCall(;` ＋ 位置の印 ＋ `{ Error: Identifier not declared. }` ＋ `{ Error: Expected a RUN statement at the end of the script }` |
| V03 整数の 0 除算 | 0 | 0 | 23 ms | `Error on line=5: P I - Division by zero.` |
| V04 配列の範囲外 | 1 | **0** | 1375 ms | `Error on line=5: P K - Index outside array limits.` |
| V06 無い手続き | 1 | 1 | 1373 ms | `Line #3:    NoSuchProcedureSx(1);` ＋ `{ Error: Identifier not declared. }` ほか |
| V05 `CompileScript(false)` の構文エラー | 0 | — | 3 ms | V02 と同じ |
| X02 NIL のハンドルを `HMove` へ | 0 | 0 | 6 ms | `Error on line=5: P H - Handle variable is NIL.` |

- ダイアログの題は「Vectorworks」、本文は「スクリプトエラーが起こりました。詳細については「エラー情報」を参照してください。」、
  ボタンは「OK」と「エラー情報の表示...」。**モーダルの間も `SetTimer` の見張りは刻み（約 1.1 秒で 11〜12 回）**、「OK」を押すと
  戻った。
- W1・W2 とも VW は落ちなかった。

### 包みの無い `sys.exit(3)`（Windows）

- VW 2026（31.6.0.872399）/ 同じ VM。DirectX（VirtIO GPU 3D）を有効にした後。2026-12-06。PR #360 の `script-errors`
  （ad105ad。X03 を X02 の後ろに戻した版）を `vw_run_probe` で新規の空図面に 2 回走らせた。

| 回 | 時刻（JST） | 本体のビルド ID | 走らせてからブリッジが「Vectorworks が動いていない」と返すまで | ダンプ |
| --- | --- | --- | --- | --- |
| W3 | 07:59 | `45a87e6a32fa` | 25 秒 | `Sentry\reports\2d9b14ce-….dmp`（3,168,432 バイト・07:59:18） |
| W4 | 08:05 | `b6b3e847306b` | 26 秒 | `Sentry\reports\14230483-….dmp`（3,075,520 バイト・08:05:35） |

- P〜X02 の節は W2 と同じ結果（戻り値・ダイアログの有無・`ErrorOut.txt`）。プローブのログは X03 の
  `ソース 39 バイト: "import sys\nprint('before')\nsys.exit(3)\n"` の行で終わっている（`before` も結果の行も無い）。
- 走らせた後、`Vectorworks2026` のプロセスは無かった。Windows のイベントログ（Application）には何も記録されていない。
- `VW User Log.txt` の最後の行は `SentryNativeOnWindows`・`Sentry is about to send an event to the server.`。
  Sentry の `.run` の中の session は `"status":"crashed"`。
- ダンプ（`%APPDATA%\Nemetschek\Vectorworks\2026\Sentry\reports\`）の例外の流れ（W3・W4 とも同じ）:
  例外コード `0x40000015`、引数 0 個、アドレス `sentry.dll+0x327F6`。
- W4 の例外のスレッド（tid 9912。スタックは 5,728 バイト）のスタックの値のうち、読み込まれたモジュールの範囲に入るものを
  上から拾った（記号は無い。戻りアドレスとは限らない）:

```text
ntdll+0x173030, sentry+0x23520, KERNELBASE+0x1F6A34, sentry+0x1A35D, KERNEL32+0xF2E24,
sentry+0x327D0, sentry+0x3541E, Vectorworks2026.exe+0x1473C7C / +0x47F057 / +0x463BB78,
ucrtbase+0x211B30, sentry+0x3287A, sentry+0x327F6, … ucrtbase+0x16094C, +0x19A17C, +0x160C5C,
ucrtbase+0x1609A0, +0x161B6C, +0x161B60, Vectorworks2026.exe+0x3C8240, ucrtbase+0x19992C,
BCGCBPRO3610u143+0x6E794, VCRUNTIME140+0x4C3A, … mfc140u（+0x9CA150 ほか）, USER32（+0xB4BC4 ほか）
```

- 次の起動は、ふつうのホーム画面から始まった（復旧の確認などは出なかった）。

## `vs.FndError()` と `Error Output` の書かれる時点（FE）

[issue #381](https://github.com/min-nano/vectorworks-developer-sdk-reference/issues/381)。2026-12-30、macOS 26.6.2 の仮想マシン
（Apple Silicon）、VW 2026 と 2025。プローブではなく、CLI プラグイン（`cli` 0.1.0-alpha.11、`f153050`）の `run_script`
（上の包みと同じ形で `ScriptContext_RunEx` を呼ぶ）で、自分で開いた新規の図面に走らせた。Python は 2026・2025 とも 3.9.2。

`Error Output` をスクリプトの中から `os.stat` と `open` で読んだ（3 回とも同じ。値は 1 回目）:

| 時点 | 更新時刻（ns） | 大きさ | 中身 |
| --- | --- | --- | --- |
| 始め | 1798596490070996435 | 44 | 前の実行の `Error: Handle to text object is not valid.` |
| `vs.HMove(NIL,1,1)` の後 | 1798596503569071908 | 0 | 空 |
| `vs.Rect(0,0,0,0)` の後 | 同じ | 0 | 空 |
| `vs.Rect(0,0,100,100)` の後 | 同じ | 0 | 空 |
| `vs.CreateCustomObjectN('存在しないPIO',…)` の後 | 同じ | 0 | 空 |
| 実行の後 | 1798596503570278971 | 140 | 失敗 3 件の文面が順に並ぶ |

成功だけの実行では変わらなかった。`ctypes` の `fflush(NULL)` を呼んでも途中では書かれなかった。

`vs.FndError()` を続けて 2 回読んだ値:

| 直前の呼び出し | 1 回目 | 2 回目 |
| --- | --- | --- |
| 実行の始め | False | False |
| `HMove(NIL)`・大きさ 0 の `Rect`・存在しない PIO・存在しないシンボル・名前の重複・引数不足・廃止された関数・`GetBBox(NIL)` | True | False |
| 成功した `Rect`・1 回目の `SetName`・`HArea(矩形)`・存在しないハッチの `SetVectorFill` | False | False |
| 失敗の後に、成功する `Rect`・`GetObject`・`NumObj`・`GetLName` を 1 回または 3 回 | True | False |
| 失敗を読まずに終えた、次の実行の始め | False | False |
| コールバックの中で失敗した `ForEachObject` | True | False |

下 3 行と `HMove(NIL)` は 2025 でも同じだった。

`vs` は `module` で `dir` は 3253 個（組み込み関数 2256・Python の関数 982・`int` 8・`type` 3 ほか）。全部の関数を包んだ
モジュールを `sys.modules['vs']` に置いた実行で、7 件の失敗の行と関数名（関数・ループの中を含む）が全部正しく出た。
矩形 5,000 個のループ: 包みなし 144・159・136 ms、`FndError` の包み 158・168・139 ms。包みの準備は 4.5〜13.4 ms。

余分な図形: 6 つの失敗した呼び出しの前後で `vs.NumObj` を比べた。`vs.Rect((0,0))` だけが 0 → 1（種類 3、外形
`((0.0, 1e+100), (1e+100, 0.0))`）。`MoveTo((0,0),1,2,3)`・`Rect('a','b','c','d')`・存在しない関数・`GetBBox(NIL)`・
`HMove(NIL)` は 0 のまま。

Windows（2026-12-30、Windows 11 ARM64 の仮想マシン、VW 2026、`cli` の `893f609`、Python 3.9.2）:

- `FndError`（3 回実行）: 失敗の後に True、読むまで True のまま、読むと False、次の実行の始めは False、コールバックの中の
  失敗は戻った後に True、成功だけなら False。
- ファイルは `%APPDATA%\Nemetschek\Vectorworks\2026\ErrorOut.txt`。最初の失敗で 0 バイトになる。同じ失敗を 60 回起こした
  実行の途中の大きさは、16 回目で 512、31 回目で 1024、46 回目で 1536 バイト。残りは実行の後に書かれていた。
- 矩形 5,000 個のループ（`cli` の `f153050`）: 包みなし 371・413・357 ms、毎回 `FndError` を読む版 331・343・374 ms。
- VW 2025（`cli` の `59d087d`）でも `FndError` の値と、512 バイトごとの書き出し（16・31・46 回目）は同じ。

## SDK の宣言（`ci-debug`）

- `IPythonScriptEngine.h` / `IVectorScriptEngine.h` の全文（`sdk-ls`）: どの宣言にも説明文は無い。
  `CompileScript(script, inShouldDisplayDialogs, outWasCompiledSuccessfully, outLineNumberOfSelectedError,
  outErrorText)`・`ReportRuntimeWarning` / `ReportRuntimeError(text)`・`Repository_*`・Python の
  `ScriptContext_Begin(script, logger, loader)`・`AddPackagePath`・`AddVariableDef(name, rightSideValue)`・
  `AddVariable(name, double)`・`AddVariable(name, const TXString&)`・`Run()`・`RunEx(logger)`。
- `sdk-grep 'ScriptContext_|ReportRuntimeError|HadScriptErrors|CompileScript\('`: 使っているのは
  `VWFC/Tools/ImageComparisonTesting.cpp` だけで、`ScriptContext_Begin(script)` →
  `AddVariable("settingsfile", <パス>)` などの文字列 → `ScriptContext_Run()`。`CGenericLogger::HadScriptErrors`
  （`GenericLogger.cpp:48`）。
- `sdk-grep '(var|kKludge|ov)[A-Za-z]*(Script|ScriptErr|ErrorDialog|Debug)'`: `varDebugWriteRenderworksFilePath`（243）・
  `varShowImagingDebug`（416）・`varDidCancelScriptMenuCommand`（996。「For internal use only - Set to true to notify that
  script menu command was closed with Cancel.」）の 3 件だけ。
