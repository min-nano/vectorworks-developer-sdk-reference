# VW 自身のモーダルの最中の判定

OS タイマーの刻み（プラグインの受付処理）の中から、**Vectorworks 自身のモーダルのダイアログが
表示されている最中であること**を判定する方法
（[issue #367](https://github.com/min-nano/vectorworks-developer-sdk-reference/issues/367)）。
出どころはコマンドラインプラグインの #183・#189。フォントの置き換えのダイアログの最中に、刻みから
図面を閉じて異常終了した。環境設定の最中に終了を頼むと、頼みが失われた。
測った環境・手順・場面ごとの表は [計測記録](../Metrics/Modal%20State%20Detection.md)。

## 結論（先に）

| 問い | 答え |
| --- | --- |
| SDK に「いまモーダルの最中か」を問う口はあるか | **無い。** ISDK の関数にも通知にも無い。通知は開く側の `kNotifyDialogDisplayImminent`（`'DlgO'`）だけで、閉じる側の対が無い【ヘッダ根拠】（[記録](../Metrics/Modal%20State%20Detection.md#1-sdk-にモーダルの最中かを問う口を探した)） |
| mac で判定するには | **刻みの中で `[NSApp modalWindow] != nil` を見る。** 環境設定・オーガナイザ・書類設定（入れ子を含む）・閉じる／終了の保存の確認（`_NSAlertPanel`）・無題の図面の自動保存の確認・図面を開く途中のフォントの置き換え・OS の開くパネルのすべてで値が入った。何もしない・レンダリング・ドラッグ・メニューの追跡・図面を開いた直後では 1 刻みも入らなかった（約 1 万刻み）。起動の途中の「開発元不明のプラグイン」でも入る（[Timers and Notifications](Timers%20and%20Notifications.md) の 4 の 9） |
| Windows で判定するには | **刻みの中で、主窓（自プロセスの見えている持ち主の無い `Afx:` の窓）が `IsWindowEnabled` で偽かを見る。** mac と同じ場面のすべてで偽になり、何もしない・レンダリング・ドラッグ・メニューの追跡・開いた直後では 1 刻みも偽にならなかった（約 6700 刻み）。**プラグイン自身のダイアログの最中も偽になる** |

## mac

- **`[NSApp modalWindow]` を使う。** AppKit のヘッダは SDK のヘッダとぶつかりうるので、objc
  ランタイムで読む（`objc_msgSend(NSApp, sel_registerName("modalWindow"))`。刻みの中で作られる
  オブジェクトは `objc_autoreleasePoolPush` / `Pop` で片付ける）。値は一番手前のモーダルの窓で、
  入れ子なら上の窓になる。
- **ランループのモード（`NSModalPanelRunLoopMode`）は使わない。** ダイアログの中で利用者が
  操作している間、1 刻みだけ `NSEventTrackingRunLoopMode` に外れることがあった（`modalWindow` は
  入ったまま）。
- **`DlgO` は使わない。** `NNADialogWindow` のダイアログでは届くが、**保存の確認（`_NSAlertPanel`）と
  OS の開くパネルでは届かない。** 閉じる側の通知も無い。
- **`kNotifyBeforePendingUpdate`（`BEFO`）が途絶えたことでは判定できない。** モーダルの間は
  途絶えるが、**メニューの追跡の間も途絶える。**
- **`IsCurrentlyBuildingAnUndoEvent()` は判定に使えない。** 環境設定・オーガナイザ・その入れ子の
  間だけ `yes` で、保存の確認・自動保存・単位・フォントの置き換え（開く途中）では `no` だった。
- **`NNAApplication` の `_modalWindowStack`（`NNAApplication.h` に宣言）は使えない。** 最初の
  モーダルの後は `NNAWindowStack` が入ったままで、`count` に応じない。
  `popoverModalWindow` はどの場面でも nil、シート（`attachedSheet`）も 1 度も出なかった。
- **レンダリング（メニューの「最終仕上げ Renderworks」）の間は、モーダルと判定されない。**
  今回はモードも `kCFRunLoopDefaultMode` のままだった（#213 では `NSModalPanelRunLoopMode` で
  回っていた。どちらでも `modalWindow` は nil）。
- **フォントの置き換えは、図面を開く途中（`kNotifyDocPreOpen` の後・`kNotifyDocOpen` の前）に
  出る。** その間の `GetOpenFilesList()` は開きかけの図面を含んで 2 件、`IsDocumentReady()` は
  偽だった。

## Windows

- **主窓が無効（`IsWindowEnabled(main) == FALSE`）を使う。** モーダルのダイアログは持ち主の主窓を
  無効にするので、`#32770` を探すより 1〜2 刻み早く、入れ子でも保存の確認でも OS の開くパネルでも
  同じに判定できる。主窓は、仕掛けるときに自プロセスの見えている持ち主の無い窓のうちクラス名が
  `Afx:` で始まるものを `EnumWindows` で探して覚えておく。
- **有効な `#32770` で見えている `Button` を持つものがあるか、でも判定できる**（同じ場面で yes・
  no が一致した）。どの窓が一番手前かが要るときはこちらで取る。入れ子では親の `#32770` が無効、
  子が有効になる。
- **`GetActiveWindow` が主窓の外か、は使えない。** どの場面でも主窓かその子孫だった。
- **メニューの追跡はモーダルと判定されない。** ポップアップの窓が増えるだけで、
  `GetGUIThreadInfo` の `GUI_INMENUMODE` も立たなかった。
- **`DlgO` はすべてのダイアログで届く**（保存の確認・自動保存・OS の開くパネルも。mac とは違う）。
  ただし閉じる側の対が無いので、判定には使わない。
- **`IsCurrentlyBuildingAnUndoEvent()`・`BEFO` が途絶えたことは、mac と同じく使えない**
  （undo は環境設定・オーガナイザの間だけ yes）。
- フォントの置き換え（開く途中）は mac と同じく `dc0p` の後・`dcop` の前で、`docs=2`・`ready=no`。

## プラグイン自身のダイアログ

**Windows ではプラグイン自身のダイアログ（ピッカー・結果）の最中も主窓が無効になり、モーダルと
判定される。** プラグインの刻みが「VW のモーダル」だけを避けたいなら、自分の呼び出しの最中は
呼び出しの深さを旗で持って区別する（[Timers and Notifications](Timers%20and%20Notifications.md)
の 4 の 9）。

## 未確認のまま残っているもの

- **mac で、プラグイン自身のダイアログ（ピッカーなど）の最中に `modalWindow` が入るか。** 入る
  見込みだが、ブリッジから走らせたので測っていない【推定】。プラグイン自身の呼び出しの最中は、
  呼び出しの深さを旗で持てば区別できる（[Timers and Notifications](Timers%20and%20Notifications.md)
  の 4 の 9）。
