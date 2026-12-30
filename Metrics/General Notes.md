# 一般注記（General Notes）の計測記録

結論は [Findings](../Findings/General%20Notes.md)。[issue #384](https://github.com/min-nano/vectorworks-developer-sdk-reference/issues/384)。

- 環境: macOS の VM（Apple Silicon）、VW 2026 と 2025、2026-12-30。新規の空の図面（mm、レイヤの縮尺 1:100）。
- 手段: コマンドラインプラグイン（0.1.0-alpha.11 `f153050`）の `run_script` で `vs.*` の Python を実行。

## 名前とフィールド

`vs.CreateCustomObjectN` が非 NIL: `General Notes` のみ。NIL: `GeneralNotes`・`General Notes 2`・`General Note`・
`一般注記`。実体は `Plug-Ins/NotesManager.vwlibrary`、`GetLocalizedPluginName` は「一般注記」。付くレコードは
`General Notes` 1 つ、32 フィールド。作成直後の値（2025 も同じ）:

| 番号 | 名前 | 型 | 値 | 表示名 |
| --- | --- | --- | --- | --- |
| 1 | `Header Text` | 4 | `一般注記` | タイトル |
| 2 / 3 | `ControlPoint02X` / `Y` | 10 / 11 | `1.322916666666666e-01` / `0e00` | 注釈文字のインデント |
| 4 / 5 | `ControlPoint01X` / `Y` | 10 / 11 | `1.921171735564305e02` / `-1.520472222222222e02` | 全体の幅 (X) / (Y) |
| 6 | `Spacing` | 3 | `1` | 配置間隔 |
| 7 | `Enable Database` | 2 | `False` | — |
| 8 / 9 / 10 | `Header Font` / `Size` / `Style` | 4 / 3 / 1 | `Hiragino Sans W3` / `575.95464567` / `4` | — |
| 11 / 12 / 13 | `Body Font` / `Size` / `Style` | 4 / 3 / 1 | `Hiragino Sans W3` / `575.95464567` / `0` | — |
| 14 / 15 | `Body Spacing` / `Body Leading` | 3 / 3 | `1` / `0` | — |
| 16 | `__dbName` | 4 | `[:VW:]\Libraries\Defaults\Notes\General Notes.txt` | — |
| 17 / 18 | `__layerScale` / `__version` | 3 / 1 | `1` / `2900` | — |
| 19 | `General Note Display` | 8 | `Numbers` | 一般注記の表示 |
| 20 / 21 | `Header Text Style` / `Body Text Style` | 4 | 空 | — |
| 22 | `HorizontalTextAlignment` | 8 | `Auto` | 本文の位置揃え |
| 23 / 24 | `Prefix` / `Suffix` | 4 | 空 | 前記号 / 後記号 |
| 25 | `Note Spacing` | 7 | `5.08e01` | 注釈の幅 |
| 26 / 27 | `Num Columns` / `Gutter Width` | 8 / 7 | `1` / `1.27e01` | 注釈数 / 列・注釈の並び間隔 |
| 28 | `Break Text` | 2 | `False` | 注釈の文字かぶり |
| 29 / 30 | `Scale In Symbol` / `Custom Scale` | 8 / 3 | `1:1` / `1` | 縮尺（シンボル内）・カスタム縮尺 |
| 31 / 32 | `Header Font Size` / `Body Font Size` | 3 | `203.184` | — |

表示名が「—」のものは `__NNA_DO_NOT_CHANGE`。注記 0 件の個体の子は、タイトルの文字（型 10）1 個だけ。

## 本文の置き場所の特定

- フィールドに本文も件数も無い。0 件の新規の個体の `GetCustomObjectProfileGroup` は NIL。
- `NotesManager` の実行ファイルの読み込みと保存の処理を逆アセンブルして、プロファイルグループ・基準点・
  レコード `NNA_GeneralNotes` と 9 フィールドの名前を特定した。製品は保存のときにこの様式を非表示にする
  （`vs` に非表示にする関数は見当たらない）。
- 書き込みで確認: 基準点のグループを作って差し替えると、番号と本文が描かれた。

## 書き込み

```python
vs.BeginGroup()
for _ in notes:
    vs.Locus((0, 0))
vs.EndGroup()
g = vs.LNewObj()
c = vs.FInGroup(g)
for t in notes:
    vs.SetRecord(c, 'NNA_GeneralNotes')
    vs.SetRField(c, 'NNA_GeneralNotes', 'Text', t)
    vs.SetRField(c, 'NNA_GeneralNotes', '__NoteDescrip', t.split('\r')[0][:42])
    c = vs.NextObj(c)
vs.SetCustomObjectProfileGroup(h, g)
vs.ResetObject(h)
```

- 日本語・`\r`・`"`・`'`・`\`・カンマ・タブ・絵文字・5000 字の本文が、次の実行で同じ値で読めた。
- 追加・削除・並べ替え・差し替えの後の番号と本文の描画は、書いた通り。
- `Text` だけを直す方法と、グループごと差し替える方法の前後で、レイヤ直下の図形は 39 個のまま
  （型 86 が 37、11 が 1、15 が 1）。
- 保存 → 閉じる → 開くの前後で、全個体の UUID・本文・フィールド・子の文字が一致した（2026）。
- PDF に書き出して目で確認: 番号・2 行の注記・記号とタブ・折り返し・右寄せ・2 段（2026）。

## 探す条件（図面の全個体は 44）

| 条件 | 件数 | 拾わないもの |
| --- | --- | --- |
| `(PON='General Notes')` | 42 | シンボル定義・注釈 |
| `(INOBJECT & (PON='General Notes'))` | 42 | 同上 |
| `(INSYMBOL & (PON='General Notes'))` | 43 | 注釈 |
| `(INVIEWPORT & (PON='General Notes'))` | 43 | シンボル定義 |
| `(INSYMBOL & INVIEWPORT & (PON='General Notes'))` | 44 | なし |

この表の図面では、シンボルを 1 個だけ配置していた。

### 配置の数と `INSYMBOL`

別の新規の図面（2026）。一般注記を入れた定義: SymA（未配置）・SymB（2 個配置）・SymC（フォルダ OuterF / InnerF の中、未配置）・
SymD（グループの中、未配置）。SymE は中に SymA を配置しただけの定義。ほかにレイヤ直下・グループ・注釈に 1 つずつ。

| 条件 | 出た個体 |
| --- | --- |
| `INSYMBOL & INVIEWPORT & (PON=…)` | SymB の中（2 回、同じ UUID）・レイヤ・グループ・注釈 |
| 同上、SymE と SymC を 1 個ずつ配置した後 | 上に加えて SymA の中・SymC の中 |
| `INVIEWPORT & (PON=…)` | レイヤ・グループ・注釈（配置を足した後も同じ） |

- `vs.FSymDef` と `vs.NextSymDef`（`vs.NextObj` も同じ）: SymA・SymB・SymD・SymE（型 16）・OuterF（型 92）。
- `vs.FInFolder(OuterF)`: InnerF（型 92）。`vs.FInFolder(InnerF)`: SymC（型 16）。
- `vs.BuildResourceList(16, 0, '')`: 5 件（SymA〜SymE）。添え字は 1 から。0 と 6 は空文字列。
- `vs.FInSymDef` からたどって SymA〜SymD の中の 4 個すべてに届いた。SymE の中は型 15 だけ。
- 四角形を作り、上の読み取りを挟んでから取り消すと四角形が消えた（読み取りは取り消しの段を足さない）。
- 個体を (1000·i, 100·i) ずらすと、定義の中の個体の `GetSymLoc` もその値だった。
- 2025 も、列挙の 3 つ（`NextSymDef`・`FInFolder`・`BuildResourceList`）は同じ出力。

## 単位と幅（2025）

| 図面 | 書いた値 | 結果 |
| --- | --- | --- |
| m、シート（1:1） | 幅 0.18、本文 3.5 | 本文の右端 0.18、`Body Font Size` は 3.5 |
| m、1:100 | 幅 18、本文 3.5 × 100 | 本文の右端 18、1 行の高さ 0.525 m（紙の 5.25 mm。mm の図面と同じ） |
| mm、1:100 | 幅 18000、インデント 800 | そのまま読める |
| mm、1:100 | 幅 100 | 651.66 に広がる |

親の型の並び: レイヤ直下 31→32、グループの中 11→31→32、シンボル定義 16→54、注釈 11（`GetVPGroup(vp, 2)` と一致）。

## 取り消し

`run_script` の中の `vs.DoMenuTextByName('Undo', 0)` は 1 回では何も戻さず、同じスクリプトで続けて 2 回呼ぶと
1 段戻った。その方法で、`Text` だけの書き換え・グループの差し替え・新規作成のどれも、本文と描画が 1 段で戻った。
読み取りだけの実行を挟んでも同じ。やり直しは、取り消しと同じスクリプトの中でだけ効いた。

## 画面のダイアログ（2026）

個体を選択して `vs.DoMenuTextByName('Edit', 0)`。CLI の `dialog` でボタンを押して調べた（一覧の中身は読めない）。

- 何も変えずに OK: 本文・設定・子の図形は前と同じ。プロファイルグループの中:

  ```
  型 11 > 型 17、位置 (0,0)、レコード NNA_GeneralNotes
  Text '二行の\r注記'、__NoteDescrip '二行の'、__UseFirst42 'True'、__LinkToDatabase 'False'、
  __IsUseReletivePath 'False'、__dbName・__dbUUID・__DBReletivePath ''、
  __NoteUUID '{734D7F56-C4AC-43AA-A49F-B462283DC01D}'（OK の前は ''）
  ```
- レコードを写して並べ替え、1 件足すと、元の 3 件は `__NoteUUID` を保ち、足した分だけ空。もう一度 OK すると、それにも入った。
- 「すべてを削除」→ OK: 中身が空の型 11。そこへの再書き込みも通った。キャンセル: 変化なし。
- 開かなかった呼び方: `'Group Navigation Chunk', 1`（「プラグインオブジェクトに対して実行することはできません」）。
  `'Edit Group'`・`'Edit Plug-in Object'`・`'Edit Object'`・`'Edit PIO'`・`'General Notes'`・`'Group Navigation Items'` は
  メニューが見つからない。
- 「追加」のダイアログに文字を入れて足す操作は、していない。

インデントの下限（1:1）: `NumbersPreSuf`（括弧付き）2.5 mm で約 4.07、`Numbers` 2.5 mm で約 2.29、`Numbers` 5 mm で約 4.58。

## Windows（2026・2025、2026-12-30）

コマンドラインプラグインの `general_notes`・`set_general_notes`（PR 235 の `90b9549`。上の書き込み・探し方をそのまま使う）で確認。

- 作成・並べ替え・追加・削除・全件の削除・幅とインデント・番号の形式・2 段・両端揃え、日本語・改行・引用符・`\`・タブ・絵文字:
  書いた値と読み戻した値が一致（2026・2025）。
- 取り消し 1 回で、本文の変更・幅の変更・新規作成が戻る（2026・2025）。
- 未配置・2 個配置・フォルダの中のシンボル定義、グループ、注釈の個体が 1 回ずつ見つかる（2026・2025）。
- 保存 → 閉じる → 開くの前後で同じ（2026）。
- 単位ごとの幅の読み取り（2026）: mm・cm・m・小数表記のフィートは書いた値。フィート・インチ表記は数値として解析できない。
  単位 m にフィート系の書式を組み合わせると、18 が 59.055。どの場合も図形の実際の幅は書いた通り。

## 幅の文字列と表示の書式（mac・2026、2026-12-30）

`ControlPoint01X` に書き、次の実行で `vs.GetRField` した文字列を、そのまま `vs.ValidNumStr` と `vs.Str2Num` に渡した。

| 設定 | 書いた値 | `GetRField` | `ValidNumStr` | `Str2Num` |
| --- | --- | --- | --- | --- |
| mm、0・1・2 桁、桁区切りの有無 | 12345.678 | `1.2345678e04` | 12345.678 | 12345.678 |
| mm、0 桁、記号 | 12345.678 | `1.2345678e04mm` | 12345.678 | 0.0 |
| m、2 桁 | 12.345678 | `1.2345678e01` | 12.345678 | 12.345678 |
| m、0 桁、記号、桁区切り | 1234.5678 | `1.2345678e03m` | 1234.5678 | 0.0 |
| cm、0 桁、記号 | 1234.5678 | `1.2345678e03cm` | 1234.5678 | 0.0 |
| インチ、0 桁、記号、桁区切り | 1234.5678 | `1.234567800000000e03"` | 1234.5678 | 0.0 |
| フィート、0 桁、記号 | 12.3456 | `1.234560000000000e01'` | 12.345600000000001 | 0.0 |
| フィート・インチ（小数・分数とも） | 123.456（インチ） | `1.0288e01'` | 123.45599999999999 | 0.0 |

`ValidNumStr` の 1 つ目の戻り値はすべて `True`。設定は `vs.SetPrefInt(170, n)`（単位）・`vs.SetPrefLongInt(162, 桁数)`・
`vs.SetPref(163, …)`（記号）・`vs.SetPref(191, …)`（桁区切り）で変えた。

## 参照で入ったシンボル定義（mac・2026、2026-12-30）

`ISDK::CreateReference` で参照を作り、`vs.BuildResourceListN(16, 参照元のパス)` と `vs.ImportResourceToCurrentFile` で
参照元の定義を読み込んだ。`vs.IsResourceReferenced`: 読み込んだ定義は `(True, 参照元のパス)`、その中の一般注記は
`(False, '')`、自分の定義は `(False, '')`。
