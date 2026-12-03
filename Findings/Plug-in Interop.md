# プラグイン間の呼び出し（ほかのプラグインの機能を名前で呼ぶ）

あるプラグインモジュール（呼ぶ側）から、**別のプラグインモジュールの機能を名前で
呼び出す**手段。引数と結果をどう受け渡すか、呼べる時機、相手が居ないときの振る舞い
（[issue #217](https://github.com/min-nano/vectorworks-developer-sdk-reference/issues/217)・
[issue #233](https://github.com/min-nano/vectorworks-developer-sdk-reference/issues/233)・
[issue #335](https://github.com/min-nano/vectorworks-developer-sdk-reference/issues/335)・
[issue #338](https://github.com/min-nano/vectorworks-developer-sdk-reference/issues/338)・
[issue #339](https://github.com/min-nano/vectorworks-developer-sdk-reference/issues/339)）。
主に macOS / VW 2026 で確認（#233 は mac / Windows）。**#335 / #338 / #339（型・名前・署名）は macOS の VW 2025 と 2026、
Windows の VW 2025 で測った**（3 つとも同じ結果。Windows の VW 2026 は測っていない）。実測の表・宣言の引用・経緯は
[計測記録](../Metrics/Plug-in%20Interop.md)。

「プラグインがいつ読み込まれるか・殻と本体に割る話」は
[プラグインモジュール](Plug-in%20Modules.md)。こちらは**読み込み済みのモジュール同士が
どう呼び合うか**である。

## 結論（先に）

| 経路 | 使えるか | 引数と結果 |
| --- | --- | --- |
| **`ISDK::CallPluginLibrary`**（プラグインライブラリルーチンを名前で呼ぶ） | **これが本命。モジュールを跨いで実際に呼べた**（実機確認済み）。相手が `kVLIBScopeUniversal` で登録していれば呼べる。**`kVLIBScopeSDKOnly` の相手は呼べない**（VW 2025・2026 / macOS、VW 2025 / Windows。下記【訂正】） | **最大 11 本＋結果 1 つ。** **表は VW を素通りする**——どの型も値がそのまま往復した（同上。下記「型ごとの受け渡し」）。2 次元配列は未測定 |
| **`ISDK::DoMenuName`**（メニューコマンドを内部名で起動） | **ある**（長らく「無い」と書いていた。下記【訂正】）。**名前で引けて、コマンドが実際に走ることまで実測した** | **渡せない。** 名前と chunk 番号だけ、戻りは `short` 1 つ |
| **スクリプトエンジン**（`IVectorScriptEngine` / `IPythonScriptEngine`） | 使える（[Undo](Undo.md)「間接経路」で実機確認済み） | スクリプトの**文字列を組んで**渡す。結果は Python のロガー経由 |
| **C の ABI**（`dlsym` / `GetProcAddress`） | 技術的には可能だが**勧めない**（下記 4） | — |

**呼ぶなら `CallPluginLibrary`。** 名前で結ばれるので相手の実装やビルドに縛られず、
引数と結果が型つきで往復する。ただし**提供側の名前と scope には落とし穴がある**（下記
「名前と scope の決め方」——VS から見える名前は VectorScript / Python の名前空間にも入る）。
**OS タイマーの刻みの中からも呼べる**（下記「呼べる時機」）。
**提供側は戻り値の型を `fParams` の最後の欄で伝える**（下記【罠】）。

## 1. `ISDK::CallPluginLibrary` — プラグインライブラリルーチンを名前で呼ぶ

- 宣言は `ISDK.h:1712`（`CallPluginLibrary(routineName, PluginLibraryArgTable*, Sint32 status)`）。
  `routineName` は提供側が `SFunctionDef::fName` に書いた名前（または VLIB リソースの名前）で、**プラグインのユニバーサル名でも
  ファイル名でもない**（[宣言](../Metrics/Plug-in%20Interop.md#1-isdkcallpluginlibrary--プラグインライブラリルーチンを名前で呼ぶ)）。

### 実測: 別々のモジュールの間で、名前だけで呼べた

（macOS。互いのシンボルを知らない別々の dylib の間。[実測](../Metrics/Plug-in%20Interop.md#実測-別々のモジュールの間で名前だけで呼んだ)）

- **文字列・数値・真偽が双方向に通る。** 入力は `args[]`、結果は `functionResult`、
  **VAR（出力）引数は呼ぶ側が渡した `args[]` の欄に書き戻される。**
- **居ない相手に当てても落ちない**——戻り値 `false`・結果欄（`functionResult.argType`）は `kNullArgType` のまま。
  **成否は戻り値、値は結果欄。型を見てから読む**（getter は型が合わないと `VWFC_ASSERT`）。
- 実装例: [`plugin/src/ProbeLibrary.cpp`](../plugin/src/ProbeLibrary.cpp)（登録は
  [`plugin/src/ModuleMain.cpp`](../plugin/src/ModuleMain.cpp)）。

### 呼べるかは提供側の `scope` 次第——【訂正】ヘッダの説明と実際が食い違う（VW 2025・2026 / macOS、VW 2025 / Windows）

- ヘッダの説明は「`kVLIBScopeUniversal`（0）はどこからでも、`kVLIBScopeVSOnly`（1）は VS だけ、
  `kVLIBScopeSDKOnly`（2）は SDK だけ、`kVLIBScopeNemetschekOnly`（255）は VW 本体だけ」
  （[表](../Metrics/Plug-in%20Interop.md#提供側の-scope-の定義minicadcallbacksh)）。
- **【訂正】VW 2025・2026（mac）で測ると逆だった**——**SDKOnly の相手は `CallPluginLibrary` から呼べず**
  （戻り値 `false`。第 3 引数 `status` を 0・1・2・3・255・-1 にしても同じ）、**VSOnly の相手は呼べた**。
  255 は呼べない。VS 側の `VerifyLibraryRoutine` は 0・1 で `True`、2・255 で `False`
  （[2025 の表](../Metrics/Plug-in%20Interop.md#scope-ごと25-周目)・[2026 の表](../Metrics/Plug-in%20Interop.md#scope-ごと14-周目)）。以前ここに「SDKOnly なら呼べる」
  「VSOnly は SDK から呼べない」と書いていたのは【ソース根拠】で、実機で試したのは Universal だけだった
  （#217 / #233）。
- **VW 2026（mac）でも、VW 2025 の Windows でも同じ**——SDKOnly は `false`、VSOnly は `true`
  （#338・[#339](../Metrics/Plug-in%20Interop.md#339-vw-2025--windows-で測り直した)）。**だから SDK から呼ばれたい
  提供者は Universal（か VSOnly）で登録する**——その代わり VS / Python の名前空間に入るので、下の
  「名前と scope の決め方」を守る。
- `SFunctionDef::fScope` は `Sint8` なので、255 は `static_cast<Sint8>(kVLIBScopeNemetschekOnly)` と
  書かないとコンパイルが通らない（読み戻すと -1）。

### 引数テーブル（最大 11 本＋結果 1 つ）

- `kMaxPluginLibraryArgs = 11` ＋ `functionResult`。型（`EPluginLibraryArgType`）は点・ハンドル・
  色・関数参照・2 次元の動的配列まで揃い、多くに `…VarArgType` / `…InOutArgType` がある
  【ヘッダ根拠。実機で通したのは文字列・長整数・真偽と、その VAR 版】
  （[構造体](../Metrics/Plug-in%20Interop.md#引数テーブル最大-11-本結果-1-つ)）。
- **ハンドルが渡せる**（`kHandleArgType` = 25 / `kHandleVarArgType` = 26）【ヘッダ根拠】。
  255 文字を超える文字列は `kCharDynarrayArgType` に `SetArgDynArrayChar`（`SetArgString` は
  Python 側で落ちる）【ソース根拠】。

### 【罠】生の `PluginLibraryArgTable` を自分で宣言しない

- **`argType` はコンストラクタで初期化されない**——埋めなかった欄はスタックのゴミ。SDK 同梱の
  唯一の用例（`IIFCSupport.h` の `IFC_QueryInterface`）がまさにそれをやっているので**真似しない**
  （[引用](../Metrics/Plug-in%20Interop.md#引数テーブルを自分で宣言したときの実測)）。
- **呼ぶ側は `VWFC::PluginSupport::VWPluginLibraryArgTable` を使う**（全欄を `kNullArgType` で埋め、
  そのまま渡せる）【ソース根拠。上の実測もこれで組んだ】。
- `IFC_QueryInterface` はこのビルドでは引けなかったが、「無い」のか IID が合わないのかは区別
  できない（範囲外。詰めていない）。あのコードは `#ifdef _VWFC_FOR_VW125x` の中——VW 12.5 時代の
  互換層で、SDK の中で `_VWFC_FOR_VW125x` を定義している場所は無い【ヘッダ根拠】。

### `argType` は setter が立てる（ただし VAR の文字列だけは例外）

- `SetArgLong` / `SetArgString` / `GetArgLongVar()` が型を立てる。**VAR の文字列には setter が無い**
  ——**先に `raw->args[1].argType = kStringVarArgType;` を立ててから** `SetArgString` で書けば VAR の
  まま保たれ、実際に `"out:i217"` が返った（[表](../Metrics/Plug-in%20Interop.md#setter-ごとに立った-argtypeソースと実測)）。
- 第 3 引数 `status` の用途は SDK に書かれていない。**`0` を渡す**（SDK の用例も実測も `0`）。

### 呼ばれる側を C++ で提供する

（[VWFC の足場と `SFunctionDef`](../Metrics/Plug-in%20Interop.md#呼ばれる側を-c-で提供した構成)）

- 登録するのは **`IExtensionVSFunctions`**、受け口は **`IVSFunctionsEventSink`**。VWFC の
  `VWExtensionVSFunctions` / `VWVSFunctions_EventSink` / `VWPluginLibraryRoutine` と登録マクロで組む。
  関数の表 `SFunctionDef` は **`fName == nullptr` で終端**【ソース根拠】。
- **`Execute` に来る `action` は関数名ではなく表の添字**【ソース根拠】。
  **`BEGIN_LIB_DISPATCH_MAP_Ex` は添字の上限を見ない**（想定外の添字が来たら表の外を読む）
  **ので、範囲検査は自分で書く。**
- **`Initialize()` が `kExtensionVSFunctionsInitFlag_DontOpenResource` を返せば `.vwr` の VLIB
  リソースが要らない**（この形で実機の登録が通った）。関数の定義はコードの表が持っているので、
  リソース側に同じものを置かずに済む（既定の `_None` だと VW がリソースを探しにいく）。
- **登録は殻（起動時に読まれる側）に置くほかない**（VW は `plugin_module_main` で受け取った番地を
  握り続けるため。[プラグインモジュール](Plug-in%20Modules.md)「まだ確かめていないこと」の「本体側から
  イベントを登録する」と同じ話）。**呼ぶ側は本体でよい。**

### 【罠】戻り値の型は `fParams` の**最後の欄**で伝える——書かないと署名がずれて書き出される

（#233 / [PR #237](https://github.com/min-nano/vectorworks-developer-sdk-reference/pull/237)。mac / Windows。
[書き出しの比較](../Metrics/Plug-in%20Interop.md#戻り値の型の伝え方と書き出される署名の実測)）

- **`fHasReturnValue = true` の関数は、`fParams` の最後に戻り値の欄（名前と型）を足す。** 戻り値の
  型を渡す口が無く【ソース根拠】、**VW は並びの最後の欄を戻り値として読む**。

  ```cpp
  {kLibSumName, "VwSdkProbes", "2 つの整数の和を返す", 1, kVLIBScopeUniversal,
   /*fHasReturnValue*/ true,
   {{"a", kLongArgType}, {"b", kLongArgType}, {"result", kLongArgType}}},  // ← 最後が戻り値
  ```

- 足さないと、起動時に Plug-ins 直下へ書き出される `VWPluginLibraryRoutines.h` / `.p` の署名で
  **最後の引数が戻り値に化ける**。**`CallPluginLibrary` での受け渡しはどちらでも同じに通るので、
  SDK から呼んでいるだけでは気付けない。** 書き出しは起動のたびに作り直される（Windows）ので、
  古い書き出しを手で退ける必要は無い。
- **【訂正】ずれた書き出しが Windows の起動時の落ち（`0xe0000001`）を招く、は誤りだった。** 原因は
  殻の時計が起動時の読み込み直しで古い番地を指したまま残ること（[プラグインモジュール](Plug-in%20Modules.md)
  「【罠】Windows の VW は起動時にモジュールを一度降ろして読み込み直す」）。以前の「3 ファイルを
  退けると起動した」は、留めない殻の落ち方が起動ごとの番地の巡り合わせで変わることで説明が付く。
- 帰結: ライブラリ関数を足したら、**書き出された `VWPluginLibraryRoutines.p` を 1 度開いて署名を
  見る**。VectorScript から呼んだときにどうなるかは確かめていない。

### 型ごとの受け渡し（#335・#338・#339。VW 2025・2026 / macOS、VW 2025 / Windows）

（呼ぶ側は本体、呼ばれる側は殻。殻のタイマー（mac は `CFRunLoopTimer`、Windows は `SetTimer`）の
刻みの中から呼んだ。
[2025 の表と手順](../Metrics/Plug-in%20Interop.md#335-型ごとの受け渡し名前の重複登録されたシグネチャvw-2025--macos)・
[2026 の表](../Metrics/Plug-in%20Interop.md#338-vw-2026--macos-で測り直した)・
[Windows の表](../Metrics/Plug-in%20Interop.md#339-vw-2025--windows-で測り直した)。2026 も Windows も値・型・一致はすべて同じ）

- **VW は引数テーブルを素通りさせる。** 呼ばれた側が見た表の番地は呼ぶ側が渡した番地と同じで、
  **型の照合も変換もしない**——登録が REAL のルーチンに `kLongArgType` を立てて渡せば `kLongArgType` の
  まま届き、登録より少なくても多くても（0 本・6 本）`true` で届く。**記述の型が登録と違っても、
  VW は止めてくれない**（照合は呼ぶ側の責任。下記「登録されたシグネチャを呼ぶ前に読む」）。
- **値はそのまま往復する。** 次の型すべてで、入力・出力（VAR）・入出力（IN OUT）・戻り値が
  期待どおりに往復した。実数は `-0`・非正規数・`DBL_MAX`・`inf`・`NaN` までビット単位で同じ。
  真偽に 2 を入れても 2 のまま届く。
  - 整数 `kInteger…`（1 / 2 / 40）・長整数 `kLong…`（3 / 4 / 41）・実数 `kReal…`（5 / 6 / 43）・
    真偽 `kBoolean…`（16 / 17 / 42）・文字 `kChar…`（20 / 21）
  - 文字列 `kString…`（18 / 19 / 45）・`kCharDynarray…`（22 / 23 / 46）
  - 角度 `kAngleArgType`（7）・距離 `kDistanceArgType`（8）（どちらも入力と戻り値だけ）
  - 点 `kPointArgType`（9）・`kGlobalPoint…`（10 / 11 / 47）・`kPointRec…`（30 / 31）・
    3 次元の点 `k3DPoint…`（12 / 13）・`kPoint3DRec…`（32 / 33）・ベクトル `kVector…`（14 / 15 / 48）
  - 色 `kColorArgType` / `kColorVarArgType`（27 / 28。`intValue`）・`kRGBColorRec…`（34 / 35。`colorVar`）
  - ハンドル `kHandle…`（25 / 26 / 44）——同じ番地が往復する
- **単位・座標系の変換は無い。** ユーザー原点を (1000, 2000) にずらしても、角度・距離・すべての点の型で
  届いた値は同じだった。**`kPointArgType` と `kGlobalPointArgType` の違いも SDK 同士では出ない。**
  だから「角度は度か弧度か・距離は mm か」は**呼ぶ側と呼ばれる側の約束で決まる**。cli が
  「JSON では内部値」と決めるなら、提供者もその値（長さは内部単位の mm＝`WorldCoord`、角度は
  SDK の多くの API と同じ度）で受けると決めて記述に書けばよい【推定: SDK の慣習】。
  VectorScript から呼ばれたときの換算は測っていない。
- **文字列は長さで切れない。** 255・256・4096・65536・1 MiB の ASCII と、日本語・半角カナ・
  絵文字（ZWJ 連結を含む）が、`kString…` でも `kCharDynarray…` でも入力・出力・入出力・戻り値の
  全部でバイト単位で一致した。**SDK 同士なら `kStringArgType` でも 255 文字の制限は無い**
  （255 を超えたら `kCharDynarray` を使え、という注記は VectorScript / Python 側の事情
  【ソース根拠】）。1 MiB の往復は 1 回 4〜7 ms。UTF-8 は `TXString(const char*)` で渡し、
  `operator const char*` で読み戻せば崩れない（2026 は 1 MiB の往復が 1 回 5〜8 ms、Windows の 2025 は
  8〜12 ms）。
- **【罠】出力（VAR）の欄は VW も VWFC も初期化しない。** `VWPluginLibraryArgTable` のコンストラクタが
  埋めるのは `argType` だけなので、呼ぶ側が値を入れなかった出力欄には**呼ぶ側のスタックの残り**が
  呼ばれた側へ届く。呼ぶ側は出力欄も 0 で埋めてから渡し、呼ばれた側は出力欄を読まない。
- **setter の無い型は、`argType` と共用体を直に書く**（`kColorArgType` / `kRGBColorRec…` /
  `kPointRec…` / `kPoint3DRec…` / `kChar…` の入力、`kString…` の VAR など）。表は
  `PluginLibraryArgTable* raw = table;` で取り出せる。点は `raw->args[0].ptValue.x = …` と成分ごとに
  書く（`_WorldPt` は波括弧で代入できない）。`kColorVarArgType` の中身は SDK の中で記述が割れている
  （列挙のコメントは `intValue`、共用体のコメントは `colorVar`、`.p` には `VAR red, green, blue : LONGINT`
  と書き出される）ので、**使うなら提供者と約束する**。`kRGBColorRec…` / `kPointRec…` /
  `kPoint3DRec…` は `.p` に `?` と書き出される（VS 向けの署名が作られない）。
- **呼ばれた側は `argType` を見てから読む。** VWFC の getter はリリースビルドでは型を確かめず
  （`VWFC_ASSERT` が空）、**落ちずに黙って違う値を返す**——`GetArgLong` に実数を渡すと `0`、
  `GetArgReal` に長整数を渡すと**前の値の残りと混ざった実数**、`GetArgString` に長整数を渡すと
  `""`。ハンドルやポインタを違う型で読めば落ちうる【推定】。

### 名前と scope の決め方（#335・#338・#339。VW 2025・2026 / macOS、VW 2025 / Windows）

- **名前の照合は大文字と小文字を区別しない**（`vwsdkprobes_echo` でも `VwSdkProbes_Echo` が呼ばれた）。
  前方一致はしない。SDK から呼ぶだけなら、ドット・空白・ハイフン・日本語、長さ 300 文字の名前も
  登録でき、呼べた。
- **【危険】VS から見える scope（Universal / VSOnly）の名前は、Python の `vs` モジュールにそのまま
  属性として生える**（`vs.<名前> = vsLibFunc` という行が組み立てられる）。だから:
  - **名前が Python の識別子として正しくないと、Python のスクリプトが全部壊れる。** 空白・ハイフンは
    `SyntaxError`、ドットは `AttributeError` になり、Python のスクリプトを走らせるたびに
    **閉じるまで Vectorworks を止めるスクリプトエラーのダイアログ**が出て、**プラグインの
    ライブラリルーチンが `vs` から見えなくなる**（他人のプラグインのものも）。
    日本語の名前は通った（Python 3 の識別子として正しい）。
  - **内蔵の VectorScript 関数と同じ名前（例 `Concat`）を登録すると、Python の `vs.Concat` が
    自分のルーチンに置き換わる**（`vs.Concat('a', 'b')` が自分の結果を返した）。起動時の警告は無い。
  - だから提供者の名前は **`<提供者の接頭辞>_<名前>` の形で、英数字とアンダースコアだけ**にする
    （ドット区切りの `<提供者>.<名前>` は cli の書式に留め、ルーチン名には使わない）。
- **同じ名前が 2 つ登録されたら、先に登録された方が呼ばれる。** 起動時の警告もエラーも無く、
  `VWPluginLibraryRoutines.p` には両方が書き出される。登録の順は**モジュールのファイル名の順**
  （mac はバンドル、Windows は `.vlb`）で、アプリの `Plug-ins` と利用者の `Plug-ins` が混ざって並ぶ
  （`00Twin.vwlibrary` / `00Twin.vlb` に改名すると内蔵の `3DS Library` より前に来た）。**入れたフォルダの
  名前では変わらない**（`00-twin/` に入れても `zz-shell/` に入れても、ファイル名の順のまま）。同じモジュールの表の中で重なれば、表で先の行。
  内蔵のライブラリルーチンと同じ名前（`CC_GetSignalData`）は、内蔵の側が先に並んでいたので内蔵が答えた。
- **同じプラグイン（同じ UUID）を 2 か所に置くと、後のものは黙って無視される**（登録されず、警告も無い）。
- 起動時に利用者の `Plug-ins` 直下へ書き出される `VWPluginLibraryRoutines.p` / `.h` には、**scope に
  関わらず全部のルーチンが載る**（SDKOnly・NemetschekOnly も）。起動のたびに書き直される。
  VS / Python 側の `VerifyLibraryRoutine` は存在を見るだけで（大文字と小文字を区別しない）、scope 0・1 で
  `True`、2・255 で `False`、内蔵の VS 関数の名前（`Concat`・`Layer`）は `False`。

### 登録されたシグネチャを呼ぶ前に読む（#335・#338・#339。VW 2025・2026 / macOS、VW 2025 / Windows）

- **読める。** 2 つの道がある:
  1. **名前で探す**: `GS_VWGetContainerInterfacesCount(GROUPID_ExtensionVSFunctions)` で拡張機能を
     数え、`GS_VWGetContainerInterface(GROUPID_ExtensionVSFunctions, i)` の IID を
     `GS_VWQueryInterface` で引いて `IExtensionVSFunctions*` に `static_cast` し、`GetFunctionName(f)` を
     突き合わせる。内蔵を含め 61 個（2025）/ 63 個（2026）/ 62 個（Windows の 2025）・約 1000 関数を全部引けた。**同じ名前が複数あれば、並びで先の
     ものが呼ばれる側**（上記）。
  2. **提供者の拡張機能の UUID を知っていれば** `GS_VWQueryInterface(<UUID>)` で直に引ける。

  見つけた関数の `GetFunctionScope` / `GetFunctionHasReturnValue` / `GetFunctionParamsCount` /
  `GetFunctionParamName` / `GetFunctionParamType` が登録した表のとおり返る（**戻り値の型は最後の
  引数の欄**。上記【罠】）。`GS_VWGetInterfaceModulePath(<IID>)` でモジュールのパスも分かる。
- **`IExtendedProps::GetExtensionByName` は使えない**——`IExtensionVSFunctions` のユニバーサル名を
  渡すと `nullptr`（メニュー拡張の名前なら返る）。
- **`GS_VWQueryInterface` は引くたびに新しい実体を作り、`Release()` で壊す。** 提供者が呼ばれるときの
  実体ではない（登録の表は同じものを指すので、読める内容は同じ）。**読んだら必ず `Release()`** する。
  拡張機能のコンストラクタに副作用を置いている提供者がいると、引くたびにそれが走る。

## 2. メニューコマンドを内部名で起動する——`ISDK::DoMenuName`

- **【訂正】ある。** 長らく 3 か所で「メニューコマンドを名前で起動する汎用 API は無い」と書いて
  いたが誤り（[Undo](Undo.md)「打ち切った調査: プラグインから `DoMenuTextByName` 相当を呼ぶ」・
  [VectorScript → SDK の対応](VectorScript%20to%20SDK%20Mapping.md)・[文書](Documents.md)）。
- `ISDK.h:1722` の `DoMenuName(const TXString& name, short chunkIndex)`。**`DoMenuTextByName(subMenu, index)` の
  SDK 版**で、指すのは**表示名ではなく内部名**（内蔵は MITM リソース名、プラグインはファイル名）
  （`vs.py` の `DoMenuTextByName` の注記も同じことを言う）——ローカライズ版でもそのまま動く。chunk でなければ `chunkIndex` は 0。再帰的に呼んでよい
  （doc コメント。【ソース根拠】。[引用](../Metrics/Plug-in%20Interop.md#2-メニューコマンドを内部名で起動するisdkdomenuname)）。
- **引数と結果は渡せない**（戻りは `short` 1 つ）。往復させたいなら経路 1。**ダイアログを抑える
  引数も無い**ので、ダイアログを出すコマンドはダイアログを出す【ヘッダ根拠】。
  「とにかくあのコマンドを走らせる」専用。

### 実測: 名前で引けて、コマンドが実際に走る

（macOS。[手順と表](../Metrics/Plug-in%20Interop.md#実測-名前で引いてコマンドを走らせた)）

- **居ないコマンドは `-3`、実在する `"Undo"` は `0`**——落ちず、戻り値で失敗を知れる。
- **本当にコマンドを実行する。** スクリプトエンジンで取り消しスタックに 1 つ積んでから
  `DoMenuName("Undo", 0)` を呼ぶと、積んだレイヤが消えた（空の図面では何も起きないので、確かめる
  なら積んでから）。
- **取り消しの実行は、開いていた undo イベントを終わらせる**（`yes` → `no`）。取り消しを起こす
  コマンドを呼ぶなら、**自分の undo イベントを開いたままにしない**——`EndUndoEvent` を RAII で
  呼ぶ作りは「もう無いイベントを閉じにいく」ことになる（[Undo](Undo.md)）。

### なぜ「無い」と確定してしまったか（取りこぼしの教訓）

- #27 の語の総当たりに `DoMenuName` が入っていなかった（[試した語](../Metrics/Plug-in%20Interop.md#無いと記録した経緯27)）。
- **教訓: 語の総当たりで「無い」と確定させない。** [`SDK Index/`](../SDK%20Index/README.md) で
  **「`Menu` を含む `ISDK` の宣言」を機械的に並べて目で見る**。「無い」と書く前にこれをやる。

## 3. スクリプトエンジン経由

`IVectorScriptEngine` / `IPythonScriptEngine` の `ExecuteScript` でスクリプトを走らせ、その中から
相手を呼ぶ経路。**取得の IID・落ちる組み合わせ・エラーの拾い方は [Undo](Undo.md)「間接経路:
スクリプトエンジン経由で `DoMenuTextByName` 相当を呼ぶ」で実機確認済み**（要点:
**Python から `vs.*` を使うなら `ExecuteScript` は落ちる**ので `ScriptContext_Begin` →
`ScriptContext_Run`・`VCOMError = 0` は成功を意味せず失敗は `IPythonLogger` でしか知れない・
取り消しの実行は開いている undo イベントを終わらせる）。

- **`CallUserFunction` / `CallUserProcedure` は経路 1 と同じ引数テーブルを使う**が、`functionRef` は
  **スクリプトから渡された関数参照**（`GetArgFunctionRef()`）で、プラグインから作れない【ヘッダ根拠】
  ——呼び返し用の口であって、名前で引く口ではない（[宣言](../Metrics/Plug-in%20Interop.md#3-スクリプトエンジン経由)）。
- **scope が `kVLIBScopeVSOnly` の相手に届く唯一の道がこの経路**。代償は引数をスクリプトの文字列
  として組むことと、エラーの拾いにくさ。

## 4. 勧めない経路: C の ABI（`dlsym` / `GetProcAddress`）

**技術的には可能だが設計として選ばない**（実機で試していない——試す値打ちが無いと判断した。
[記録](../Metrics/Plug-in%20Interop.md#4-c-の-abidlsym--getprocaddressの経路)）。

- 相手の殻が公開しているのは `plugin_module_main` と `plugin_module_ver` だけで、それ以外は
  マングリング済み——**相手のコンパイラ・標準ライブラリ・ビルド設定に縛られ、版が上がると静かに
  壊れる**（名前解決は実行時なので、コンパイルもリンクも通る）。`CallPluginLibrary` は VW が名前で
  仲介するので、相手の実装が変わっても署名が同じなら壊れない——**壊れ方が「戻り値 `false`」に
  収まる**のが決定的な違い（居ない相手でも落ちないことは実測した）。
- 自分の殻と本体の間の C の ABI は別の話（同じ zip で配り、`VW_PAYLOAD_ABI_VERSION` で検出できる。
  [プラグインモジュール](Plug-in%20Modules.md)）。他人のプラグインとは版を揃えられない。mac で
  `dlopen` 自体はできる（アドホック署名で足りる）——**できても得が無い**。

## 打ち切った調査: `ISDK::DoProgramAction`

- **使わない。** `DoProgramAction(short actionSelector, void* actionEnv)`（`ISDK.h:1723`）の doc は
  1 行だけ、選択子は `doSelector0`〜`doSelector9` という**名前だけの列挙**【ソース根拠】。用例も
  無く、`void*` を受けるので当てずっぽうで呼ぶと落ちうる。**手掛かりが無いので調査の対象に
  しない**（[宣言](../Metrics/Plug-in%20Interop.md#打ち切った調査-isdkdoprogramaction)）。

## 打ち切った調査: `ISDK::ExternalNameToID` と XCALL

- **事前確認にも、呼び出しにも使えない。** **ID を受け取って外部を呼ぶ関数（XCALL）は ISDK にも
  VWFC にも無い**【ソース根拠】。**在る名前でも `-1` が返り**（実機・macOS）、在る / 無いを区別
  できない（[実測](../Metrics/Plug-in%20Interop.md#打ち切った調査-isdkexternalnametoid-と-xcall)）。

## 相手が居ないとき・読み込み順・呼べる時機

### 事前確認は要らない——戻り値で足りる

- **`CallPluginLibrary` は居ない相手に `false` を返す**ので、呼んでみて `false` なら相手が居ない
  （か失敗した）。`DoMenuName` も居ないコマンドで `-3`。
- 事前に確かめる道具はどれも使えない: **`HasPlugin`** は VectorScript にしか無く【ヘッダ根拠】、
  しかも「いまのワークスペースに在るか」を見るだけ【ソース根拠】——ワークスペースに並べていない
  コマンドを持つプラグインは、入っていても `false` になる。**`ExternalNameToID`** は在る
  名前でも `-1`（[詳細](../Metrics/Plug-in%20Interop.md#相手が居ないときの戻り値と-hasplugin-の宣言)）。

### 読み込み順は気にしなくてよい

- コンパイル済みプラグインは起動時に全部読み込まれ登録も終わるので、起動後に呼ぶなら順は
  関係ない【推定】。実測でも、**呼ぶ側（本体）が呼ばれる側（殻）より後から `dlopen` された**順で引けた。

### 呼べる時機: OS タイマーの刻みの中からも呼べる

- **呼べる（実機確認済み。macOS）。** `CFRunLoopTimer` の刻みの中から `CallPluginLibrary` が
  `true` と結果を返した（[実測](../Metrics/Plug-in%20Interop.md#呼べる時機-os-タイマーの刻みの中から呼んだ実測)）。
  **メニューコマンドの中でなくても呼べる**——[周期実行と通知](Timers%20and%20Notifications.md) で
  確かめた「OS のタイマーから `gSDK` を読める・書ける」の延長線上。**外部からの要求を OS タイマーで
  受けて、ほかのプラグインの機能を呼ぶ**形（CLI ブリッジ）が成り立つ。
- undo の記録は経路ではなく**呼ばれた側が何をするか**で決まる。刻みが VW の undo イベント中に
  当たったときは [周期実行と通知](Timers%20and%20Notifications.md)「VW が undo イベントを開いたまま
  回している最中」（**読むのは安全・書くと混ざる**）。

## まだ実機で確かめていないこと

**issue #217 が確かめると決めた項目は、すべて埋まった。** 残っているのは**最初から
範囲外**と決めていたものだけである（必要になった調査で測る）。

| 確かめること | いまの水準 | なぜ範囲外か |
| --- | --- | --- |
| `IFC_QueryInterface` が VW 2026 に在るのか | 戻り値 `false` のみ。「無い」とは言えない | issue が聞いていない。参考として測っただけ |
| 2 次元配列の引数（ハンドルは #335 で往復を確かめた。VW 2025） | 【ヘッダ根拠】 | issue が聞いていない。使うときに測る |
| Windows での挙動（#217 の項目） | 未測定（ビルドは通る） | [プラグインモジュール](Plug-in%20Modules.md)の Windows 未測定と同じ |
| #335 / #338 / #339 の項目を **Windows の VW 2026** で | 未測定（mac の 2025・2026 と Windows の 2025 は同じ結果） | 手元の Windows で使える VW が 2025 だけだった（#339） |

## 参考

- [プラグインモジュール](Plug-in%20Modules.md) — 読み込みの時機、殻と本体、C の ABI
- [Undo](Undo.md) — スクリプトエンジン経由の実測（取得の IID・落ちる組み合わせ）
- [周期実行と通知](Timers%20and%20Notifications.md) — OS タイマーから `gSDK` を呼ぶ
- [VectorScript → SDK の対応](VectorScript%20to%20SDK%20Mapping.md)
