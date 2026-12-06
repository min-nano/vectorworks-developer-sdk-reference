#!/usr/bin/env bash
#
#	probe-vw2026.test.sh — scripts/probe-vw2026.sh の単体テスト。
#
#	ここを試験にした理由: zip の形とマニフェストの綴りを誤ると、**公開は成功するのに
#	`vw2026 install` が実機で拒否する**（CLI は zip の形を取得した後に確かめる）。
#	CI では実機の CLI を走らせられないので、CLI の規則（CLI 側の docs/registry.md
#	「zip の構成」「マニフェスト」）をここで押さえる。
#
#	走らせ方（CI の lint ワークフローも同じ）:
#	    bash scripts/tests/probe-vw2026.test.sh
#
set -uo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SCRIPT="$HERE/../probe-vw2026.sh"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT

fails=0
pass() { echo "ok   - $1"; }
fail() {
	echo "FAIL - $1"
	fails=$((fails + 1))
}

# 期待どおりに通る／落ちるかを確かめる。
expect_ok() {
	local name="$1"
	shift
	if "$@" >"$WORK/out" 2>&1; then pass "$name"; else
		fail "$name"
		cat "$WORK/out"
	fi
}
expect_ng() {
	local name="$1"
	shift
	if "$@" >"$WORK/out" 2>&1; then
		fail "$name（通ってしまった）"
	else pass "$name"; fi
}

# zip を作る。$1 = zip の名前、$2 = 中身を組み立てる関数。
make_zip() {
	local zip="$1" build="$2" dir
	dir="$(mktemp -d "$WORK/stage.XXXX")"
	(cd "$dir" && "$build")
	(cd "$dir" && zip -qry "$WORK/$zip" .)
}

mac_good() {
	mkdir -p VwSdkProbes.vwlibrary/Contents/MacOS VwSdkProbesPayloads
	echo x >VwSdkProbes.vwlibrary/Contents/MacOS/VwSdkProbes
	echo c >VwSdkProbesPayloads/VwSdkProbes.probes.txt
	echo p >VwSdkProbesPayloads/VwSdkProbesPayload-main.vwpayload
}
# 本体が 1 本も無い（probes/runtime/ が空）——カタログだけでフォルダは空にならない。
mac_no_payload() {
	mkdir -p VwSdkProbes.vwlibrary/Contents/MacOS VwSdkProbesPayloads
	echo x >VwSdkProbes.vwlibrary/Contents/MacOS/VwSdkProbes
	echo c >VwSdkProbesPayloads/VwSdkProbes.probes.txt
}
# 前の置き方（本体とカタログが殻の隣に並ぶ）。live.paths のフォルダが無い。
mac_flat() {
	mkdir -p VwSdkProbes.vwlibrary/Contents/MacOS
	echo x >VwSdkProbes.vwlibrary/Contents/MacOS/VwSdkProbes
	echo c >VwSdkProbes.probes.txt
	echo p >VwSdkProbesPayload-main.vwpayload
}
# フォルダはあるがカタログが無い。
mac_no_catalog() {
	mkdir -p VwSdkProbes.vwlibrary/Contents/MacOS VwSdkProbesPayloads
	echo x >VwSdkProbes.vwlibrary/Contents/MacOS/VwSdkProbes
	echo p >VwSdkProbesPayloads/VwSdkProbesPayload-main.vwpayload
}
# live.paths のフォルダの中にモジュールがある（CLI は拒否する）。
mac_module_inside() {
	mac_good
	echo y >VwSdkProbesPayloads/Inner.vlb
}
mac_two() {
	mac_good
	mkdir -p Other.vwlibrary/Contents
	echo y >Other.vwlibrary/Contents/x
}
mac_none() {
	mkdir -p VwSdkProbesPayloads
	echo c >VwSdkProbesPayloads/VwSdkProbes.probes.txt
}
mac_link() {
	mac_good
	ln -s VwSdkProbes.probes.txt link.txt
}
mac_file_module() { echo x >VwSdkProbes.vwlibrary; }
win_good() {
	mkdir -p VwSdkProbesPayloads
	echo x >VwSdkProbes.vlb
	echo r >VwSdkProbes.vwr
	echo b >VwSdkProbes.build-info.txt
	echo c >VwSdkProbesPayloads/VwSdkProbes.probes.txt
	echo p >VwSdkProbesPayloads/VwSdkProbesPayload-pr12.vwpayload
}
# Windows は殻の素性の控え（build-info）も live.paths に並べる。無ければ落ちる。
win_no_build_info() {
	win_good
	rm VwSdkProbes.build-info.txt
}

make_zip mac.zip mac_good
make_zip mac-two.zip mac_two
make_zip mac-none.zip mac_none
make_zip mac-link.zip mac_link
make_zip mac-file.zip mac_file_module
make_zip win.zip win_good
make_zip mac-no-payload.zip mac_no_payload
make_zip mac-flat.zip mac_flat
make_zip mac-no-catalog.zip mac_no_catalog
make_zip mac-module-inside.zip mac_module_inside
make_zip win-no-build-info.zip win_no_build_info

