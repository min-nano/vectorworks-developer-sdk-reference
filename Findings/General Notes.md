# 一般注記（General Notes）

番号付きの注記のリストを描くプラグインオブジェクト「一般注記」を、スクリプト（`vs.*`）で読み取り・作成・
変更する方法（[issue #384](https://github.com/min-nano/vectorworks-developer-sdk-reference/issues/384)）。
VW 2026 と 2025 の macOS で確認（2025 は読み書きまで。保存と PDF は 2026 だけ）。Windows は未確認。
実測は[計測記録](../Metrics/General%20Notes.md)。

## 結論

- **名前は `General Notes`**（型 86）。`vs.CreateCustomObjectN('General Notes', p, 0, False)` で作れ、
  設定のダイアログは出ない。
- **本文はパラメータには無い。** 個体の**プロファイルグループ**（`vs.GetCustomObjectProfileGroup`）の中の
  **2D 基準点（型 17）が注記 1 件**で、それに付くレコード **`NNA_GeneralNotes`** の `Text` が本文。並びが
  番号の順。件数を持つ欄は無い（基準点の数が件数）。
- **書くには、レコードを付けた基準点のグループを作り、`vs.SetCustomObjectProfileGroup` で差し替えて
  `vs.ResetObject`** する。追加・削除・並べ替えもこれで済み、図面に残骸は残らない。
- 描画が変わるのは、そのスクリプトの実行が終わった後
  （[Parametric Objects](Parametric%20Objects.md#python-のスクリプトの中で変えた-pio-の形はその実行が終わってから反映される)）。

## 本文のレコード `NNA_GeneralNotes`

| フィールド | 型 | 中身 |
| --- | --- | --- |
| `Text` | 文字 | 本文。**改行は `\r`**（`\n`・`\r\n` も値にはそのまま残り、描画では改行になる） |
| `__NoteDescrip` | 文字 | 説明。表示形式が `DescrFromDB` 系のとき番号の代わりに出る |
| `__UseFirst42` | 真偽（既定 `True`） | 本文の先頭 42 文字を説明に使う |
| `__LinkToDatabase` | 真偽（既定 `False`） | 注釈データベースに連動 |
| `__dbName` / `__dbUUID` / `__NoteUUID` | 文字 | 連動先 |
| `__IsUseReletivePath` / `__DBReletivePath` | 真偽 / 文字 | 相対パス（**綴りはこの通り**） |

- 図面に様式が無ければ `vs.NewField` で 9 つのフィールドを作る。あればそのまま使える
  （`vs.GetObject('NNA_GeneralNotes')` の型は 47）。
- **本文が空の注記は、値としては残るが描かれず、番号も付かない。**
- **全件を消すには `vs.SetCustomObjectProfileGroup(h, vs.Handle(0))`。** 戻り値は `False` だが消える。
- `Text` だけを `vs.SetRField` で直しても描画に反映される。ただし `__NoteDescrip` は古いまま。
- 差し替えは連動の情報を引き継がない。残すなら、基準点のレコードの全フィールドを写す。

## パラメータ

| 欄 | 中身 |
| --- | --- |
| `Header Text` | タイトル。空にするとタイトルの行ごと消える |
| `General Note Display` | `Numbers` / `NumbersWithoutDot` / `NumbersPreSuf` / `NumbersPreSufWithoutDot` / `Letters` / `LettersWithoutDot` / `LettersPreSuf` / `LettersPreSufWithoutDot` / `DescrFromDB` / `DescrFromDBWithoutDot` |
| `Prefix` / `Suffix` | 前後の記号。`PreSuf` 系のときだけ出る |
| `HorizontalTextAlignment` | `Left` / `Center` / `Right` / `Justify`（作成直後は一覧に無い `Auto`） |
| `Num Columns` / `Gutter Width` / `Break Text` | 段の数（1〜4）・段の間隔・段をまたぐか |
| `ControlPoint01X` | **1 段の幅** |
| `ControlPoint02X` | 番号から本文までのインデント |
| `Header Font Size` / `Body Font Size` | 文字の大きさ。**紙の上の mm × レイヤの縮尺**（1:100 で紙の 3.5 mm なら 350） |
| `Spacing` | 注記の間隔 |

- **【罠】幅とインデント（制御点）は、作成と同じ実行で書くと別の値になる**（9000 を書いて 187.5 や 18750）。
  次の実行で書けば残る。ほかの欄は作成と同じ実行で書ける。
- **【罠】一覧に無いキーもエラーにならずに保存され、番号の表示になる。** 書く側で検査する。キーは
  `vs.GetCustomObjectChoice('General Notes', 欄, i)` で取れる。
- 新規の図面の既定は幅が約 192 mm（1:100 の紙の上で 1.9 mm）しか無い。**幅の指定が事実上要る。**
- 書いても効かない: `Header Size` / `Body Size`（書いた値が戻される）・`Note Spacing` / `Body Spacing` /
  `Body Leading`（描画が変わらない）・`Scale In Symbol`（シンボルの外では `1:1` に戻る）。
- `DescrFromDB` 系は、説明の幅に合わせてインデントと幅を広げ、欄にも書き戻す。

## 探す・指す

- 図面の全部を拾う条件は **`INSYMBOL & INVIEWPORT & (PON='General Notes')`**（`vs.ForEachObject`）。
  `(PON='General Notes')` だけだと、シンボル定義とビューポートの注釈の中を拾わない。
- その 2 か所の個体は `vs.GetLayer` が NIL。親をたどると、シンボル定義は型 16、注釈は型 11 で終わる。
- **`vs.GetObjectUuid` は、本文の書き換え・保存して開き直しの後も変わらず**、`vs.GetObjectByUuid` で
  どの場所の個体も引ける。無い UUID は NIL（`FndError` は `False`）。
- 書き換えも作成も、取り消し 1 段で本文と描画が戻る。
