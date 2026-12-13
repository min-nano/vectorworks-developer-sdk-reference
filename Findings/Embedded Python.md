# Vectorworks 内蔵の Python（`vs.*` スクリプトの実行環境）

Vectorworks に同梱された Python で `vs.*` のスクリプトを走らせるときの、実行環境の癖。
PIO のリセットスクリプトでも、ブリッジの `run_script`（[Script Execution](Script%20Execution.md)）
でも同じインタプリタで走る前提で書く。

**出典と確認水準。** 旧 Python PIO（配筋・配筋（単体）・柱の下マーク・垂木群。VW 2026 で運用し、
2026-12 にリポジトリを削除）の開発メモと、その自動更新スクリプト（`main.py`）が実機の不具合を
避けるために入れていた対処から移した。**切り分けの記録は残っていない**ので、断りの無いものも
含めてこのページの項目は **【推定】** として扱う（VW 2026 で踏んだら印を外し、記録を
`Metrics/` に足す）。**例外は「実機（VW 2026）で踏んだ」と断った項目**だけで、その記録は
[Metrics](../Metrics/Embedded%20Python.md) にある。

## インタプリタは実行のたびに作り直されない——`sys.modules` が残る【推定】

- VW はスクリプトの実行の間で Python インタプリタを保持する。**2 回目以降の `import` は前回
  読み込んだモジュールをそのまま返す**ので、ディスク上のコードを差し替えても古いまま動く。
- 差し替えたら、自分のパッケージ（`name == pkg or name.startswith(pkg + ".")`）を
  `sys.modules` から消してから `import` し直す。旧 PIO はこれで **VW を再起動せずに次の
  リセットから新しいコード**を使えていた。
- **C 拡張を含む依存ライブラリは消さない。** 一度ロードした C 拡張を `sys.modules` から外して
  再 `import` すると「reloaded a second time」の警告が出る。消すのは依存を入れ替えたときだけ。
- モジュールの大域変数（キャッシュ・カウンタ）も実行をまたいで残る。`run_script` で毎回
  まっさらな状態を前提にしない。

## `sys.executable` が Vectorworks 本体を指す——そのまま子プロセスに使わない【推定】

- 内蔵 Python では `sys.executable` が **Vectorworks のアプリ本体**を指すことがある。
  これを `subprocess` に渡すと **Vectorworks がもう 1 つ起動する**。
- pip も同じ罠を踏む。**インプロセスの pip でもビルドの途中で `sys.executable` を子プロセスとして
  起動する**ので、`sys.executable` が Python を指していないときは pip を走らせない。
- VW は内蔵 Python 用に `__PYVENV_LAUNCHER__` などの環境変数を立てており、**子のインタプリタが
  これを継ぐと、子の `sys.executable` も VW 本体を指す**。子プロセスを起こすときは環境から
  `__PYVENV_LAUNCHER__`・`PYTHONEXECUTABLE`・`PYTHONHOME`・`PYTHONPATH`・`PYTHONSTARTUP`
  を外す。
- 子プロセスに使う Python は、候補（`sys.base_prefix` / `sys.exec_prefix` / `sys.prefix` 配下の
  `python.exe`・`bin/python3`、`PATH` 上の `python3`、mac の `/usr/bin/python3`）を
  **短いタイムアウトで実際に走らせ、`sys.executable` の名前が `python` で始まることと
  `major.minor` が内蔵 Python と一致することを確かめてから**使う。応答しないものは kill して
  棄てる（バイナリ wheel を内蔵 Python で読めるよう、版の一致まで要る）。
- Windows では `creationflags=subprocess.CREATE_NO_WINDOW` を付けないとコンソール窓が出る。

## HTTPS と pip【推定】

- **内蔵 Python に CA 証明書のバンドルが無い場合がある。** `ssl.create_default_context()` で
  失敗したら、`certifi`（または `pip._vendor.certifi`）の `where()` を `cafile` に渡した
  コンテキストで試し直す。
