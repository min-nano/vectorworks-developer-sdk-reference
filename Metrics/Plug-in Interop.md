# プラグイン間の呼び出し（ほかのプラグインの機能を名前で呼ぶ） — 計測記録

結論は [Findings「Plug-in Interop」](../Findings/Plug-in%20Interop.md)。ここには実測の表・
宣言とソースの引用・登録のコード・#233 の書き出しのずれと訂正の経緯・`DoMenuName` の
確かめ方・打ち切った経路の実測を元の文言のまま置く。

> ここには計測の手順と結果だけを置く。結論・解釈は Findings にある。

[issue #217](https://github.com/min-nano/vectorworks-developer-sdk-reference/issues/217)・
[issue #233](https://github.com/min-nano/vectorworks-developer-sdk-reference/issues/233)・
[issue #335](https://github.com/min-nano/vectorworks-developer-sdk-reference/issues/335)・
[issue #338](https://github.com/min-nano/vectorworks-developer-sdk-reference/issues/338) の調査。

## 測った環境

- **#217**: macOS / VW 2026 / Apple Silicon。実機確認プラグイン（VwSdkProbes）の、呼ぶ側を
  入れ替わる本体（`.vwpayload`）・呼ばれる側を殻（`.vwlibrary`）に置いた（プローブ全体で 0.19 秒）。
- **#233**: VW 2026。mac / Windows（[PR #237](https://github.com/min-nano/vectorworks-developer-sdk-reference/pull/237)）。
- **#335**: **macOS / VW 2025**（30.8.0 (841679)）/ Apple Silicon / 2026-12-02。この Mac には VW 2025
  しか無いので、"Probe plug-in" を `vw_year=2025` で dispatch した成果物を手で入れた（CI は Xcode 16.2・
  2025 の SDK。arm64 ランナーが容量不足で取れず、Intel ランナーでクロスコンパイルした回がある）。
  呼ぶ側はプローブ（本体）、呼ばれる側は殻（調査の間だけ型ごとのルーチンを足した）と、2 つ目の
  モジュール VwSdkProbesTwin（同じ名前のルーチンを登録する）。プローブは MCP ブリッジの
  `vw_run_probe` で走らせた——**殻の `CFRunLoopTimer` の刻みの中から**の呼び出しである。
  殻を 6 回作り直して 6 周した（下記「#335 の周回」）。
- **#338**: **macOS / VW 2026**（31.6.0 (872399)。2026 Update 6）/ Apple Silicon / macOS 26.6.2 /
  2026-12-03。#335 の最後の状態の道具（殻・twin・プローブ）を戻し、**手元でビルドした**（2026 の mac 版
  SDK・Command Line Tools の Apple clang・CMake 4.5.1・プリセット `vw2026`（`RelWithDebInfo`）に
  `VW_BUILD_TWIN=ON`）。殻と本体・twin にアドホック署名をかけて利用者の Plug-ins へ手で置き、
  起動時の「開発元不明のプラグイン」のダイアログで有効にした（[プラグインモジュール](../Findings/Plug-in%20Modules.md)の
  #258 の記録と同じ振る舞い）。呼び出しは #335 と同じく殻の刻みの中から。4 周した（下記
  「#338: VW 2026 / macOS で測り直した」）。

## 1. `ISDK::CallPluginLibrary` — プラグインライブラリルーチンを名前で呼ぶ

```cpp
// Include/Interfaces/VectorWorks/ISDK.h:1712
virtual Boolean CallPluginLibrary(const TXString& routineName,
                                  PluginLibraryArgTable* argumentTable,
                                  Sint32 status) = 0;
// 旧: APIBase.Legacy.Defs.h:6564 / GS_CallPluginLibrary（kcbCallPluginLibrary = 667）
//   /* Call an SDK Plug-in Library Routine. */   ← doc コメントはこの 1 行だけ
```

### 実測: 別々のモジュールの間で名前だけで呼んだ

呼ぶ側を**入れ替わる本体モジュール**（`.vwpayload`）に、呼ばれる側を
**殻**（`.vwlibrary`）に置いて測った。**2 つは別々の dylib で、互いのシンボルを一切
知らない**（macOS / VW 2026 / Apple Silicon。プローブ全体で 0.19 秒）。

| 呼んだもの | 戻り値 | 結果欄（`functionResult`） | 出力引数 |
| --- | --- | --- | --- |
| `VwSdkProbes_NoSuchRoutine_217`（**居ない相手**） | **`false`** | `argType=0`（`kNullArgType`。**何も書かれない**） | — |
| `VwSdkProbes_Echo("i217")` | `true` | `argType=18`（`kStringArgType`）= `"echo:i217"` | — |
| `VwSdkProbes_Sum(40, 2)` | `true` | `argType=3`（`kLongArgType`）= `42` | — |
| `VwSdkProbes_Out("i217", VAR, VAR)` | `true` | `argType=16`（`kBooleanArgType`）= `true` | `args[1]`: `argType=19`（`kStringVarArgType`）= `"out:i217"` / `args[2]`: `argType=4`（`kLongVarArgType`）= `4` |

実装例（このリポジトリ）: 呼ばれる側が
[`plugin/src/ProbeLibrary.h`](../plugin/src/ProbeLibrary.h) /
[`plugin/src/ProbeLibrary.cpp`](../plugin/src/ProbeLibrary.cpp)（登録は
[`plugin/src/ModuleMain.cpp`](../plugin/src/ModuleMain.cpp)）。

### 提供側の `scope` の定義（`MiniCadCallBacks.h`）

`Kernel/API/MiniCadCallBacks.h:1224-1227` の定義:

| 定数 | 値 | 誰が呼べるか |
| --- | --- | --- |
| `kVLIBScopeUniversal` | 0 | **VS・SDK・VW のどこからでも**（上の実測はこれで登録した） |
| `kVLIBScopeVSOnly` | 1 | **VectorScript だけ。SDK からは呼べない** |
| `kVLIBScopeSDKOnly` | 2 | SDK プラグインだけ |
| `kVLIBScopeNemetschekOnly` | 255 | VW 本体だけ（VS も SDK も不可） |

`kVLIBScopeVSOnly` の相手は実機で試していない。

### 引数テーブル（最大 11 本＋結果 1 つ）

```cpp
// Include/Kernel/API/MiniCadCallBacks.h:1217
const short kMaxPluginLibraryArgs = 11;
struct PluginLibraryArgTable {
    PluginLibraryArg args[kMaxPluginLibraryArgs];
    PluginLibraryArg functionResult;      // 結果はここ 1 つ
};

struct PluginLibraryArg {
    EPluginLibraryArgType argType;        // この引数の型
    union {
        double_gs realValue;  Boolean  boolValue;  UCChar   charValue;
        short     intValue;   Sint32   longValue;  GSHandle handleValue;
        _WorldPt  ptValue;    _WorldPt3 pt3Value;  _WorldPt3 vecValue;
        unsigned char styleValue;  void* voidData;  void* ptrValue;
        struct { Sint32 redValue, greenValue, blueValue; } colorVar;
        struct { EPluginLibraryArgType valueType; Sint32 cntRows, cntCols;
                 void* buffer; size_t bufferSize; } arrayVar;
    };
    TXString strValue;                    // 文字列は union の外
};
```

型（`EPluginLibraryArgType`。`MiniCadCallBacks.h:1121` 以降）には
**整数・長整数・実数・角度・距離・点・グローバル点・3D 点・ベクトル・真偽・文字列・
文字・文字の動的配列・ハンドル・色・スタイル・`void*`・関数参照・手続き参照・ポインタ・
2 次元の動的配列**が並び、多くに `…VarArgType`（出力）と `…InOutArgType`（入出力）がある。
実機で通したのは文字列・長整数・真偽と、その VAR 版。

ハンドルは `kHandleArgType` = 25 / `kHandleVarArgType` = 26。SDK の実装コメントは
「`kCharDynarray*` の欄に `SetArgString` を使うと Python 側で落ちる。
`SetArgDynArrayChar` を使え」と書いている（`VWPluginLibraryArgTable.cpp:298-310`）。

### 引数テーブルを自分で宣言したときの実測

`PluginLibraryArg::argType` はコンストラクタで初期化されない。

SDK に同梱されている唯一の用例 `Include/Interfaces/VectorWorks/Extension/IIFCSupport.h` は、
IFC プラグインからインターフェースを引くのに次のように書いている:

```cpp
PluginLibraryArgTable callTable;                       // ← 初期化していない
callTable.args[0].argType  = kVoidPtr;
callTable.args[0].voidData = (void*) gCBP;
callTable.args[1].argType  = kVoidPtr;
callTable.args[1].voidData = (void*) & iid;
if ( ::GS_CallPluginLibrary( gCBP, TXString("IFC_QueryInterface"),
                             (PluginLibraryArgTable*) & callTable, 0 ) ) {
    fPtr = (T*) callTable.functionResult.voidData;
}
```

`VWFC::PluginSupport::VWPluginLibraryArgTable` の既定コンストラクタは 11 本＋結果を
`kNullArgType` で埋め、`operator PluginLibraryArgTable*()` でそのまま `CallPluginLibrary` へ
渡せる（`VWPluginLibraryArgTable.cpp:17`）。上の実測はこれで組んだ。

**参考: `IFC_QueryInterface` はこのビルドでは引けなかった**（戻り値 `false` /
結果欄 `kNullArgType`）。あのコードは `#ifdef _VWFC_FOR_VW125x` の中で、SDK の中で
`_VWFC_FOR_VW125x` を定義している場所は無かった。渡した IID が何にも一致しないときも戻り値は
`false` なので、この走行では両者を区別していない（issue #217 の範囲外）。

### setter ごとに立った `argType`（ソースと実測）

| したいこと | 書き方 | 立つ `argType` |
| --- | --- | --- |
| 数値を渡す | `table.GetArgument(0).SetArgLong(42)` | `kLongArgType` |
| 文字列を渡す | `table.GetArgument(0).SetArgString("x")` | `kStringArgType` |
| **VAR の数値**を用意する | `table.GetArgument(1).GetArgLongVar() = 0` | `kLongVarArgType`（`kNullArgType` のときだけ立つ） |
| **VAR の文字列**を用意する | **setter が無い。** 生の `argType` を自分で立てる | `raw->args[1].argType = kStringVarArgType;` |

`SetArgString` は「既に `kStringVarArgType` / `kStringInOutArgType` でなければ
`kStringArgType` にする」作り（`VWPluginLibraryArgTable.cpp:311`）。先に型を立ててから書いて、
実際に `"out:i217"` が返ってきた（上の実測の 4 行目）。

第 3 引数 `status` の用途は SDK のどこにも書かれていなかった（doc コメントは 1 行だけ、
`MockSDK.h` の実装も素通し）。SDK 自身の用例はどれも `0` を渡しており、上の実測も全部 `0`。

### 呼ばれる側を C++ で提供した構成

登録するのは **`IExtensionVSFunctions`**（グループ `GROUPID_ExtensionVSFunctions`。
`Interfaces/VectorWorks/Extension/IExtensionVSFunctions.h`）で、呼び出しの受け口は
**`IVSFunctionsEventSink`**（`IID_VSFunctionsEventSink`。`IExtension.h:187`）。
VWFC の足場は 3 つ:

| 要るもの | VWFC |
| --- | --- |
| 拡張機能そのもの | `VWExtensionVSFunctions(cbp, const SFunctionDef* arrFunctions)` |
| 受け口 | `VWVSFunctions_EventSink`（`AddRoutine(routine, isLocalMemory)`） |
| 実装の受け皿 | `VWPluginLibraryRoutine::DispatchRoutine(selector, argTable)` |
| 登録マクロ | `DEFINE_VWVSFunctionsExtension` / `IMPLEMENT_VWVSFunctionsExtension` |

関数の表は `SFunctionDef`。`GetFunctionsCount()` は `fName` が nullptr になるまで数える
（`VWExtensionVSFunctions.cpp:102`）。

```cpp
struct SFunctionDef {
    const char*       fName;            // ← CallPluginLibrary / vs.* から指す名前
    const char*       fCategory;
    const char*       fDescription;
    Sint32            fVersion;
    Sint8             fScope;           // kVLIBScope…（上記の表）
    bool              fHasReturnValue;
    SFunctionParamDef fParams[11];      // { 名前, 型 }。こちらも nullptr 終端。
                                        // fHasReturnValue なら最後の欄が戻り値（下記「戻り値の型の伝え方」）
};
```

`VWVSFunctions_EventSink::Execute` は登録済みのルーチン全部に
`DispatchRoutine(action, argTable)` を回すだけで、名前への引き直しをしていない
（SDK の `ADD_LIB_FUNCTION_Ex` は `TArr[routineSelector].fName` を `strcmp` する）。

- `BEGIN_LIB_DISPATCH_MAP_Ex` が見ているのは `routineSelector < 0` だけで、上限を見ていない。
- `Initialize()` の既定 `_None` では VW が `.vwr` の VLIB リソースを探しにいく。
  `kExtensionVSFunctionsInitFlag_DontOpenResource` を返す形で、リソースを 1 行も足さずに
  実機の登録が通った（上の実測）。
- 登録は殻に置き、呼ぶ側は本体に置いて呼べた（上の実測）。

### 戻り値の型の伝え方と、書き出される署名の実測

**実測**（VW 2026。mac / Windows。[issue #233](https://github.com/min-nano/vectorworks-developer-sdk-reference/issues/233) /
[PR #237](https://github.com/min-nano/vectorworks-developer-sdk-reference/pull/237)）。

`IExtensionVSFunctions` が VW に渡すのは「戻り値があるか」（`GetFunctionHasReturnValue`）と
「引数の並び」（`GetFunctionParamsCount` / `Name` / `Type`）だけだった
（`IExtensionVSFunctions.h` / `VWExtensionVSFunctions.cpp:164-205`。SDK に使用例は無い）。
直した後の表:

```cpp
{kLibSumName, "VwSdkProbes", "2 つの整数の和を返す", 1, kVLIBScopeUniversal,
 /*fHasReturnValue*/ true,
 {{"a", kLongArgType}, {"b", kLongArgType}, {"result", kLongArgType}}},  // ← 最後が戻り値
```

- VW は起動時に Plug-ins 直下へ `VWPluginLibraryRoutines.h` / `.p`（と
  `WorksheetFunctionOptionsRegistry`）を書き出す。そこに載った定義:

  | 実際の署名 | 欄を足す前の書き出し（`.p`） | 足した後 |
  | --- | --- | --- |
  | `Echo(input: STRING): STRING` | `VwSdkProbes_Echo() : STRING` | `VwSdkProbes_Echo(input: STRING) : STRING` |
  | `Sum(a, b: LONGINT): LONGINT` | `VwSdkProbes_Sum(a: LONGINT) : LONGINT` | `VwSdkProbes_Sum(a: LONGINT; b: LONGINT) : LONGINT` |
  | `Out(input; VAR outText; VAR outCount): BOOLEAN` | `VwSdkProbes_Out(input: STRING; VAR outText: STRING) VAR : LONGINT` | `VwSdkProbes_Out(input: STRING; VAR outText: STRING; VAR outCount: LONGINT) : BOOLEAN` |

- `ISDK::CallPluginLibrary` での受け渡しは、欄を足す前の #217 の実測も、足した後の
  mac / Windows の実測も同じで、`Echo` → `"echo:i233"`・`Sum(40, 2)` → `42`・`Out` → `true` と
  VAR 引数の書き戻しが通った。結果は `GetResult()` の欄に入り、実装が読む `GetArgument(i)` の
  添字は変わらなかった。
- 書き出しは起動のたびに作り直された（Windows。殻を替えずに起動しても、ずれた 3 ファイルを
  置いたまま直した殻へ替えても、その起動で今の定義どおりに書き直された）。
- **【訂正の記録】** 以前はここに「ずれたまま `.vlb` を差し替えると起動画面で毎回落ちる
  （`0xe0000001`）・3 ファイルを退けると起動する」と書いていた。後の切り分け（issue #233）:
  - 当時落ちた殻（`b125451`）は、**3 ファイルが無くても**同じ `0xe0000001` で落ちた。
  - ずれた 3 ファイルを置いたまま、直して留めた殻（`fd379cf`）へ替えると起動した。
  - 原因は殻の時計が起動時の読み込み直しで古い番地を指したまま残ることだった
    （[プラグインモジュール](../Findings/Plug-in%20Modules.md)「【罠】Windows の VW は起動時に
    モジュールを一度降ろして読み込み直す」の「#233 の `0xe0000001` も同じもの」）。
- VectorScript から呼んだときにどうなるかは確かめていない。

## 2. メニューコマンドを内部名で起動する——`ISDK::DoMenuName`

**【訂正の記録】** このリポジトリは長らく 3 か所で「メニューコマンドを名前で起動する
汎用 API は ISDK / VWFC に無い」と書いていた（[Undo](../Findings/Undo.md)
「打ち切った調査: プラグインから `DoMenuTextByName` 相当を呼ぶ」・
[VectorScript → SDK の対応](../Findings/VectorScript%20to%20SDK%20Mapping.md)・
[文書](../Findings/Documents.md)）。#217 で次の宣言を見つけた。

```cpp
// Include/Interfaces/VectorWorks/ISDK.h:1722
virtual short DoMenuName(const TXString& name, short chunkIndex) = 0;
// 旧: APIBase.Legacy.Defs.h:6631 / GS_DoMenuName（kcbDoMenuName = 199）
```

doc コメント（`APIBase.Legacy.Defs.h:6632-6639`）:

> Executes the menu specified by name. Calls menu items by the name of the external
> menu file or the name of the internal MITM resource. Using the file and resource
> names allows externals to work on any localized version of MiniCad. If the name is
> a chunk, then the chunkIndex should be the number of the item in the chunk to
> execute. If the item is not a chunk then 0 must be passed in chunkIndex.
> DoMenuName can be called recursively.

`vs.py` の `DoMenuTextByName` の注記は「when calling VS plug-ins, you have to use the
filename」と書いている。

### 実測: 名前で引いてコマンドを走らせた

macOS / VW 2026。メニューコマンドの中（実機確認プラグインの本体）から呼んだ:

| 呼んだもの | 戻り値 |
| --- | --- |
| `DoMenuName("VwSdkProbes_NoSuchCommand_217", 0)`（**居ないコマンド**） | **`-3`** |
| `DoMenuName("Undo", 0)`（実在する内蔵コマンドの内部名） | **`0`** |

1 回目は新規の空図面で測ったので取り消すものが無く、`DoMenuName("Undo", 0)` が `0` を返しても
**何も起きなかった**——直前に undo イベントの外で作った locus も残り（[Undo](../Findings/Undo.md)
「undo イベントの外で作ったものは取り消しスタックに載らない」どおり）、
`IsCurrentlyBuildingAnUndoEvent()` も前後とも `no` のままだった。これでは「名前は引けるが
実行はされない」と区別できなかった。

そこで**取り消しスタックに確実に 1 つ積んでから**測り直した。積む役はスクリプト
エンジン——`ExecuteScript` で図形を作ると**スクリプトエンジンが undo イベントを開いて
積み、開いたまま返す**（同上で実測済み）:

| 手順 | 結果 |
| --- | --- |
| `ExecuteScript("Layer('i217-undo-target');")` | `VCOMError=0`・**レイヤができた** |
| 積んだ後の `IsCurrentlyBuildingAnUndoEvent()` | **`yes`**（スクリプトエンジンが開いたまま返した） |
| `DoMenuName("Undo", 0)` | **`0`** |
| 呼んだ後、そのレイヤは在るか | **無い（消えた）** |
| 呼んだ後の `IsCurrentlyBuildingAnUndoEvent()` | **`no`** |

積んだレイヤが消えた（所要 0.01 秒）。開いていた undo イベントは `yes` → `no` になった
——[Undo](../Findings/Undo.md) でスクリプト経由の `DoMenuTextByName('Undo', 0)` について測った
挙動と同じ。

### 「無い」と記録した経緯（#27）

[issue #27](https://github.com/min-nano/vectorworks-developer-sdk-reference/issues/27)
は「メニュー項目を実行する」に当たりそうな語を総当たりした——`ExecuteMenuItem` /
`SelectMenuItem` / `PerformMenuCommand` / `PostMenuCommand` / `SendMenuCommand` /
`CallMenuHandler` / `InvokeCommand` / `ExecuteCommand` / `DoMenuText` /
`DoMenuTextByName`。**そこに `DoMenuName` が無かった**。VectorScript 側の名前
（`DoMenuTextByName`）から「`Text` が落ちる」形を試していなかった。

## 3. スクリプトエンジン経由

スクリプトエンジン（`IVectorScriptEngine::ExecuteScript` / `IPythonScriptEngine::ExecuteScript`）の
実測は [Undo](../Findings/Undo.md)「間接経路: スクリプトエンジン経由で `DoMenuTextByName` 相当を呼ぶ」
にある。この調査ではヘッダだけを読んだ:

- `IVectorScriptEngine::CallUserFunction(void* functionRef, PluginLibraryArgTable*, size_t)`
  ／ `CallUserProcedure` は経路 1 と同じ引数テーブルを取る
  （`IVectorScriptEngine.h:37-38` / `IPythonScriptEngine.h:40-41`）。`functionRef` の出どころは
  `VWPluginLibraryArgument::GetArgFunctionRef()`（`kFunctionkArgType` = 37）。

## 4. C の ABI（`dlsym` / `GetProcAddress`）の経路

この経路は実機で試していない。関連する実測は
[プラグインモジュール](../Findings/Plug-in%20Modules.md) にある——mac で VW のプロセス内に
`dlopen` できること（アドホック署名で足りる）と、自分の殻と本体の間の
`VW_PAYLOAD_ABI_VERSION` による食い違いの検出。

## 打ち切った調査: `ISDK::DoProgramAction`

`virtual Sint32 DoProgramAction(short actionSelector, void* actionEnv)`
（`ISDK.h:1723`）の doc コメントは **"Does program action." の 1 行だけ**で、
選択子は `MiniCadCallBacks.h:423` の

```cpp
// Selectors for DoProgramAction
enum { doSelector0 = 0, doSelector1 = 1, ..., doSelector9 = 9 };
```

だった。どの番号が何をするのか、`actionEnv` にどの型を渡すのかは SDK のどこにも書かれて
おらず、同梱の実装ソースにも用例が無かった。issue #217 の候補として挙がっていたが、実機では
呼んでいない。

## 打ち切った調査: `ISDK::ExternalNameToID` と XCALL

`ExternalNameToID` の doc コメント（`APIBase.Legacy.Defs.h:6664`）:

> This returns the ID of an external library file, allowing it to be called by the
> **XCALL interface** which takes an ID. It is faster than calling an external by
> file name.

`XCALL` を SDK 全体で検索して出てきたのは、SDK 自身の内部マクロのコメント行 2 つだけ
（`Source/VWSDK/Kernel/API/APIBase.Legacy.Defs.cpp:25` の `// #define XCALL(fn) …`
——コールバック表を引くための、この doc とは無関係な同名マクロ）。ID を受け取って外部を
呼ぶ関数は ISDK にも VWFC にも見つからなかった。

実機（macOS / VW 2026）:

| 呼んだもの | 戻り値 |
| --- | --- |
| `ExternalNameToID("VwSdkProbes")`（**実際に読み込まれているプラグイン**） | **`-1`** |
| `ExternalNameToID("NoSuchExternal217")` | **`-1`** |

## 相手が居ないとき・読み込み順・呼べる時機

### 相手が居ないときの戻り値と `HasPlugin` の宣言

- 居ない相手への `CallPluginLibrary` は `false`、居ないコマンドへの `DoMenuName` は `-3`
  （上の実測）。
- **`HasPlugin`** は `Include/vs.py:21432` にあり、ISDK に相当する宣言は無かった。説明は
  > Returns whether tool item or menu command is **in current workspace**.
- `ExternalNameToID` は在る名前でも `-1`（上記）。

### 読み込み順の実測

上の実測では、**呼ぶ側（本体モジュール）は呼ばれる側（殻）より後から `dlopen` された**
——その順でも名前で引けた。

### 呼べる時機: OS タイマーの刻みの中から呼んだ実測

`CFRunLoopTimer` を `kCFRunLoopCommonModes` に仕掛け、その刻みの中から
`CallPluginLibrary("VwSdkProbes_Echo", …)` を呼んだところ、**戻り値 `true`・結果欄に
`"echo:from-timer"`** が返った（macOS / VW 2026）。

## #335: 型ごとの受け渡し・名前の重複・登録されたシグネチャ（VW 2025 / macOS）

### 道具立て

- **呼ばれる側（殻）**: `VwSdkProbes_T_<型>` を型ごとに登録した（`(in: T; VAR out: TVar; VAR io: TInOut): T`。
  `InOut` の無い型は `in` / `out` だけ）。実装は全部同じで、**VWFC の getter を使わず生の
  `PluginLibraryArgTable` を `argType` で読み分け**、届いた型と値を記録してから次のとおり書き戻す
  （記録は `VwSdkProbes_Trace(): DYNARRAY OF CHAR` で読み出す）。

  | 族 | 出力 `out` = f(入力) | 入出力 `io` = g(自分) | 戻り値 |
  | --- | --- | --- | --- |
  | 整数・長整数・色番号（`intValue` / `longValue`） | +1 | +10 | 入力を共用体ごと写す（型も入力の `argType`） |
  | 実数・角度・距離（`realValue`） | ×2 | +0.5 | 同上 |
  | 真偽 | 否定 | 否定 | 同上 |
  | 文字（`charValue`） | +1 | +1 | 同上 |
  | 文字列（`strValue`） | `"out:"` を前に | `"!"` を後ろに | 同上 |
  | 2 次元の点（`ptValue`） | (x+1, y+2) | (x×2, y×2) | 同上 |
  | 3 次元の点・ベクトル | (x+1, y+2, z+3) | ×2 | 同上 |
  | RGB（`colorVar`） | 各成分 +1 | — | 同上 |
  | ハンドル | 同じ値 | 同じ値 | 同上 |

- **呼ぶ側（プローブ）**: `VWPluginLibraryArgTable` を作り、**setter を使わず `argType` と共用体を
  直に詰めて**呼んだ（setter の無い型を同じ書き方で揃えるため）。呼んだ後の各欄・結果欄と、
  呼ばれた側の記録を並べてログに出した。
- **2 つ目のモジュール（twin）**: `VwSdkProbes_Who` と `VwSdkProbesTwin_Hello` だけを登録する
  小さな `.vwlibrary`（別の UUID・別のユニバーサル名）。どちらも自分のファイルのパスを返す。
  殻の `VwSdkProbes_Who` は `"shell:<パス>"` を返す。

### #335 の周回

| 周 | 殻の登録 | 置き方 | 見たもの |
| --- | --- | --- | --- |
| 1 | 調査用のルーチンをすべて `kVLIBScopeSDKOnly`（2） | 殻は Plug-ins 直下、twin は `zz-twin/` | **SDKOnly のルーチンが 1 つも呼べなかった**（下記） |
| 2 | 調査用を `kVLIBScopeUniversal`（0）に替え、scope 0 / 1 / 2 / 255 を 1 本ずつ | 同上 | 型の往復・名前・署名。**Python のスクリプトエラーが出た**（下記） |
| 3 | 2 に `status` の試しと実体の解放の数え上げを足す | 殻は直下、twin を `00-twin/` と `zz-twin/` の 2 か所 | 同じ twin を 2 か所 |
| 4 | 空白入りの名前を外す | 殻を `zz-shell/`、twin を直下 | Python のエラー（ハイフン）・順 |
| 5 | ハイフン入りの名前も外す | 殻は直下、twin を **`00Twin.vwlibrary` に改名**して直下 | Python のエラー（ドット）・順 |
| 6 | ドット入りの名前も外す（日本語の名前は残す） | 5 と同じ | Python の対照（エラー無し） |

各周とも、起動時に警告のダイアログは出ず、VW User Log にも重複などの記録は無かった。

### 型ごとの往復（2 周目。5 周目も同じ値）

呼ぶ側の表の番地と、呼ばれた側が見た表の番地は**毎回同じ**だった（例: 両方 `0x16f729978`）。

| 型（呼ぶ側が立てた `argType`） | 入れた値 | 呼ばれた側が見た値 | 呼んだ後の `out` | 呼んだ後の `io` | 戻り値 |
| --- | --- | --- | --- | --- | --- |
| `kIntegerArgType`(1) / Var(2) / InOut(40) | -32768 / -1 / 7 | 同じ | `t=2` -32767 | `t=40` 17 | `t=1` -32768 |
| `kLongArgType`(3) / 4 / 41 | 2147483646 / 未設定 / -1000 | 同じ（`out` は前の値 32769 が残っていた） | `t=4` 2147483647 | `t=41` -990 | `t=3` 2147483646 |
| `kRealArgType`(5) / 6 / 43 | 1.25 / 111 / 1.25 | 同じ | `t=6` 2.5 | `t=43` 1.75 | `t=5` 1.25（ビット一致） |
| `kBooleanArgType`(16) / 17 / 42 | 0・1 / — / 1・0 | 同じ | 否定 | 否定 | 入力 |
| 同上で `boolValue = 2` | 2 / — / 2 | **2 のまま届いた** | 0 | 0 | `t=16` 2 |
| `kAngleArgType`(7) | 30 | 30 | — | — | `t=7` 30 |
| `kDistanceArgType`(8) | 1000 | 1000 | — | — | `t=8` 1000 |
| `kPointArgType`(9) / `kGlobalPointVarArgType`(11) / `kGlobalPointInOutArgType`(47) | (100, 200) / — / (3, 4) | 同じ | `t=11` (101, 202) | `t=47` (6, 8) | `t=9` (100, 200) |
| `kGlobalPointArgType`(10) / 11 / 47 | 同上 | 同じ | (101, 202) | (6, 8) | `t=10` (100, 200) |
| `k3DPointArgType`(12) / 13 | (10, 20, 30) | 同じ | `t=13` (11, 22, 33) | — | `t=12` (10, 20, 30) |
| `kPointRecArgType`(30) / 31 | (100, 200) | 同じ | `t=31` (101, 202) | — | `t=30` |
| `kPoint3DRecArgType`(32) / 33 | (10, 20, 30) | 同じ | `t=33` (11, 22, 33) | — | `t=32` |
| `kVectorArgType`(14) / 15 / 48 | (0.6, 0.8, 0) / — / (1, 2, 3) | 同じ | `t=15` (1.6, 2.8, 3) | `t=48` (2, 4, 6) | `t=14` |
| `kColorArgType`(27) / `kColorVarArgType`(28) | `intValue` 5 | 5 | `t=28` `intValue` 6 | — | `t=27` 5 |
| `kRGBColorRecArgType`(34) / 35 | `colorVar` (65535, 32768, 0) | 同じ | `t=35` (65536, 32769, 1) | — | `t=34` |
| `kCharArgType`(20) / 21 | 0x3042（あ） | 同じ | `t=21` 0x3043 | — | `t=20` |
| `kHandleArgType`(25) / 26 / 44 | 作った軌跡のハンドル | 同じ番地 | `t=26` 同じ番地 | `t=44` 同じ番地 | `t=25` 同じ番地 |

- **実数の境界**（`kRealArgType`。入力・入出力に同じ値を入れた）: `0`・`-0`（`8000000000000000`）・
  `-3.5`・`1e308`・`DBL_MAX`・`5e-324`（`0000000000000001`）・`1e-300`・`inf`・`NaN`
  （`7ff8000000000000`）がすべて**ビット単位で同じ**に届き、戻り値もビット単位で同じだった。
  出力（×2）は `1e308`・`DBL_MAX` で `inf`、`-0` で `-0`、`5e-324` で `0`。入出力（+0.5）は
  `-0` で `0.5`。
- **ユーザー原点を (1000, 2000) にずらして**同じ呼び出しをしても（`SetUserOrigin` → `GetUserOrigin`
  で (1000, 2000) を確かめた）、角度・距離・すべての点の型で、届いた値・戻った値は原点が
  (0, 0) のときと同じだった。この図面の `unitsPerInch` は 25.4（mm）。
- **呼ぶ側が値を入れなかった出力欄**は、呼ばれた側に**呼ぶ側のスタックの残り**が届いていた
  （`VwSdkProbes_T_Point` の `out` に `(0, -0)`、`T_Long` の `out` に `32769`、`T_Color` の `out` に
  `intValue=-26214` など）。`VWPluginLibraryArgTable` のコンストラクタは `argType` だけを埋める。
- **`.p` に書き出された署名**（起動時）: `kColorVarArgType` は `VAR red, green, blue : LONGINT`、
  `kRGBColorRecArgType` / `kPointRecArgType` / `kPoint3DRecArgType` は `?`（`.h` では `UnknownType`）、
  `…InOut…` は `VAR`、点は `inX, inY: REAL`、`kCharDynarrayArgType` の入力は `.h` で `VSParamEntry*`。

### 文字列の長さ（2 周目）

`kStringArgType`(18) / `kStringVarArgType`(19) / `kStringInOutArgType`(45) と、
`kCharDynarrayArgType`(22) / 23 / 46 の両系統で同じ結果。入力は UTF-8 の `std::string` を
`TXString(const char*)` に渡し、読み戻しは `operator const char*`。比べたのは UTF-8 の FNV-1a。

| 入力 | UTF-8 バイト | `GetLength()`（UTF-16 単位） | 入力・戻り値 | `out`（`"out:"`+） | `io`（`"io:"`+入力+`"!"`） | 1 回の所要 |
| --- | --- | --- | --- | --- | --- | --- |
| 空 | 0 | 0 | 一致 | 一致 | 一致 | 0.01–0.04 ms |
| ASCII 255 | 255 | 255 | 一致 | 一致 | 一致 | 0.01–0.03 ms |
| ASCII 256 | 256 | 256 | 一致 | 一致 | 一致 | 0.01 ms |
| ASCII 4096 | 4096 | 4096 | 一致 | 一致 | 一致 | 0.03–0.04 ms |
| ASCII 65536 | 65536 | 65536 | 一致 | 一致 | 一致 | 0.3 ms |
| ASCII 1 MiB | 1048576 | 1048576 | 一致 | 一致 | 一致 | **String 5.9–6.8 ms / DynChar 4.4–4.7 ms** |
| 日本語・半角カナ・絵文字（ZWJ 連結を含む） | 70 | 26 | 一致 | 一致 | 一致 | 0.02 ms |
| 同じものを繰り返して 910 バイト | 910 | 338 | 一致 | 一致 | 一致 | 0.02 ms |

- `kStringArgType` の欄に 1000 文字の `kCharDynarrayArgType` を立てて渡しても、そのまま届いた。
- setter が立てた型: `SetArgString` → 18、`SetArgDynArrayChar` → 22、`SetArgDynArrayCharVar` → 23。

### 登録と違う型・本数で呼んだ（2 周目）

| 呼んだもの | 立てた型 | 戻り値 | 呼ばれた側が見たもの |
| --- | --- | --- | --- |
| `VwSdkProbes_T_Real`（登録は REAL） | `kLongArgType` 7 | `true` | `t=3 long=7`（そのまま） |
| `VwSdkProbes_T_Long`（3 本） | 引数なし | `true` | 何も無し |
| `VwSdkProbes_T_Long`（3 本） | `kLongArgType` を 6 本 | `true` | 6 本とも |

呼ばれた側が **VWFC の getter**（リリースビルド。`VWFC_ASSERT` は空）で読んだとき:

| 呼ばれた側 | 立てた型・値 | 戻ったもの |
| --- | --- | --- |
| `GetArgLong` | `kRealArgType` 1.5 | `0` |
| `GetArgLong` | `kIntegerArgType` 9 | `9` |
| `GetArgReal` | `kLongArgType` 7 | `1.5000000000000016`（`3ff8000000000007`。前の呼び出しの 1.5 の下位 4 バイトに 7 が重なった値） |
| `GetArgString` | `kLongArgType` 7（`strValue` に `"hidden"`） | `""` |

`VWPluginLibraryArgTable.cpp`（SDK 同梱）の該当部分: `GetArgLong` は `kLongArgType` なら `longValue`、
`kIntegerArgType` なら `intValue`、それ以外は 0 を返す。`GetArgReal` は型を見ずに `realValue` を返す。
`GetArgString` は文字列系の型でなければ `""` を返す。`VWFC_ASSERT` は `VWFC/VWFCLibrary.h:15-18` で、
リリースでは空。

### scope ごと（2〜5 周目）

| 登録した scope | `CallPluginLibrary`（`status=0`） | 同（`status` = 1, 2, 3, 255, -1） | `vs.VerifyLibraryRoutine`（Python） | `.p` / `.h` への書き出し |
| --- | --- | --- | --- | --- |
| `kVLIBScopeUniversal`（0） | `true` | — | `True` | 載る |
| `kVLIBScopeVSOnly`（1） | **`true`** | — | `True` | 載る |
| `kVLIBScopeSDKOnly`（2） | **`false`**（結果欄 `kNullArgType`） | すべて `false` | `False` | 載る |
| `kVLIBScopeNemetschekOnly`（255） | `false` | すべて `false` | `False` | 載る |

- 1 周目は調査用のルーチン 37 本すべてを SDKOnly で登録し、**すべて `false`** だった（同じ殻の
  Universal の `VwSdkProbes_Echo` は `true`）。同じ定義を Universal に替えた 2 周目からは呼べた。
- `GS_VWQueryInterface` で引いた拡張機能から読んだ scope は、Universal 0・VSOnly 1・SDKOnly 2・
  NemetschekOnly **-1**（`GetFunctionScope` は `Sint8`）。
- `SFunctionDef::fScope` は `Sint8` なので、`kVLIBScopeNemetschekOnly`（`const Uint8 = 255`）を
  そのまま書くと**縮小変換のコンパイルエラー**（`constant expression evaluates to 255 which cannot be
  narrowed to type 'Sint8'`）。`static_cast<Sint8>` で通した。

### 名前（2〜5 周目）

| 呼んだ名前 | 結果 |
| --- | --- |
| `VwSdkProbes_Echo` / `vwsdkprobes_echo` / `VWSDKPROBES_ECHO` | 3 つとも `true`・`"echo:x"`（大文字と小文字を区別しない） |
| 同じモジュールの表に `VwSdkProbes_DupSame` を 2 行 | `true`・選択子 27（表で先の行） |
| `VwSdkProbes.Dot` / `VwSdkProbes Space` / `VwSdkProbes_日本語` / `VwSdkProbes-Hyphen` | 4 つとも `true`（登録していた周） |
| 長さ 63 / 64 / 255 / 300 の名前 | 4 つとも `true` |
| 長さ 255 の名前の先頭 63 文字 | `false`（前方一致では引かない） |
| `CC_GetSignalData`（内蔵のライブラリルーチン。殻も Universal で同じ名前を登録） | `true`・`""`（2〜6 周目とも。内蔵の側が答えた。殻の側なら `"VwSdkProbes:CC_GetSignalData…"`） |
| `Concat`（内蔵の VectorScript 関数。殻が Universal で同じ名前を登録） | `true`・`"VwSdkProbes:Concat selector=29"`（殻の側。2〜6 周目とも） |
| `VwSdkProbesTwin_Hello`（twin だけ） | `true`・`"twin:<twin のパス>"` |

`.p` は同じ名前の行をそれぞれ書き出した（殻の `VwSdkProbes_DupSame` 2 行、殻と twin の
`VwSdkProbes_Who` 2 行、内蔵と殻の `CC_GetSignalData` 2 行）。

#### 殻と twin が同じ名前（`VwSdkProbes_Who`）を登録したとき

`GS_VWGetContainerInterfacesCount(GROUPID_ExtensionVSFunctions)` の何番目に並んだかと、どちらが答えたか。

| 周 | 殻の置き場所 | twin の置き場所 | 並び（全 61） | `VwSdkProbes_Who` が返したもの |
| --- | --- | --- | --- | --- |
| 1・2 | `Plug-ins/VwSdkProbes.vwlibrary` | `Plug-ins/zz-twin/VwSdkProbesTwin.vwlibrary` | 殻 #59・twin #60 | `shell:…`（2 周目。1 周目は SDKOnly で呼べず） |
| 3 | 同上 | `Plug-ins/00-twin/` **と** `Plug-ins/zz-twin/` に同じもの | 殻 #59・`00-twin` の twin #60。**`zz-twin` のものは並ばなかった** | `shell:…` |
| 4 | `Plug-ins/zz-shell/VwSdkProbes.vwlibrary` | `Plug-ins/VwSdkProbesTwin.vwlibrary` | 殻 #59・twin #60 | `shell:…` |
| 5・6 | `Plug-ins/VwSdkProbes.vwlibrary` | `Plug-ins/00Twin.vwlibrary`（**バンドル名を変えた**） | **twin #1**（内蔵の `3DS Library` #2 より前）・殻 #60 | **`twin:…/00Twin.vwlibrary…`** |

- 3 周目の `.p` で twin の行は 1 組だけだった。
- 並びの #0 はパスの無い拡張機能、#1〜はアプリの `Plug-ins` と利用者の `Plug-ins` の
  バンドルが混ざって並んでいた（#1 `3DS Library`・#2 `AlignDistribute`…、5 周目は `00Twin` が #1）。
- 内蔵の `CC_GetSignalData` は #8（`CC_CExtVSFuncs`）、殻は #59 / #60。

### Python（`IPythonScriptEngine::ScriptContext_Begin` → `ScriptContext_Run`）

スクリプトは `vs.VerifyLibraryRoutine(<名前>)` の結果、`hasattr(vs, <名前>)`、
`vs.VwSdkProbes_Echo('py')`、`vs.Concat('a', 'b')` を一時ファイルへ書く。

| 周 | VS から見える scope で登録していた変な名前 | 出たもの | `hasattr(vs, 'VwSdkProbes_Echo')` | `vs.Concat('a', 'b')` |
| --- | --- | --- | --- | --- |
| 1 | なし（すべて SDKOnly） | エラー無し | （測っていない） | （測っていない） |
| 2・3 | 空白・ハイフン・ドット | **スクリプトエラーのダイアログ**。詳細は `File "<string>", line 1880` / `vs.VwSdkProbes Space = vsLibFunc` / `SyntaxError: invalid syntax`（2 回） | `False`（3 周目） | `'ab'` |
| 4 | ハイフン・ドット | 同じダイアログ。`vs.VwSdkProbes-Hyphen = vsLibFunc` / `SyntaxError: cannot assign to operator` | `False` | `'ab'` |
| 5 | ドット | 同じダイアログ。`File "<string>", line 1880, in <module>` / `AttributeError: module 'vs' has no attribute 'Vw…'` | `False` | **`'VwSdkProbes:Concat selector=29'`** |
| 6 | なし（日本語の名前 `VwSdkProbes_日本語` だけ） | **エラー無し** | **`True`**（`VwSdkProbes_Scope1`・`VwSdkProbes_T_Long` も `True`）。`vs.VwSdkProbes_Echo('py')` = `'echo:py'` | **`'VwSdkProbes:Concat selector=29'`** |

- ダイアログは**閉じるまで Vectorworks を止めた**（ブリッジの `vw_run_probe` が 1800 秒で
  打ち切られた）。閉じるとスクリプトの続きが走り、`ScriptContext_Begin` / `Run` はどちらも `0` を返した。
- `vs.VerifyLibraryRoutine` は 2〜5 周目とも上の scope の表のとおり答えた（`VwSdkProbes_Echo` `True`、
  `vwsdkprobes_echo` `True`、`Concat` `False`、`CC_GetSignalData` `True`、`Layer` `False`）。

### 登録されたシグネチャを読む（2〜5 周目）

| 手段 | 結果 |
| --- | --- |
| `GS_VWQueryInterface(<殻の拡張機能の UUID>, &unk)` | `0`（成功）。`static_cast<IExtensionVSFunctions*>` で `GetUniversalName` = `"CExtVSFuncVwSdkProbes"`、`GetFunctionsCount` = 登録した本数、各関数の `GetFunctionName` / `GetFunctionScope` / `GetFunctionHasReturnValue` / `GetFunctionParamsCount` / `GetFunctionParamName` / `GetFunctionParamType` が登録した表のとおり読めた（戻り値の欄は最後の引数として並ぶ） |
| 同じ UUID で `GS_VWGetInterfaceModulePath` | `.vwlibrary` の絶対パス（98 文字） |
| `IExtendedProps::GetExtensionByName("CExtVSFuncVwSdkProbes")` / `("CExtVSFuncVwSdkProbesTwin")` | `nullptr` |
| `IExtendedProps::GetExtensionByName("CExtMenuVwSdkProbes")`（殻のメニュー拡張） | 非 `nullptr` |
| `GS_VWGetContainerInterfacesCount(GROUPID_ExtensionVSFunctions)` → `GS_VWGetContainerInterface(group, i)` → `GS_VWQueryInterface` | **61 個すべて引けて**、関数は合わせて 1005〜1008。内蔵の `CC_GetSignalData`（#8）・殻・twin の関数を名前で見つけ、引数の型を読めた |

殻の拡張機能のコンストラクタとデストラクタで数えた実体の数（`VwSdkProbes_Instance` で読む）:

| 時点 | 作られた数 | 壊された数 |
| --- | --- | --- |
| 引く前 | 1 | 0 |
| `GS_VWQueryInterface` で引いている間 | 2 | 0 |
| `Release()` の後 | 2 | 1 |
| 群の 61 個を引いては `Release()` した後 | 3 | 2 |

### 書き出し（`VWPluginLibraryRoutines.p` / `.h`）

- 場所は利用者の `~/Library/Application Support/Vectorworks/2025/Plug-ins/` 直下。起動のたびに
  書き直され（更新時刻が起動時刻）、殻を入れる前は 860 行・入れた後は 902〜905 行。
- 内蔵のルーチンが先に、利用者の Plug-ins のものが後に並んだ（1〜4 周目は末尾に殻 → twin。
  5 周目は `00Twin` の 2 行が 4〜5 行目）。
- **scope に関わらず全部載った**（1 周目の SDKOnly 37 本、2 周目以降の VSOnly・SDKOnly・
  NemetschekOnly も）。書式は `名前(引数: 型; …) : 戻り値の型;{説明}`（`.p`）、
  `戻り値の型 名前(引数の型 引数, …); // 説明`（`.h`）。

## #338: VW 2026 / macOS で測り直した

[issue #338](https://github.com/min-nano/vectorworks-developer-sdk-reference/issues/338)。道具と
呼び方は上の「#335 … 道具立て」と同じ（コードも同じ。周ごとに殻の名前の登録だけを #335 の周の
状態へ戻した）。

### #338 の周回

| 周 | 殻の登録（#335 の周） | 置き方 | 走らせ方 |
| --- | --- | --- | --- |
| 1 | scope 0 / 1 / 2 / 255 を 1 本ずつ、空白・ハイフン・ドット入りの名前あり（#335 の 3 周目） | 殻は Plug-ins 直下、twin を `00-twin/` と `zz-twin/` の 2 か所 | `vw_run_probe` |
| 2 | 空白入りの名前を外す（4 周目） | 殻を `zz-shell/`、twin を直下 | ブリッジのスプールへ要求ファイルを直に置いた |
| 3 | ハイフン入りの名前も外す（5 周目） | 殻は直下、twin を `00Twin.vwlibrary` に改名して直下 | 同上 |
| 4 | ドット入りの名前も外す（6 周目） | 3 と同じ | 同上 |

- 2〜4 周目でスプールへ直に置いたのは、Python のスクリプトエラーのダイアログが閉じるまで
  `vw_run_probe` の返事が来ず（1800 秒で打ち切られた）、その間ダイアログを閉じに行けないため。
  要求は `{"id": …, "tool": "vw_run_probe", "args": {"probe": "library-arg-types"}}`。走る道は同じ。
- 1 周目は打ち切った `vw_run_probe` の要求が 2 本たまっており、2 回走った（下の実体の数の 1 周目は
  2 回目の値）。
- 起動時の「開発元不明のプラグイン」のダイアログ（`VW User Log` に `Dialog[OPEN]: ID-10002
  (UnknownDeveloperPlugIns)`）: 1 周目の最初の起動では殻と twin の 2 行だけが並び（twin は 1 行）、
  「有効化」→「再起動」の後の起動でもう 1 度出た（2 行とも「有効」）。2・3 周目は置き場所を変えた
  ので「無効」に戻って出た（3 周目の殻は 1 周目と同じパスだったが、2 周目にダイアログを閉じたとき
  そこに居なかった）。4 周目は 3 周目と同じパスで殻を作り直して置き、出なかった。

### 型ごとの往復・文字列・違う型と本数（1〜4 周目）

[#335 の表](#型ごとの往復2-周目5-周目も同じ値)・[文字列の表](#文字列の長さ2-周目)・
[違う型と本数の表](#登録と違う型本数で呼んだ2-周目)と、**値・型・バイト単位の一致がすべて同じ**だった
（4 周とも）。違ったのは番地・時間・残りの値だけ:

| 項目 | VW 2026（1〜4 周目） |
| --- | --- |
| 呼ぶ側の表の番地＝呼ばれた側が見た番地 | 毎回同じ（例 `0x16b485968`。周ごとに番地は違う） |
| 1 MiB の往復 1 回 | `kString…` 6.6–7.8 ms / `kCharDynarray…` 4.9–5.4 ms |
| 64 KiB の往復 1 回 | `kString…` 0.39–0.58 ms / `kCharDynarray…` 0.31–0.41 ms |
| 値を入れなかった出力欄に届いたもの | `T_Long` の `out` に 1799913473 / 1795522561 / 1840283649 / 1842905089、`T_Color` の `out` に `intValue=-26214`、`T_Point` の `out` に `(0, 0)`（下位ビットに番地らしい値。`00000003e0969900` など）、`T_3DPoint` の `out` に前の呼び出しの点 `(202, 101, …)` |
| `GetArgReal` に `kLongArgType` 7 | `1.5000000000000016`（`3ff8000000000007`）——2025 と同じ |
| ユーザー原点 (1000, 2000) | 角度・距離・点の型すべてで (0, 0) のときと同じ値（`unitsPerInch` 25.4） |

### scope ごと（1〜4 周目）

| 登録した scope | `CallPluginLibrary`（`status=0`） | 同（`status` = 1, 2, 3, 255, -1） | `vs.VerifyLibraryRoutine` |
| --- | --- | --- | --- |
| `kVLIBScopeUniversal`（0） | `true` | — | `True` |
| `kVLIBScopeVSOnly`（1） | **`true`** | — | `True` |
| `kVLIBScopeSDKOnly`（2） | **`false`**（結果欄 `kNullArgType`） | すべて `false` | `False` |
| `kVLIBScopeNemetschekOnly`（255） | `false` | すべて `false` | `False` |

`GetFunctionScope` で読んだ値は 0・1・2・**-1**（2025 と同じ）。

### 名前（1〜4 周目）

[#335 の名前の表](#名前25-周目)と同じ結果（大文字と小文字・`DupSame` は選択子 27・ドット / 空白 /
日本語 / ハイフン・長さ 63〜300・先頭 63 文字は `false`・`CC_GetSignalData` は内蔵が答え `""`・
`Concat` は殻が答え `"VwSdkProbes:Concat selector=29"`・`VwSdkProbesTwin_Hello` は twin）。
外した周では、その名前は `false`。

`GS_VWGetContainerInterfacesCount(GROUPID_ExtensionVSFunctions)` での並び（全 63）と、
`VwSdkProbes_Who` の答え:

| 周 | 殻の置き場所 | twin の置き場所 | 並び | `VwSdkProbes_Who` が返したもの |
| --- | --- | --- | --- | --- |
| 1 | `Plug-ins/VwSdkProbes.vwlibrary` | `Plug-ins/00-twin/` **と** `Plug-ins/zz-twin/` | 殻 #61・`00-twin` の twin #62。**`zz-twin` のものは並ばなかった** | `shell:…` |
| 2 | `Plug-ins/zz-shell/VwSdkProbes.vwlibrary` | `Plug-ins/VwSdkProbesTwin.vwlibrary` | 殻 #61・twin #62 | `shell:…` |
| 3・4 | `Plug-ins/VwSdkProbes.vwlibrary` | `Plug-ins/00Twin.vwlibrary` | **twin #1**（内蔵の `3DS Library` #2 より前）・殻 #62 | **`twin:…/00Twin.vwlibrary…`** |

- 内蔵の `CC_GetSignalData` は #8（`CC_CExtVSFuncs`）、殻のものは殻の番号。
- 関数の総数は 1025 / 1024 / 1023 / 1022（周ごとに外した名前の分だけ減った）。

### Python（1〜4 周目）

| 周 | VS から見える scope で登録していた変な名前 | 出たもの（エラー情報） | `hasattr(vs, 'VwSdkProbes_Echo')` | `vs.Concat('a', 'b')` |
| --- | --- | --- | --- | --- |
| 1 | 空白・ハイフン・ドット | スクリプトエラーのダイアログ。`File "<string>", line 1914` / `vs.VwSdkProbes Space = vsLibFunc` / `SyntaxError: invalid syntax`（1 回） | `False`（`vs.VwSdkProbes_Echo` は `AttributeError`） | `'ab'` |
| 2 | ハイフン・ドット | 同じダイアログ。`vs.VwSdkProbes-Hyphen = vsLibFunc` / `SyntaxError: cannot assign to operator`（2 回） | `False` | `'ab'` |
| 3 | ドット | 同じダイアログ。`Traceback …` / `File "<string>", line 1914, in <module>` / `AttributeError: module 'vs' has no attribute 'Vw…'`（2 回） | `False` | **`'VwSdkProbes:Concat selector=29'`** |
| 4 | なし（日本語の名前だけ） | **エラー無し** | **`True`**（`VwSdkProbes_Scope1`・`VwSdkProbes_T_Long` も）。`vs.VwSdkProbes_Echo('py')` = `'echo:py'` | **`'VwSdkProbes:Concat selector=29'`** |

- どの周もダイアログは閉じるまで Vectorworks を止め、閉じると続きが走って `ScriptContext_Begin` /
  `Run` はどちらも `0` を返した。
- `vs.VerifyLibraryRoutine` は 4 周とも 2025 と同じ答え（`VwSdkProbes_Echo` `True`、`vwsdkprobes_echo`
  `True`、`Concat` `False`、`CC_GetSignalData` `True`、`Layer` `False`、`VwSdkProbes.Dot` は登録して
  いた周だけ `True`）。

### 登録されたシグネチャを読む（1〜4 周目）

[#335 の表](#登録されたシグネチャを読む25-周目)と同じ結果（`GS_VWQueryInterface(<殻の UUID>)` が `0`・
`GetUniversalName` = `"CExtVSFuncVwSdkProbes"`・関数ごとの名前 / scope / 戻り値の有無 / 引数の名前と型が
登録の表どおり・`GS_VWGetInterfaceModulePath` が `.vwlibrary` の絶対パス・`GetExtensionByName` は
VS 関数の拡張機能で `nullptr`、メニュー拡張で非 `nullptr`・群の 63 個を全部引けた）。

実体の数（2〜4 周目。新しく起動してから 1 回目の実行）:

| 時点 | 作られた数 | 壊された数 |
| --- | --- | --- |
| 引く前 | 1 | 0 |
| `GS_VWQueryInterface` で引いている間 | 2 | 0 |
| `Release()` の後 | 2 | 1 |
| 群の 63 個を引いては `Release()` した後 | 3 | 2 |

1 周目（同じ起動の 2 回目の実行）は 3/2 → 4/2 → 4/3 → 5/4。

### 書き出し（1〜4 周目）

- 場所は `~/Library/Application Support/Vectorworks/2026/Plug-ins/` 直下。殻を入れる前 874 行、
  入れた後 919 / 918 / 917 / 916 行（外した名前の分）。
- 1・2 周目は末尾（875 行目〜）に殻 → twin、3・4 周目は `00Twin` の 2 行が 4〜5 行目。1 周目の twin の
  行は 1 組だけ。
- scope に関わらず全部載った。署名の書き出しは 2025 と同じ（`kColorVarArgType` は `VAR red, green, blue :
  LONGINT`、`kRGBColorRec…` / `kPointRec…` / `kPoint3DRec…` は `?`（`.h` は `UnknownType`）、`.h` の
  `kCharDynarrayArgType` の入力は `VSParamEntry*`）。

## #339: VW 2025 / Windows で測り直した

[issue #339](https://github.com/min-nano/vectorworks-developer-sdk-reference/issues/339)。

**環境**: VW 2025 Update 8（30.8.0、build 841679）/ Windows 11 Pro（ARM64 の仮想環境 QEMU。VW は x64）。
2026-12-03。ビルド `a6ab03990148`（殻 `d39396eb2194`。PR #341 のブランチを "Probe plug-in" の
`vw_year=2025` で組んだ Windows の成果物。2025 の Windows 版 SDK）。

**道具**: #335 の道具（殻の型ごとのルーチン・twin・プローブ `library-arg-types`）をコミット `3c703a1`
（#335 の 3 周目の状態）から戻した。違いは 2 つ:

- 周ごとに殻を作り直す代わりに、殻の `.vlb` の隣に置いた `VwSdkProbes.omit.txt` に書いた名前を登録から外した
  （外した名前は選択子が詰まる）。
- twin は Windows でも `.vlb` ＋隣の `VwSdkProbesTwin.vwr` として組んだ。

**走らせ方**: ブリッジのスプール（`%TEMP%\VwSdkProbes-mcp`）へ要求ファイル
`{"id": …, "tool": "vw_run_probe", "args": {"probe": "library-arg-types"}}` を PowerShell で直に置き、
応答ファイルとプローブのログ（`%TEMP%\VwSdkProbes-library-arg-types.log`）を読んだ（この機に Python が無く、
MCP サーバを起動できなかったため）。周ごとに Vectorworks を終了・起動し、1 回ずつ走らせた。

- 起動のたびに「Vectorworks ファイルの関連付け」と「グラフィックカード設定の問題を検知しました」の
  ダイアログが出た（仮想環境のため）。どちらも既定のまま閉じた。「開発元不明のプラグイン」のダイアログは
  出なかった。`VW User Log` に重複などの記録は無かった。
- Python のスクリプトエラーのダイアログの文言は、画面の「エラー情報の表示」を読んで写した。

### #339 の周回

利用者の `Plug-ins` は `%APPDATA%\Nemetschek\Vectorworks\2025\Plug-Ins`。

| 周 | 外した名前（#335 の周） | 置き方 |
| --- | --- | --- |
| 1 | なし（#335 の 3 周目） | 殻は `Plug-Ins` 直下、twin を `00-twin\` と `zz-twin\` の 2 か所 |
| 2 | `VwSdkProbes Space`（4 周目） | 殻を `zz-shell\`、twin を直下 |
| 3 | ＋`VwSdkProbes-Hyphen`（5 周目） | 殻は直下、twin を `00Twin.vlb` に改名して直下（`.vwr` は `VwSdkProbesTwin.vwr` のまま） |
| 4 | ＋`VwSdkProbes.Dot`（6 周目） | 3 と同じ |

### 型ごとの往復・文字列・違う型と本数（Windows・1〜4 周目）

[#335 の表](#型ごとの往復2-周目5-周目も同じ値)・[文字列の表](#文字列の長さ2-周目)・
[違う型と本数の表](#登録と違う型本数で呼んだ2-周目)と、**値・型・バイト単位の一致がすべて同じ**だった。
4 周のログの「1.」の節から番地・所要・値を入れなかった出力欄を伏せて突き合わせると、4 周とも一字一句同じ。
違ったのは次だけ:

| 項目 | VW 2025 / Windows（1〜4 周目） |
| --- | --- |
| 呼ぶ側の表の番地＝呼ばれた側が見た番地 | 毎回同じ（例 `000000AE3C7FC3F8`） |
| 1 MiB の往復 1 回 | `kString…` 9.1–12.3 ms / `kCharDynarray…` 7.6–10.3 ms |
| 64 KiB の往復 1 回 | `kString…` 0.50–0.61 ms / `kCharDynarray…` 0.34–0.63 ms |
| 値を入れなかった出力欄に届いたもの | `T_Long` の `out` に -5341183 / -2082897919 / -1672839167 / 499875841、`T_Color` の `out` に `intValue=-26214`（4 周とも）、`T_Point` の `out` に `(0, 0)`（ビットは番地らしい値 `00007fff0bc49ed0` / `000000ae3c7fc330`）、`T_3DPoint` の `out` に前の呼び出しの点 `(202, 101, …)`、`T_PointRec` の `out` に `(22, 11)`、`T_RGBColor` の `out` に `(-1718026234, 1073322393, 1717986918)` |
| `GetArgReal` に `kLongArgType` 7 | `1.5000000000000016`（`3ff8000000000007`） |
| ユーザー原点 (1000, 2000) | 角度・距離・点の型すべてで (0, 0) のときと同じ値（`unitsPerInch` 25.4） |

### scope ごと（Windows・1〜4 周目）

| 登録した scope | `CallPluginLibrary`（`status=0`） | 同（`status` = 1, 2, 3, 255, -1） | `vs.VerifyLibraryRoutine` |
| --- | --- | --- | --- |
| `kVLIBScopeUniversal`（0） | `true` | — | `True` |
| `kVLIBScopeVSOnly`（1） | **`true`** | — | `True` |
| `kVLIBScopeSDKOnly`（2） | **`false`**（結果欄 `kNullArgType`） | すべて `false` | `False` |
| `kVLIBScopeNemetschekOnly`（255） | `false` | すべて `false` | `False` |

`GetFunctionScope` で読んだ値は 0・1・2・**-1**。

### 名前（Windows・1〜4 周目）

[#335 の名前の表](#名前25-周目)と同じ結果（大文字と小文字・`DupSame` は選択子 27・ドット / 空白 /
日本語 / ハイフン・長さ 63〜300・先頭 63 文字は `false`・`CC_GetSignalData` は内蔵が答え `""`・
`Concat` は殻が答え `"VwSdkProbes:Concat selector=29"`・`VwSdkProbesTwin_Hello` は twin）。
外した周では、その名前は `false`。

`GS_VWGetContainerInterfacesCount(GROUPID_ExtensionVSFunctions)` での並び（全 62）と、
`VwSdkProbes_Who` の答え:

| 周 | 殻の置き場所 | twin の置き場所 | 並び | `VwSdkProbes_Who` が返したもの |
| --- | --- | --- | --- | --- |
| 1 | `Plug-ins\VwSdkProbes.vlb` | `Plug-ins\00-twin\` **と** `Plug-ins\zz-twin\` | 殻 #60・`00-twin` の twin #61。**`zz-twin` のものは並ばなかった** | `shell:…`（95 文字） |
| 2 | `Plug-ins\zz-shell\VwSdkProbes.vlb` | `Plug-ins\VwSdkProbesTwin.vlb` | 殻 #60・twin #61 | `shell:…`（104 文字） |
| 3・4 | `Plug-ins\VwSdkProbes.vlb` | `Plug-ins\00Twin.vlb` | **twin #1**（内蔵の `3DS Library` #2 より前）・殻 #61 | **`twin:…\00Twin.vlb…`** |

- #0 はパスの無い拡張機能、#1〜は `C:\Program Files\VW2025\Plug-ins\` と利用者の `Plug-ins` の `.vlb` が
  混ざって並んだ（#1 `3DS Library.vlb`・#2 `AlignDistribute.vlb`…）。
- 内蔵の `CC_GetSignalData` は #8（`CC_CExtVSFuncs`）、殻のものは殻の番号。
- 関数の総数は 1009 / 1008 / 1007 / 1006（周ごとに外した名前の分だけ減った）。
- `GS_VWGetInterfaceModulePath(<殻の UUID>)` は `.vlb` の絶対パス（1 周目 89 文字、2 周目 98 文字）。
  パスの綴りは `…\2025\Plug-ins\…`（フォルダの実名は `Plug-Ins`）。

### Python（Windows・1〜4 周目）

| 周 | VS から見える scope で登録していた変な名前 | 出たもの（エラー情報） | `hasattr(vs, 'VwSdkProbes_Echo')` | `vs.Concat('a', 'b')` |
| --- | --- | --- | --- | --- |
| 1 | 空白・ハイフン・ドット | スクリプトエラーのダイアログ。`File "<string>", line 1882` / `vs.VwSdkProbes Space = vsLibFunc` / `SyntaxError: invalid syntax`（1 回） | `False`（`vs.VwSdkProbes_Echo` は `AttributeError`） | `'ab'` |
| 2 | ハイフン・ドット | 同じダイアログ。`File "<string>", line 1954` / `vs.VwSdkProbes-Hyphen = vsLibFunc` / `SyntaxError: cannot assign to operator`（1 回） | `False` | `'ab'` |
| 3 | ドット | 同じダイアログ。`Traceback (most recent call last):` / `File "<string>", line 1882, in <module>` / `AttributeError: module 'vs' has no attribute 'V…'`（1 回。右端は窓の幅で切れていた） | `False` | **`'VwSdkProbes:Concat selector=29'`** |
| 4 | なし（日本語の名前だけ） | **エラー無し** | **`True`**（`VwSdkProbes_Scope1`・`VwSdkProbes_T_Long` も）。`vs.VwSdkProbes_Echo('py')` = `'echo:py'` | **`'VwSdkProbes:Concat selector=29'`** |

- どの周もダイアログは閉じるまで Vectorworks を止め（ブリッジの応答も来なかった）、閉じると続きが走って
  `ScriptContext_Begin` / `Run` はどちらも `0` を返した。
- `vs.VerifyLibraryRoutine` は 4 周とも macOS と同じ答え（`VwSdkProbes_Echo` `True`、`vwsdkprobes_echo`
  `True`、`Concat` `False`、`CC_GetSignalData` `True`、`Layer` `False`、`VwSdkProbes_VSOnly`（登録していない名前）
  `False`、`VwSdkProbes.Dot` は登録していた周だけ `True`）。

### 登録されたシグネチャを読む（Windows・1〜4 周目）

[#335 の表](#登録されたシグネチャを読む25-周目)と同じ結果（`GS_VWQueryInterface(<殻の UUID>)` が `0`・
`GetUniversalName` = `"CExtVSFuncVwSdkProbes"`・1 周目の関数は 43 本で、名前 / scope / 戻り値の有無 /
引数の名前と型が登録の表どおり・`GetExtensionByName` は VS 関数の拡張機能（殻・twin）で `nullptr`、メニュー拡張で
非 `nullptr`・群の 62 個を全部引けた）。

実体の数（4 周とも。新しく起動してから 1 回目の実行）:

| 時点 | 作られた数 | 壊された数 |
| --- | --- | --- |
| 引く前 | 1 | 0 |
| `GS_VWQueryInterface` で引いている間 | 2 | 0 |
| `Release()` の後 | 2 | 1 |
| 群の 62 個を引いては `Release()` した後 | 3 | 2 |

### 書き出し（Windows・1〜4 周目）

- 場所は `%APPDATA%\Nemetschek\Vectorworks\2025\Plug-Ins\` 直下。殻を入れる前 861 行、入れた後
  906 / 905 / 904 / 903 行（外した名前の分）。更新時刻は起動の時刻。
- 1・2 周目は末尾（862 行目〜）に殻 → twin、3・4 周目は `00Twin` の 2 行が 4〜5 行目。1 周目の twin の行は
  1 組だけ。
- scope に関わらず全部載った。署名の書き出しは macOS と同じ（`kColorVarArgType` は `VAR red, green, blue :
  LONGINT`、`kRGBColorRec…` / `kPointRec…` / `kPoint3DRec…` は `?`（`.h` は `UnknownType`）、`.h` の
  `kCharDynarrayArgType` の入力は `VSParamEntry*`）。
