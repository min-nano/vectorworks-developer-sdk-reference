#!/usr/bin/env bash
#
# probe-vw2026.sh — プローブのビルドを、コマンドラインプラグインの `vw2026 install`
# （[vectorworks-plugin-command-line-interface](https://github.com/min-nano/vectorworks-plugin-command-line-interface)）
# で入れられる形にする。`.github/workflows/probe-build.yml` の release ジョブが使う。
#
# なぜこれがあるか
# ----------------
# `vw2026 install <名前>@<タグ>` は、レジストリが指すマニフェスト（`vw2026.json`）を読み、
# そこに書かれた zip を sha256 で照合して `<Plug-Ins>/<名前>/` へ置く。記法と提供側への
# 要件の真実は CLI 側の `docs/registry.md` で、このスクリプトはそれに合わせて 2 つだけをする:
#
#   check-zip  zip が CLI の受け付ける形かを確かめる（直下にモジュールが丁度 1 つ・
#              シンボリックリンクが無い・絶対パスや `..` や `\` を含む項目が無い）。
#              CLI は形の違う zip を**インストールの時点で**拒否するので、公開の前に
#              ここで落としておく（そうしないと実機で初めて分かる）。
#   manifest   マニフェスト（manifest_version 1）を組み立てる。資産は**絶対参照**で、
#              ビルドごとのタグ（`probes-<ビルド ID>`）のリリースを指す——転がりタグ
#              `probes` に置いた同じマニフェストから取得しても、指す zip は変わらない。
#
# 使い方:
#   scripts/probe-vw2026.sh check-zip <macos-arm64|windows-x64> <zip>
#   scripts/probe-vw2026.sh manifest --tag <タグ> --base <資産の URL の親> \
#       --mac <mac の zip> --win <Windows の zip> > vw2026.json
#
# 終了ステータス: 0 は成功、1 は zip の形の誤り・入力の欠け、2 は使い方の誤り。
#
set -euo pipefail

usage() {
	awk 'NR > 1 { if ($0 !~ /^#/) exit; print }' "$0"
}

die() {
	echo "probe-vw2026: $*" >&2
	exit 1
}

sha256_of() {
	if command -v sha256sum >/dev/null 2>&1; then
		sha256sum <"$1" | cut -d' ' -f1
	else
		shasum -a 256 <"$1" | cut -d' ' -f1
	fi
}

# CLI の「zip の構成」（docs/registry.md）に合わせて確かめる。モジュールの数え方は
# CLI と同じ——mac は直下の `*.vwlibrary` のフォルダ、Windows は直下の `*.vlb` のファイル。
check_zip() {
	local target="$1" zip="$2"
	[ -f "$zip" ] || die "$zip がありません"
	local names
	names="$(unzip -Z1 "$zip")" || die "$zip を読めません"
	[ -n "$names" ] || die "$zip が空です"

	local bad
	bad="$(printf '%s\n' "$names" | grep -E '(^/|(^|/)\.\.(/|$)|\\)' || true)"
	[ -z "$bad" ] || die "$zip に展開先の外を指す・\\ を区切りに使う項目があります: $bad"

	# zipinfo の 1 桁目が l ならシンボリックリンク（CLI は拒否する）。
	local links
	links="$(zipinfo -l "$zip" 2>/dev/null | awk '/^l/ { print $NF }' || true)"
	[ -z "$links" ] || die "$zip にシンボリックリンクがあります: $links"

	# `./` で始まる項目は、CLI と同じく `./` を除いて扱う。
	local top
	top="$(printf '%s\n' "$names" | sed 's#^\./##' | awk -F/ 'NF { print $1 (NF > 1 ? "/" : "") }' | sort -u)"
	local modules
	case "$target" in
		macos-arm64 | macos-x64)
			modules="$(printf '%s\n' "$top" | grep -cE '\.vwlibrary/$' || true)"
			if printf '%s\n' "$top" | grep -qE '\.vwlibrary$'; then
				die "$zip の直下の .vwlibrary がフォルダではありません"
			fi
			;;
		windows-x64)
			modules="$(printf '%s\n' "$top" | grep -cE '\.vlb$' || true)"
			if printf '%s\n' "$top" | grep -qE '\.vlb/$'; then
				die "$zip の直下の .vlb がファイルではありません"
			fi
			;;
		*)
			echo "probe-vw2026: 未知のターゲット: $target" >&2
			exit 2
			;;
	esac
	[ "$modules" = 1 ] || die "$zip の直下にモジュールが丁度 1 つありません（$modules 個）"
	echo "probe-vw2026: $zip は $target の zip として受け付けられる形です"
}

manifest() {
	local tag="" base="" mac="" win=""
	while [ "$#" -gt 0 ]; do
		case "$1" in
			--tag)
				tag="${2:?}"
				shift 2
				;;
			--base)
				base="${2:?}"
				shift 2
				;;
			--mac)
				mac="${2:?}"
				shift 2
				;;
			--win)
				win="${2:?}"
				shift 2
				;;
			*)
				usage >&2
				exit 2
				;;
		esac
	done
	[ -n "$tag" ] && [ -n "$base" ] && [ -n "$mac" ] && [ -n "$win" ] || {
		usage >&2
		exit 2
	}
	# タグの綴りは CLI の規則（先頭は英数字、[A-Za-z0-9._-]、128 文字まで）。
	[[ "$tag" =~ ^[A-Za-z0-9][A-Za-z0-9._-]{0,127}$ ]] || die "タグ $tag は CLI の綴りの規則に合いません"
	case "$base" in
		https://*) ;;
		*) die "資産の URL は https:// で始めます: $base" ;;
	esac
	[ -f "$mac" ] || die "$mac がありません"
	[ -f "$win" ] || die "$win がありません"
	jq -n \
		--arg tag "$tag" \
		--arg mac_url "${base%/}/$(basename "$mac")" \
		--arg mac_sha "$(sha256_of "$mac")" \
		--arg win_url "${base%/}/$(basename "$win")" \
		--arg win_sha "$(sha256_of "$win")" \
		'{
			manifest_version: 1,
			tag: $tag,
			targets: {
				"macos-arm64": {asset: $mac_url, sha256: $mac_sha},
				"windows-x64": {asset: $win_url, sha256: $win_sha}
			}
		}'
}

[ "$#" -ge 1 ] || {
	usage >&2
	exit 2
}
cmd="$1"
shift
case "$cmd" in
	check-zip)
		[ "$#" -eq 2 ] || {
			usage >&2
			exit 2
		}
		check_zip "$1" "$2"
		;;
	manifest) manifest "$@" ;;
	-h | --help) usage ;;
	*)
		usage >&2
		exit 2
		;;
esac
