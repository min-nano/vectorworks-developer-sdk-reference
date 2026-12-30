# スクリプトの実行（任意の Python / VectorScript を走らせて失敗を受け取る）

呼ぶ側が渡した任意のソースを、プラグインの OS タイマーの刻みから走らせ、成否・出力・
エラーの種類・行番号・本文を、**人を止めるダイアログを出さずに**受け取れるかの話
（[issue #350](https://github.com/min-nano/vectorworks-developer-sdk-reference/issues/350)）。
VW 2026 の macOS（Apple Silicon）と Windows（ARM64 の VM）で確認。手順・ログは[計測記録](../Metrics/Script%20Execution.md)。
**Windows の違いは `Error Output` のファイル名（`ErrorOut.txt`）だけ**（下記「[Windows](#windows)」）。

どれも実機確認プラグインのブリッジの受け付け（OS タイマーの刻み。
[Timers and Notifications](Timers%20and%20Notifications.md)）から呼んだ結果である。
スクリプトエンジンの基本（Python から `vs.*` を使うなら `ExecuteScript` ではなく
`ScriptContext_Begin` → `ScriptContext_Run(Ex)`）は [Undo](Undo.md)「間接経路」。

## 結論

| 問い | 答え |
| --- | --- |
| 刻みから呼べるか | **呼べる。** Python（`ScriptContext_Begin` → `RunEx`）も VectorScript（`ExecuteScript`）も通り、`vs.*` で図形を作れる |
| Python の失敗はダイアログになるか | **ならない。** 捕まえない例外も構文エラーも、traceback（行番号つき）が**ロガーの stderr** に来るだけで、戻り値は 0 のまま |
| Python の失敗を行番号つきで受け取れるか | **受け取れる。下記「包み」で走らせる**のがよい。構文エラーは行・桁、実行時エラーは利用者のソースの行、`sys.exit()` は終了コードを 1 行の JSON で返せた |
| VectorScript の失敗はダイアログになるか | **なるものとならないものがある。** 構文エラー・無い手続き・配列の範囲外はモーダルの「スクリプトエラー」ダイアログ、整数の 0 除算・NIL のハンドルはダイアログ無しで黙って続く |
| VectorScript の失敗の行と理由を受け取れるか | **受け取れる——ユーザーフォルダの `Error Output`（Windows は `ErrorOut.txt`）に毎回書かれる**（ダイアログが出る場合も出ない場合も）。戻り値・`CompileScript` の出力引数には来ない |
| ダイアログを抑える口があるか | **無い。** `ExecuteScript` に引数は無く、program variable・`kKludge*` にも見当たらない【ヘッダ根拠】。出たダイアログは、同じプロセスの刻み（共通モードのタイマー）から押せる |
| `vs.*` の失敗した呼び出しを特定できるか | **できる——呼び出しの直後に `vs.FndError()` を読む**（下記「[`vs.FndError()`](#vsfnderror-で失敗した呼び出しを特定する)」）。`Error Output` は遅れてまとめて書かれ、行番号も無い |
| `vs.*` が触る図面 | **SDK のアクティブな図面**（`SwitchToOpenFile` で切り替えたもの）。裏の図面へは届かない——対象の図面へ切り替えてから走らせる（下記「[対象の図面](#対象の図面)」） |
| 包みの無い `sys.exit()` | **【危険】Vectorworks が使えなくなる**——mac では固まり（CPU 100% のまま戻らず、強制終了が要った）、Windows では数秒でプロセスごと落ちる。どちらも未保存の変更は失われる。包みで `SystemExit` を捕まえること |

## Python

### 呼び方: 包んで走らせる

利用者のソースを **base64 で埋め込んだ包み**を `ScriptContext_Begin(包み, logger)` →
`ScriptContext_RunEx(logger)` で走らせる。包みは Python の中で `compile` / `exec` し、
`SyntaxError`・`SystemExit`・`BaseException` を捕まえ、`sys.stdout` / `sys.stderr` を差し替えて
集めた出力ごと、**1 行の JSON を `print` する**（実例はプローブ `script-errors` の `SxWrapper`。
PR #351 の履歴にある）。

```python
import sys, io, json, traceback, base64
src = base64.b64decode('<利用者のソースの base64>').decode('utf-8')
out, err = io.StringIO(), io.StringIO()
res = {'status': 'ok'}
saved = (sys.stdout, sys.stderr)
sys.stdout, sys.stderr = out, err
try:
    exec(compile(src, '<script>', 'exec'), {'__name__': '__main__'})
except SyntaxError as e:          # 行・桁・本文
    res = {'status': 'syntax', 'line': e.lineno, 'offset': e.offset, 'message': e.msg}
except SystemExit as e:           # 捕まえないと VW が固まる
    res = {'status': 'exit', 'code': repr(e.code)}
except BaseException as e:        # 利用者のソース（'<script>'）の最後の行を拾う
    tb = [f for f in traceback.extract_tb(e.__traceback__) if f.filename == '<script>']
    res = {'status': 'error', 'type': type(e).__name__, 'message': str(e),
           'line': tb[-1].lineno if tb else None}
finally:
    sys.stdout, sys.stderr = saved
res['stdout'], res['stderr'] = out.getvalue(), err.getvalue()
print('RESULT ' + json.dumps(res, ensure_ascii=False))
```

- **どの失敗でもダイアログは出ず、戻るまで 20〜80 ms**（1 MB のソースでも 70 ms）。
- 関数の中の例外も、**利用者のソースの行**（`<script>` の最後の枠）が取れる。日本語の例外文・出力も
  そのまま JSON に入る。
- **ソースは base64 で埋め込む。`ScriptContext_AddVariable` では渡せない**（下記）。

### ロガーと出力

- **出力・traceback は `ScriptContext_Begin` に渡したロガーに来る。** `RunEx` に渡したロガーには
  どの場合も 1 度も来なかった。両方に同じロガーを渡しておけばよい。
- `print` 1 回は本文と改行の **2 回の呼び出し**に分かれて来る。UTF-8。2 MB（4 万回の呼び出し）でも
  落ちず、Python 側の所要は 11 ms だった。
- 包みを使わない場合でも、失敗は stderr の traceback（`File "<string>", line N`）で分かる。
  戻り値（`VCOMError`）では分からない。

### `vs.*` の失敗は例外にならない

- **`vs.*` に誤った型・数の引数や NIL のハンドルを渡しても、Python の例外にならず、黙って続く**
  （`vs.Rect('a', …)` は何も作らずに次の行へ、`vs.HMove(0, …)` も同じ）。包みは `ok` を返す。
- **理由は `Error Output` に書かれる**（「The object described has zero size」「Invalid number of
  parameters …」「Handle variable is NIL.」。行番号は付かない）。`vs.*` の失敗まで拾いたいなら、
  走らせる前後で `Error Output` を比べる（下記「VectorScript」と同じ読み方）。
- 引数の数が足りないときは、stderr に例外名の無い `File "<string>", line N` の枠だけが出た。

### `vs.FndError()` で失敗した呼び出しを特定する

（[issue #381](https://github.com/min-nano/vectorworks-developer-sdk-reference/issues/381)。mac の VW 2026・2025 と
Windows の VW 2026 で確認。Windows の 2025 は未確認。[実測](../Metrics/Script%20Execution.md#vsfnderror-と-error-output-の書かれる時点fe)）

- **`vs.FndError()` は、`vs.*` の失敗の後に `True` を返し、読むと `False` に戻る。** 途中で別の呼び出しが成功しても、読むまで
  `True` のまま。だから**失敗した呼び出しを特定するには、呼び出しのたびに読む**。次の実行には持ち越さない。
- コールバック（`vs.ForEachObject` など）の中の失敗も、戻った後に読める。
- **`vs` の関数を包んで呼び出しのたびに読めば、失敗した行と関数名が分かる。** `sys.modules['vs']` を、包んだ関数を持つ
  モジュールに実行の間だけ差し替えると、`import vs`・`from vs import *` のどちらも包みを通る。矩形 5,000 個の所要は
  包みの有無で変わらなかった。
- **`Error Output` では特定できない。** 最初の失敗でファイルが空になり、文面はその実行の失敗の分が**遅れてまとめて**
  書かれる（1 回の実行の失敗は全部、起きた順に残る）。mac では実行の終わりだけ、Windows では 512 バイトたまるごとと
  実行の終わりだった。1 回の失敗で文面が複数並ぶ関数もある（`vs.GetBBox` に NIL）。
- **Vectorworks が失敗と見なさない誤りは、`FndError` にも `Error Output` にも出ない**: 存在しない欄・レコードへの
  `vs.SetRField`、数値の欄への数値でない文字列（0 になる）、未作成のクラス・レイヤの名前（作られる）、
  存在しないハッチの `vs.SetVectorFill`（戻り値だけが `False`）、余分な引数。値を読み戻して確かめる。
- **【罠】引数の足りない `vs.Rect((0,0))` は、失敗と報告されるのに、大きさ 1e+100 の矩形を図面に残す。**

### `ScriptContext_AddVariable` は任意の文字列を渡せない

- **`AddVariable(name, value)` は、ソースの後ろに `vs.<name> = '<value>'` という 1 行を足すだけ。**
  引用符と `\` はエスケープされるが、**改行はされない**ので、改行を含む値は構文エラー
  （`EOL while scanning string literal`。2000 行目として報告される）になり、スクリプトそのものが
  走らない。1 MB の値も同じ。
- 変数は **`vs.<name>`** にできる（グローバルの `<name>` ではない）。改行の無い値なら、引用符・`\`・
  日本語を含めてそのまま読めた。
- `AddVariableDef(name, 式)` は右辺を**式として評価**して `vs.<name>` に入れる（`'1 + 2'` → `3`）。

### 呼び出しをまたぐ状態

- 前回のグローバル変数は残らない（`__name__` は毎回 `'__main__'`）。前回 `import` した `json` も
  `sys.modules` に残っていなかった。**`sys` に付けた属性は残った**——インタプリタは同じものが使われ
  続ける。

### 【危険】包みの無い `sys.exit()`

- 捕まえられなかった `SystemExit` を、埋め込みの Python は `Py_Exit` → C の `exit()` で処理する。
  **Vectorworks はプロセスごと終了しようとし**（保存の確認は出ない）、終了処理（静的なオブジェクトの
  後始末。レンダラのライブラリの中）で **CPU 100% のまま 20 分以上戻らなかった**。強制終了するしかなく、
  開いていた図面の未保存の変更は失われる。**包みで必ず `SystemExit` を捕まえる。**
- **Windows では固まらず、プロセスが落ちる**（VW 2026。2 回とも。下記「[Windows](#windows)」）。どちらの OS でも
  呼んだ側には何も返らない。

## VectorScript

| 場面 | ダイアログ | `ExecuteScript` の戻り値 | `Error Output` |
| --- | --- | --- | --- |
| 成功 | 無し | 0 | 書かれない |
| 構文エラー | **出る** | 1 | `Line #3: <その行>` ＋ 位置の印 ＋ `{ Error: Identifier not declared. }` |
| 無い手続きの呼び出し | **出る** | 1 | 同じ形（構文エラーとして扱われる） |
| 配列の範囲外 | **出る** | **0** | `Error on line=5: P K - Index outside array limits.` |
| 整数の 0 除算 | 無し | 0 | `Error on line=5: P I - Division by zero.` |
| NIL のハンドルを `HMove` へ | 無し | 0 | `Error on line=5: P H - Handle variable is NIL.` |

- **`Error Output` は、失敗のあった実行のたびに丸ごと書き換えられる**（前の実行の中身は残らない）。場所はユーザー
  フォルダの直下（mac: `~/Library/Application Support/Vectorworks/2026/Error Output`、
  Windows: `%APPDATA%\Nemetschek\Vectorworks\2026\ErrorOut.txt`）。プラグインからは
  `IApplicationFolders::GetUserFolder` → `IFolderIdentifier::GetFullPath` に `Error Output` を足して
  得られた。**成功したときは書き換わらない**ので、前の失敗の中身が残っている——**走らせる前の更新時刻と
  中身を控え、変わったときだけ読む**。
- 「スクリプトエラー」のダイアログの本文は「スクリプトエラーが起こりました。詳細については
  「エラー情報」を参照してください。」だけで、**行番号と理由は載らない**（「エラー情報の表示...」の先）。
  ダイアログを読むより `Error Output` を読むほうが早い。
- **出たダイアログは、同じプロセスの刻みから押せる。** モーダルの間も共通モードの
  `CFRunLoopTimer` は回り（1.1 秒で 11〜12 回）、「OK」を押すと `ExecuteScript` は戻った。
  別のプロセスから押す方法は [Dialogs from Other Processes](Dialogs%20from%20Other%20Processes.md)。

### `CompileScript` で事前に確かめる

- **失敗すると、`showDialogs=false` ならダイアログを出さずに `ok=no` を返し、行と理由を
  `Error Output` に書く。** 出力引数の行番号は `-2`、`outErrorText` は空のまま（`showDialogs=true` でも同じ。
  こちらは「スクリプトエラー」のダイアログを出す）。
- **成功すると、`showDialogs=false` でも「コンパイルに成功しました。」のダイアログを出す**（毎回。
  刻みの中でも同じ。[Undo](Undo.md) の【罠】と同じ）。
- だから「構文を先に確かめてから走らせる」は、**成功のダイアログを押す仕掛けが要る**。構文エラーを
  ダイアログなしで知るだけなら `CompileScript(false)` ＋ `Error Output` で足りるが、どのみち
  `ExecuteScript` の実行時エラー（配列の範囲外）でダイアログが出うるので、**刻みから押す仕掛けは
  どちらにしても要る**。
- Python の `CompileScript(false)` は、構文エラーでも `ok=no`・行 `-2`・本文は空で、`Error Output` を
  空に書き換えるだけだった。使えない（包みの `compile` を使う）。

## undo

- **スクリプトが図形を作ると、undo の記録が開いたまま戻ってくる**（呼び出し元が開いていなくても）。
  呼び出し元が `EndUndoEvent` で閉じれば、**取り消し 1 回で、スクリプトが作ったもの（レイヤ 2 枚と
  矩形）が全部戻った**。
- 呼び出し元が先に `SetUndoMethod(kUndoSwapObjects)` で記録を開いてから走らせても同じ（1 段）。
  **途中で例外になったスクリプト**も、それまでに作ったものが 1 回で戻った。
- 図形を作らない失敗（例外・構文エラー）の後は、記録は閉じていた。
- **何も作らない・変えないスクリプトは、取り消しの段を増やさない**（mac・Windows。
  [#359](https://github.com/min-nano/vectorworks-developer-sdk-reference/issues/359)。
  [実測](../Metrics/Script%20Execution.md#何も作らないスクリプト既存の図形を変えるスクリプトの取り消しem)）。
  `print` だけ・構文エラー・`vs.*` の失敗だけ（無い名前の `GetObject`）・実行時エラーを、呼び出し元が開いた
  記録の中で走らせて `EndUndoEvent` で閉じても、**次の取り消しは利用者の直前の操作を戻した**（空振りしない）。
  その次は、さらに前の操作を戻した。レイヤと図形の数は戻し方どおりで、図面は壊れなかった。
  `EndAndRemoveUndoEvent` で閉じても、記録を開かずに走らせても同じ。
  - だから **`run_script` のように「記録を開いて走らせ、戻ったら `EndUndoEvent` で閉じる」作りは、
    スクリプトが何もしなくてもそのままでよい**。記録が空かどうかを読む関数は SDK に無い【ヘッダ根拠】が、
    読む必要も無い。[Undo](Undo.md) の「登録が 1 件も無いときはイベントごと捨てる」（空のイベントを残すと
    図面が壊れる）は、この経路（Python のスクリプトエンジン）では起きなかった。
- **既にある図形を変えるスクリプトも、取り消し 1 回で元に戻る**（mac・Windows）。`vs.HMove`・`vs.SetName`・
  `vs.SetClass`・`vs.DelObject`・`vs.SetLW` のどれも、記録を開いても開かなくても、`EndUndoEvent` の後の
  取り消し 1 回で変更が戻り、2 回目はその前の操作を戻した（mac で確かめた。Windows は 1 回目まで）。
  - 記録を開かずに走らせても、スクリプトは**記録を開いたまま戻る**（`building=yes`）。作る場合と同じく、
    呼び出し元が `EndUndoEvent` で閉じる。

## 対象の図面

- **Python の `vs.*` も VectorScript も、SDK のアクティブな図面に書く。** 図面を 2 枚開き、
  `SwitchToOpenFile` でアクティブにした方にだけレイヤができた（もう一方には何も入らない）。
  **裏の図面を対象にしたいときは、`SwitchToOpenFile` で切り替えてから走らせればよい**
  （[実測](../Metrics/Script%20Execution.md#対象の図面d01)）。
- **`vs.GetObject` も、アクティブな図面の中しか探さない。** 裏の図面で作ったレイヤの名前を引くと
  `0`（NIL）が返った。別の図面のものを名前で拾えると思わない。
- 戻ったら呼び出し元の図面へ `SwitchToOpenFile` で戻す（スクリプトは図面を切り替えないが、
  切り替えたのは呼び出し元なので）。図面の行き来そのものは [Documents](Documents.md) を参照。
- OS の窓として前に出ているかは測れていない（走らせている間 Vectorworks が前面のアプリでなく、
  `mainWindow` / `keyWindow` が取れなかった）。ただ、書き込み先を決めるのは上のとおり SDK の
  アクティブな図面であって、窓の並びを整える必要は無い【推定】。

## Windows

VW 2026 / Windows（ARM64 の VM。x64 のエミュレーション）で同じプローブを 2 回走らせた
（[実測](../Metrics/Script%20Execution.md#windowsvw-2026)）。

- **VectorScript の失敗の行と理由は、ユーザーフォルダの `ErrorOut.txt` に書かれる**
  （`%APPDATA%\Nemetschek\Vectorworks\2026\ErrorOut.txt`。`Error Output` という名前のファイルは作られない）。
  中身の書式は mac と同じで、改行は CRLF。読み方（走らせる前の時刻と中身を控え、変わったときだけ読む）も同じ。
  `GetUserFolder` に足す名前を OS で分ける。
- それ以外は mac と同じだった: Python の失敗はダイアログにならず `Begin` のロガーの stderr へ・包みで
  行と桁・`vs.*` の失敗は例外にならない・`AddVariable` は改行を渡せない・VectorScript のダイアログが出る場面と
  戻り値・`CompileScript` の成功のダイアログ（`showDialogs=false` でも）・undo の 1 段・対象はアクティブな図面。
- **モーダルのダイアログの間も `SetTimer` の刻みが入り直し、同じプロセスから「OK」を押せた**（mac の
  `CFRunLoopTimer` と同じ。約 1.1 秒で 11〜12 回）。
- 違いは細部だけ: `AddVariable` の構文エラーが報告される行が 2002 行目（mac は 2000）、Python の所要が長い
  （包みで 74〜189 ms・1 MB で 366 ms。VM のエミュレーションの値）。
- **包みの無い `sys.exit()` は、固まらずに Vectorworks のプロセスごと落とす**（DirectX を有効にした後の同じ VM で
  2 回。[実測](../Metrics/Script%20Execution.md#包みの無い-sysexit3windows)）。走らせてから数秒でプロセスが消え、
  保存の確認は出ない。クラッシュ報告（Sentry）のダンプが残り、例外は `0x40000015`（`abort()` が上げるもの）、
  落ちたのは主スレッドで、スタックには C ランタイム（`ucrtbase.dll`）の上にクラッシュ報告の処理が積まれていた。
  mac と同じく `Py_Exit` → `exit()` の後始末の中で止まり、終わり方だけが違う、と読める【推定】（Windows のダンプには
  Python の枠が拾えていない）。**包みで `SystemExit` を捕まえるのは Windows でも同じく必須。**

## 未確認のまま残っているもの

- 無い（#350 の範囲で Windows に残っていた包みの無い `sys.exit()` は上で確かめた）。