expect_ok "mac: モジュール 1 つ＋カタログ＋本体は通る" bash "$SCRIPT" check-zip macos-arm64 "$WORK/mac.zip"
expect_ng "mac: モジュールが 2 つなら落ちる" bash "$SCRIPT" check-zip macos-arm64 "$WORK/mac-two.zip"
expect_ng "mac: モジュールが無ければ落ちる" bash "$SCRIPT" check-zip macos-arm64 "$WORK/mac-none.zip"
expect_ng "mac: シンボリックリンクがあれば落ちる" bash "$SCRIPT" check-zip macos-arm64 "$WORK/mac-link.zip"
expect_ng "mac: .vwlibrary がファイルなら落ちる" bash "$SCRIPT" check-zip macos-arm64 "$WORK/mac-file.zip"
expect_ok "Windows: .vlb 1 つ＋同梱物は通る" bash "$SCRIPT" check-zip windows-x64 "$WORK/win.zip"
expect_ng "Windows の zip を mac として渡せば落ちる" bash "$SCRIPT" check-zip macos-arm64 "$WORK/win.zip"
expect_ng "mac の zip を Windows として渡せば落ちる" bash "$SCRIPT" check-zip windows-x64 "$WORK/mac.zip"
expect_ng "未知のターゲットは落ちる" bash "$SCRIPT" check-zip linux-x64 "$WORK/mac.zip"
expect_ok "mac: 本体が 1 本も無くてもカタログがあれば通る" bash "$SCRIPT" check-zip macos-arm64 "$WORK/mac-no-payload.zip"
expect_ng "mac: 本体とカタログが殻の隣に並ぶ（前の置き方）なら落ちる" bash "$SCRIPT" check-zip macos-arm64 "$WORK/mac-flat.zip"
expect_ng "mac: フォルダにカタログが無ければ落ちる" bash "$SCRIPT" check-zip macos-arm64 "$WORK/mac-no-catalog.zip"
expect_ng "mac: live.paths の中にモジュールがあれば落ちる" bash "$SCRIPT" check-zip macos-arm64 "$WORK/mac-module-inside.zip"
expect_ng "Windows: build-info が無ければ落ちる" bash "$SCRIPT" check-zip windows-x64 "$WORK/win-no-build-info.zip"

# 名前に .. を含む項目（zip に直接書く）。
(cd "$WORK" && mkdir -p dd/a && echo z >dd/evil && cd dd/a && zip -q "$WORK/dotdot.zip" ../evil)
expect_ng "\`..\` を含む項目があれば落ちる" bash "$SCRIPT" check-zip windows-x64 "$WORK/dotdot.zip"

base="https://github.com/min-nano/vectorworks-developer-sdk-reference/releases/download/probes-0123456789ab"
if bash "$SCRIPT" manifest --tag probes-0123456789ab --base "$base" --shell e9d935ae1799 \
	--mac "$WORK/mac.zip" --win "$WORK/win.zip" >"$WORK/vw2026.json" 2>"$WORK/err"; then
	pass "マニフェストを組み立てられる"
else
	fail "マニフェストを組み立てられる"
	cat "$WORK/err"
fi
check_json() {
	local name="$1" filter="$2" want="$3" got
	got="$(jq -r "$filter" "$WORK/vw2026.json" 2>/dev/null)"
	if [ "$got" = "$want" ]; then pass "$name"; else fail "$name（$got ≠ $want）"; fi
}
mac_sha="$(sha256sum <"$WORK/mac.zip" | cut -d' ' -f1)"
win_sha="$(sha256sum <"$WORK/win.zip" | cut -d' ' -f1)"
check_json "manifest_version は 1" '.manifest_version' 1
check_json "tag はビルドごとのタグ" '.tag' probes-0123456789ab
check_json "mac の資産は絶対参照" '.targets["macos-arm64"].asset' "$base/mac.zip"
check_json "mac の sha256 は zip のもの" '.targets["macos-arm64"].sha256' "$mac_sha"
check_json "Windows の資産は絶対参照" '.targets["windows-x64"].asset' "$base/win.zip"
check_json "Windows の sha256 は zip のもの" '.targets["windows-x64"].sha256' "$win_sha"
check_json "macos-x64 は載せない（殻は arm64 のみ）" '.targets | has("macos-x64")' false
check_json "フックは持たない" '[.targets[] | has("hooks")] | any' false
check_json "mac の live.shell は殻の ID" '.targets["macos-arm64"].live.shell' e9d935ae1799
check_json "mac の live.paths は本体とカタログのフォルダ" '.targets["macos-arm64"].live.paths | join(",")' VwSdkProbesPayloads
check_json "Windows の live.shell は殻の ID" '.targets["windows-x64"].live.shell' e9d935ae1799
check_json "Windows の live.paths はフォルダと build-info" '.targets["windows-x64"].live.paths | join(",")' \
	VwSdkProbesPayloads,VwSdkProbes.build-info.txt

expect_ng "CLI の綴りに合わないタグは落ちる" bash "$SCRIPT" manifest --tag "-bad" --base "$base" \
	--shell e9d935ae1799 --mac "$WORK/mac.zip" --win "$WORK/win.zip"
expect_ng "https:// でない資産の URL は落ちる" bash "$SCRIPT" manifest --tag probes-x \
	--base "http://example.com" --shell e9d935ae1799 --mac "$WORK/mac.zip" --win "$WORK/win.zip"
expect_ng "殻の ID が無ければ落ちる" bash "$SCRIPT" manifest --tag probes-x --base "$base" \
	--mac "$WORK/mac.zip" --win "$WORK/win.zip"
expect_ng "CLI の綴りに合わない殻の ID は落ちる" bash "$SCRIPT" manifest --tag probes-x --base "$base" \
	--shell "../x" --mac "$WORK/mac.zip" --win "$WORK/win.zip"

if [ "$fails" -ne 0 ]; then
	echo "$fails 件失敗"
	exit 1
fi
echo "すべて通りました"
