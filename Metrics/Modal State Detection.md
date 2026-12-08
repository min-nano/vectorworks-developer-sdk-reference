# 計測記録: VW 自身のモーダルの最中の判定

結論は [Findings「Modal State Detection」](../Findings/Modal%20State%20Detection.md)。
[issue #367](https://github.com/min-nano/vectorworks-developer-sdk-reference/issues/367)。

## 1. SDK に「モーダルの最中か」を問う口を探した

- `SDK Index/` を `modal|InDialog|DialogIsOpen|IsDialog|DialogOpen|IsInModal|kNotifyDialog|FrontWindow|ActiveDialog|Busy`
  で引いた。ISDK の関数は 0 件。通知は `kNotifyDialogDisplayImminent`（`MCNotification.h:244`、
  `'DlgO'`、注釈「Sent when a dialog display/"open" operation is in progress.」）だけで、
  閉じる側の通知は無かった。
- `ci-debug` の `sdk-grep`（`kNotifyDialogDisplayImminent|DialogDisplay|IsModal|InModal|ModalDialog[A-Z]|modalWindow|IsDialogOpen|InDialog`、
  ヘッダと同梱の実装ソース）の当たりは 2 行だけ:
  `Include/OnlyMac/Cocoa/NNAApplication.h:29`（`NSObject* _modalWindowStack;`）と上の `MCNotification.h:244`。
- `NNAApplication.h`（`ci-debug` の `sdk-ls`）: VW の `NSApplication` の派生 `NNAApplication` の
  インスタンス変数 `_modalWindowStack`（注釈「Stack of modal windows that are immediately active
  within the application」）・`_popoverModalWindow`・`_lastKeyWindowBeforeModalInvocation`・
  `_appWindowSetBeforeModalInvocation` と、property `popoverModalWindow`、メソッド
  `runPopoverModalForWindow:` など。モーダルの有無を返すメソッドは無かった。

## 2. 刻みから候補を読んだ（`probes/runtime/modal-detect/`）

プローブは 1 回目で本体を留め（`dlopen(RTLD_NOLOAD)` / `GET_MODULE_HANDLE_EX_FLAG_PIN`）、
球を 216 個（6×6×6、半径 250）置いて `MarkCurrentDocChanged` し、50 ms のタイマー
（mac は `CFRunLoopTimer` を `kCFRunLoopCommonModes`、Windows は `SetTimer(nullptr, …)`）と
通知 `BEFO` `DlgO` `BTOO` `ETOO` `dc0p` `dcop` `DCLS` `RndC` `RnMC` `BApQ` を登録した。
刻みごとに候補を読み、値の組が変わったときだけ一時ファイルへ 1 行書いた。2 回目で報告した。
刻みの中からは図面に書かない。

| | 候補 |
| --- | --- |
| mac | C1 `[NSApp modalWindow] != nil`・C2 主ランループのモードが `NSModalPanelRunLoopMode`・C3 見えている窓の `attachedSheet`・C4 `_modalWindowStack` が `count` に応じて 1 以上。ほかに `keyWindow`・`popoverModalWindow`・見えている窓の一覧 |
| Windows | C1 主窓（自プロセスの見えている持ち主の無い `Afx:` の窓）が `IsWindowEnabled=false`・C2 有効な `#32770` で見えている `Button` を持つもの・C3 `GetActiveWindow` が主窓でも主窓の子孫でもない。ほかに `GetGUIThreadInfo` の旗と捕捉の窓 |
| 両方 | `befo_stale`（最後の `BEFO` から 1 秒以上）・`IsCurrentlyBuildingAnUndoEvent()`・`IsDocumentReady()`・`GetOpenFilesList` の件数 |

### mac

VW 2026 / macOS（仮想環境）。ビルド `95cde7da32eb`（PR #368 の本体 `pr368`）。2026-12-08（現地）。
ローカルの Claude Code が MCP ブリッジ（`vw_run_probe`）で走らせ、場面は computer use で起こした。
記録は 543.6 秒・10020 刻み、刻みの空きの最大は 3335 ms。

| 場面（現地時刻） | 窓（`modal`） | C1 | C2 | C3 | C4 | `DlgO` | `undo` | 備考 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 何もしない（08:00:03〜21） | — | no | no | no | no | — | no | モードは `kCFRunLoopDefaultMode` |
| 右等角＋最終仕上げ Renderworks（08:00:33 から約 6 秒） | — | no | no | no | no | — | no | `RndC`・`RnMC` が 08:00:26 と 08:00:33。モードは `kCFRunLoopDefaultMode` のまま、刻みの空きは 441〜3335 ms |
| 球のドラッグ（08:01:03〜05）・矩形（08:01:12〜15） | — | no | no | no | no | — | no | `BTOO`/`ETOO`。モードは `NSEventTrackingRunLoopMode` と既定の間 |
| メニューの追跡 | — | no | no | no | no | — | no | `NSEventTrackingRunLoopMode`・`NSPopupMenuWindow`。`befo_stale=yes` になった |
| 環境設定（08:01:29〜41） | `NNADialogWindow:"環境設定"` | yes | yes | no | no | 来た | **yes** | |
| オーガナイザ（08:01:46〜59） | `NNADialogWindow:"オーガナイザ"` | yes | yes | no | no | 来た | **yes** | |
| 単位（08:02:06）→ 入れ子「設定の管理」（08:02:31〜40）→ 閉じる（08:02:43） | 一番上の `NNADialogWindow` | yes | yes | no | no | 2 回とも来た | no | 入れ子の間 `modal` は「設定の管理」、戻ると「単位」 |
| ファイル ＞ 閉じる → 保存の確認（08:02:53〜03:03）→ キャンセル | `_NSAlertPanel:""` | yes | yes | no | no | **来ない** | no | |
| 終了（メニュー）→ 保存の確認（08:03:16〜24）→ キャンセル | `_NSAlertPanel:""` | yes | yes | no | no | **来ない** | no | `BApQ` が確認より前に届いた |
| 自動保存の確認（無題の図面、確認を入、08:06:57〜07:15） | `NNADialogWindow:"Vectorworks"` | yes | yes | no | no | 来た | no | 確認を切・1 分毎では 08:03:46 に黙ってコピーを保存し、ダイアログは出なかった |
| 環境設定の中で操作している最中（08:07:35・08:07:58） | `NNADialogWindow:"環境設定"` | yes | **no** | no | no | — | yes | 1 刻みだけ `NSEventTrackingRunLoopMode` |
| 環境設定 ＞ フォントの置き換え（入れ子、08:08:01〜13） | `NNADialogWindow:"フォントの置き換え"` | yes | yes | no | no | 来た | yes | |
| ファイル ＞ 開く…（OS のパネル、08:08:26〜33） | `NSOpenPanel:"開く:Vectorworks"` | yes | yes | no | no | **来ない** | no | |
| `open -a` で `.sta` を開く途中のフォントの置き換え（08:08:44〜54） | `NNADialogWindow:"フォントの置き換え"` | yes | yes | no | no | 来た | no | `dc0p` の 1.2 秒後。`ready=no`・`docs=2`。`dcop` は OK の後（08:08:53） |
| 開いた直後（08:08:54〜） | — | no | no | no | no | — | no | `ready=yes` |

- 集計: `ticks_C1 3177`・`ticks_C2 3175`・`ticks_C3 0`・`ticks_C4 0`・`ticks_undo_yes 1453`・
  `ticks_befo_stale 3371`・`befo 16032`。
- C1 が yes の刻みはすべて上の表のダイアログの間だった。C1 が no で C2 が yes の刻みは無かった。
- `_modalWindowStack` は最初の環境設定より前は `nil`、その後は `NNAWindowStack`（`count` に応じない）だった。
- `popoverModalWindow` は全刻みで nil。`keyWindow` はダイアログの間はそのダイアログだった。
- メニューから走らせたピッカー（プラグイン自身のダイアログ）は、この回はブリッジから走らせたので測っていない。
- 起動の途中の「開発元不明のプラグイン」は、殻の記録（[Timers and Notifications](Timers%20and%20Notifications.md)
  の 9「起動の途中」）で `modalWindow` が `NNADialogWindow`（題「開発元不明のプラグイン」）・
  モード `NSModalPanelRunLoopMode` だった。