- **内蔵 Python では pip を走らせられない場合がある。** 純 Python のパッケージは pip に頼らず、
  アーカイブを展開して下記の Python Externals へ置けば読み込める（旧 PIO の本体はこの方式。
  pip を使ったのは `certifi` のような依存だけ）。

## Python Externals（`import` できる置き場所）【推定】

- 場所は **ユーザーデータ（設定）フォルダの下の `Python Externals`**。
  `vs.GetFolderPath(-15)`（負の値はユーザー側のフォルダ、-15 が設定フォルダ）に
  `Python Externals` を繋いで得る。mac なら
  `~/Library/Application Support/Vectorworks/<版>/Python Externals`、Windows なら
  `%APPDATA%\Nemetschek\Vectorworks\<版>\Python Externals`。
- 手で入れるなら `pip install --target "<上のフォルダ>" .`。
- 同名のパッケージが別の場所にもあると、そちらを拾うことがある。**`sys.path` の先頭へ
  Python Externals を移してから** `import` する。

## PIO のリセットスクリプトで踏んだこと

- **`vs.GetCustomObjectInfo()` は 5 つの値を返す**——`(成否, オブジェクト名, オブジェクトハンドル,
  レコードハンドル, 壁ハンドル)`。**PIO 自身のハンドルは 3 番目**。4 つで受けると
  `ValueError: too many values to unpack (expected 4)` で止まる（**実機（VW 2026）で踏んだ**。
  5 という数と並びは公式スタブと SDK 索引による。[実測](../Metrics/Embedded%20Python.md#getcustomobjectinfo-を-4-値で受けたときの実機の記録)）。
  VectorScript の `VAR` 引数は Python では戻り値のタプルに並ぶので、数と順は [`SDK Index/VectorScript.md`](../SDK%20Index/VectorScript.md) の Python 欄で確かめる。
  **自作のモックで数を決め打ちしない**——旧 PIO はモックも 4 値で書いていたため CI をすり抜けた。
  公式の `vs.py` スタブ（下記「スタブでのテスト」）の署名どおりに返させる。
- **コントロールポイントの座標は `ControlPoint01X` / `ControlPoint01Y` の名前で読む**【推定】
  （付けたフィールド名では読めない。[Parametric Objects](Parametric%20Objects.md#python-pio-のコントロールポイントは-controlpoint01x-の名前でしか読めない推定)）。
- **`vs.GetRField` の数値パラメータは `150.0mm` のような単位付きの文字列で返る**【推定】。
  数値に直すときは単位を落として解釈し、読めなければ既定値に倒す。
- **`vs.GetPolyPt3D(path, i)` の添字は 0 始まり**【推定】（パスは `vs.GetCustomObjectPath`）。
- **リセット中のエラーはモーダルにしない。** リセットは図形を動かすたびに走るので、
  `vs.AlrtDialog` ではなく `vs.Message`（ステータスバー）に出す【推定】。
- `vs.Poly3D` の前に `vs.OpenPoly` / `vs.ClosePoly` で開閉を**明示的に**立てる（前の状態が
  残るトグル）【推定】。
- `vs.CreateExtrudeAlongPath(path, profile)` は **パスを消費する**ので、押し出しごとに
  パスを作り直す【推定】。

## スタブでのテスト

- 公式の `vs.py` スタブ（`Vectorworks/developer-scripting` の
  `Python/pages/files/vs.py`）を取ってきてモックの土台にすれば、`vs.*` を呼ぶコードを
  VW の外で `pytest` / `mypy` にかけられる。`vs` に型スタブは無いので mypy では
  `ignore_missing_imports` にする。
- 旧 PIO は `vs` に依存しない「計算」と `vs` だけに依存する「描画」を JSON の命令列で
  つないでいた。計算側は普通の Python で検証でき、`run_script` で走らせる部分を小さく保てる。
