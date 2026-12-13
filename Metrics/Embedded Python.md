# Vectorworks 内蔵の Python — 計測記録

結論は [Findings「Embedded Python」](../Findings/Embedded%20Python.md)。ここには実機で起きたことの
記録を置く。旧 Python PIO のリポジトリは 2026-12 に削除したので、元のコミットはもう辿れない。

> ここには計測の手順と結果だけを置く。結論・解釈は Findings にある。

## `GetCustomObjectInfo` を 4 値で受けたときの実機の記録

- **環境:** Vectorworks 2026（OS・ビルドは記録なし）。2026-07-16。
- **見本:** 旧 Python PIO「垂木群」（パス PIO）のオブジェクトスクリプト `run()`。
- **呼んだコード:** `ok, obj, _rec, _wall = vs.GetCustomObjectInfo()`（4 つで受け、2 番目を
  オブジェクトハンドルとして使っていた）。
- **出たこと:** PIO のリセットで `ValueError: too many values to unpack (expected 4)` が出て止まった。
- **直したコード:** `ok, _name, obj, _rec, _wall = vs.GetCustomObjectInfo()`（5 つで受け、3 番目を
  オブジェクトハンドルとして使う）。
- **5 という数と並び**は、実機のエラーではなく公式の `vs.py` スタブと
  [`SDK Index/VectorScript.md`](../SDK%20Index/VectorScript.md) の Python 欄
  （`(BOOLEAN, objectName, objectHand, recordHand, wallHand) = vs.GetCustomObjectInfo()`）による。
  実機のエラーが示すのは「4 より多い」ことまで。
- **CI をすり抜けた経緯:** テストのモックも 4 値を返すように書かれていたため、CI は通っていた。
  修正でモックを公式スタブどおり 5 値に直した。
