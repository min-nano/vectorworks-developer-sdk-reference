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
#              シンボリックリンクが無い・絶対パスや `..` や `\` を含む項目が無い・
#              live.paths に並べるもの（下記）が入っていて、中にモジュールが無い）。
#              CLI は形の違う zip を**インストールの時点で**拒否するので、公開の前に
#              ここで落としておく（そうしないと実機で初めて分かる）。
#   manifest   マニフェスト（manifest_version 1）を組み立てる。資産は**絶対参照**で、
#              ビルドごとのタグ（`probes-<ビルド ID>`）のリリースを指す——転がりタグ
#              `probes` に置いた同じマニフェストから取得しても、指す zip は変わらない。
#
# 動作中の差し替え（live）
# ------------------------
# マニフェストのターゲットごとに `live`（`shell` と `paths`）を書く。CLI の
# `vw2026 install --live` は、Vectorworks を動かしたまま `paths` に並べたパスだけを
# 差し替える——ただし入っている版と `shell`（殻の ID）が同じで、`paths` が同じ顔ぶれのとき
# だけ（CLI 側の docs/registry.md「動作中の差し替え（live）」）。
#
#   shell  殻の ID（scripts/gather-probes.sh の shell-id.txt）。殻に入るもの（plugin/src・
#          plugin/resources・plugin/scripts・plugin/CMakeLists.txt）が変わったときだけ変わる。
#   paths  ビルドごとに変わるもの。本体とカタログはフォルダ VwSdkProbesPayloads/ 1 つに
#          まとめてある（群は open な PR ごとに増減するので、ファイルを並べると顔ぶれが
#          ビルドごとに変わってしまう。plugin/src/PayloadHost.h の payload::PayloadDirName）。
#          Windows はそれに加えて殻の素性の控え VwSdkProbes.build-info.txt（build= が
#          ビルドごとに変わる）。
#
# 使い方:
#   scripts/probe-vw2026.sh check-zip <macos-arm64|windows-x64> <zip>
#   scripts/probe-vw2026.sh manifest --tag <タグ> --base <資産の URL の親> \
#       --shell <殻の ID> --mac <mac の zip> --win <Windows の zip> > vw2026.json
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

# live.paths に並べるもの（上記「動作中の差し替え（live）」）。zip の中のパスの綴りで、
# 置く順（CLI は並べた順に載せる。本体とカタログのフォルダが先）。
PAYLOAD_DIR="VwSdkProbesPayloads"
CATALOG="VwSdkProbes.probes.txt"
live_paths() {
	case "$1" in
		macos-arm64 | macos-x64) printf '%s\n' "$PAYLOAD_DIR" ;;
		windows-x64) printf '%s\n' "$PAYLOAD_DIR" "VwSdkProbes.build-info.txt" ;;
	esac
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

	# live.paths の各パスが入っていて、中にモジュール（*.vwlibrary・*.vlb）が無いこと
	# （CLI は live を書いた版を、これを満たさなければインストールしない）。
	local plain path
	plain="$(printf '%s\n' "$names" | sed 's#^\./##')"
	while IFS= read -r path; do
		printf '%s\n' "$plain" | grep -qxF -e "$path" -e "$path/" \
			|| printf '%s\n' "$plain" | grep -q "^$path/" \
			|| die "$zip に live.paths の $path がありません"
		if printf '%s\n' "$plain" | grep "^$path/" | grep -qiE '\.(vwlibrary|vlb)(/|$)'; then
			die "$zip の live.paths の $path の中にモジュールがあります"
		fi
	done <<EOF_PATHS
$(live_paths "$target")
EOF_PATHS
	printf '%s\n' "$plain" | grep -qxF "$PAYLOAD_DIR/$CATALOG" \
		|| die "$zip に $PAYLOAD_DIR/$CATALOG（カタログ）がありません"
	echo "probe-vw2026: $zip は $target の zip として受け付けられる形です"
}

manifest() {
	local tag="" base="" shell="" mac="" win=""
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
			--shell)
				shell="${2:?}"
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
	[ -n "$tag" ] && [ -n "$base" ] && [ -n "$shell" ] && [ -n "$mac" ] && [ -n "$win" ] || {
		usage >&2
		exit 2
	}
	# タグの綴りは CLI の規則（先頭は英数字、[A-Za-z0-9._-]、128 文字まで）。
	[[ "$tag" =~ ^[A-Za-z0-9][A-Za-z0-9._-]{0,127}$ ]] || die "タグ $tag は CLI の綴りの規則に合いません"
	# 殻の ID も同じ綴りの規則（CLI の live.shell）。
	[[ "$shell" =~ ^[A-Za-z0-9][A-Za-z0-9._-]{0,127}$ ]] || die "殻の ID $shell は CLI の綴りの規則に合いません"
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
		--arg shell "$shell" \
		--arg mac_paths "$(live_paths macos-arm64)" \
		--arg win_paths "$(live_paths windows-x64)" \
		'{
			manifest_version: 1,
			tag: $tag,
			targets: {
				"macos-arm64": {
					asset: $mac_url, sha256: $mac_sha,
					live: {shell: $shell, paths: ($mac_paths | split("\n"))}
				},
				"windows-x64": {
					asset: $win_url, sha256: $win_sha,
					live: {shell: $shell, paths: ($win_paths | split("\n"))}
				}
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
