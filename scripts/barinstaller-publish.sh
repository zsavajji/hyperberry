#!/bin/sh
# barinstaller-publish.sh -- publish an update of your app to the BAR Installer catalog.
#
#   barinstaller-publish.sh --bar build/MyApp.bar [--changelog-file CHANGES.txt]
#                           [--screen shot1.png ...] [--dry-run] [--wait]
#
# The token comes from --token or the BI_TOKEN environment variable (keep it a CI
# secret). Needs only POSIX sh, curl, dd and any sha256 tool (sha256sum, shasum,
# sha256 or openssl). Uploads in chunks and resumes after network errors, so a
# package of any size up to 512 MB goes through.
#
# Exit codes: 0 published / dry run passed / queued (without --wait),
#             1 error (network, usage, server), 2 rejected by the catalog.
#
# Docs: https://barinstaller.online/developers
set -eu

API="${BI_API:-https://barinstaller.online/api/v1}"
TOKEN="${BI_TOKEN:-}"
BAR="" PKG="" CHANGELOG_FILE="" CHANGELOG_TEXT="" DRY=0 WAIT=0 TIMEOUT=1800 SCREENS=""
TMP="${TMPDIR:-/tmp}/bi-publish.$$"
trap 'rm -f "$TMP" "$TMP.err" "$TMP.chunk"' EXIT INT TERM

die() { echo "error: $*" >&2; exit 1; }
say() { echo "$*" >&2; }
usage() { sed -n '2,16p' "$0" | sed 's/^# \{0,1\}//'; exit "${1:-0}"; }

while [ $# -gt 0 ]; do
    case "$1" in
        --token) TOKEN="$2"; shift 2 ;;
        --bar) BAR="$2"; shift 2 ;;
        --package) PKG="$2"; shift 2 ;;
        --changelog-file) CHANGELOG_FILE="$2"; shift 2 ;;
        --changelog) CHANGELOG_TEXT="$2"; shift 2 ;;
        --screen) [ -f "$2" ] || die "no such screenshot: $2"; SCREENS="$SCREENS
$2"; shift 2 ;;
        --dry-run) DRY=1; shift ;;
        --wait) WAIT=1; shift ;;
        --timeout) TIMEOUT="$2"; shift 2 ;;
        --api) API="$2"; shift 2 ;;
        -h|--help) usage 0 ;;
        *) say "unknown option: $1"; usage 1 ;;
    esac
done
[ -n "$TOKEN" ] || die "no token: pass --token or set BI_TOKEN"
[ -n "$BAR" ] && [ -f "$BAR" ] || die "--bar must point to the .bar file"
command -v curl >/dev/null || die "curl is required"

# --- helpers ------------------------------------------------------------------

sha256_of() {
    if command -v sha256sum >/dev/null; then sha256sum "$1" | cut -d' ' -f1
    elif command -v shasum >/dev/null; then shasum -a 256 "$1" | cut -d' ' -f1
    elif command -v sha256 >/dev/null; then sha256 -q "$1"
    else openssl dgst -sha256 "$1" | sed 's/.*= *//'; fi
}

# Value of a flat JSON field: string, number or boolean.
jget() { sed -n 's/.*"'"$1"'":"\{0,1\}\([^",}]*\)"\{0,1\}[,}].*/\1/p' "$TMP" | head -n 1; }

# api METHOD PATH [curl args...] -> sets CODE, body in $TMP.
api() {
    _m="$1"; _p="$2"; shift 2
    CODE=$(curl -sS -o "$TMP" -w '%{http_code}' -X "$_m" -H "Authorization: Bearer $TOKEN" \
           --connect-timeout 20 --max-time 600 "$@" "$API$_p" 2>"$TMP.err") || CODE=000
}

ID=""
fail_with_body() {
    say "server said ($CODE): $(jget message)"
    # Do not leave the upload hanging: it counts against the limit of unfinished uploads.
    [ -n "$ID" ] && curl -s -o /dev/null -X DELETE -H "Authorization: Bearer $TOKEN" "$API/uploads/$ID" || true
    exit "${1:-1}"
}

# --- what we are publishing ---------------------------------------------------

if [ -z "$PKG" ] && command -v unzip >/dev/null; then
    for d in native/bar-descriptor.xml bar-descriptor.xml; do
        PKG=$(unzip -p "$BAR" "$d" 2>/dev/null | tr -d '\r' | sed -n 's:.*<id>[[:space:]]*\([^<]*\)</id>.*:\1:p' | head -n 1)
        [ -n "$PKG" ] && break
    done
    [ -n "$PKG" ] || PKG=$(unzip -p "$BAR" META-INF/MANIFEST.MF 2>/dev/null | tr -d '\r' | sed -n 's/^Package-Id: *//p' | head -n 1)
fi
[ -n "$PKG" ] || die "could not read the package id from the .bar (no unzip?); pass --package"

SIZE=$(wc -c < "$BAR" | tr -d ' ')
SHA=$(sha256_of "$BAR")
NAME=$(basename "$BAR")
say "package $PKG, $NAME, $SIZE bytes, sha256 $SHA"

api GET "/apps/$PKG"
[ "$CODE" = 200 ] || fail_with_body
say "catalog has $(jget version)"

# --- upload -------------------------------------------------------------------

api POST /uploads -H 'Content-Type: application/json' \
    --data "{\"package_id\":\"$PKG\",\"size\":$SIZE,\"sha256\":\"$SHA\",\"filename\":\"$NAME\"}"
[ "$CODE" = 201 ] || fail_with_body
ID=$(jget upload_id)
CHUNK=$(jget chunk_size)
OFF=0
TRIES=0
while [ "$OFF" -lt "$SIZE" ]; do
    if [ $((OFF % CHUNK)) -eq 0 ]; then
        dd if="$BAR" bs="$CHUNK" skip=$((OFF / CHUNK)) count=1 2>/dev/null > "$TMP.chunk"
    else
        tail -c +$((OFF + 1)) "$BAR" | head -c "$CHUNK" > "$TMP.chunk"
    fi
    api PUT "/uploads/$ID?offset=$OFF" -H 'Content-Type: application/octet-stream' --data-binary "@$TMP.chunk"
    case "$CODE" in
        200) OFF=$(jget received); TRIES=0
             say "  $OFF / $SIZE" ;;
        409) # out of step (e.g. a retried chunk already landed): continue where the server is
             R=$(jget received); [ -n "$R" ] && OFF="$R"; sleep 2 ;;
        000|5*|429)
             TRIES=$((TRIES + 1)); [ "$TRIES" -le 8 ] || fail_with_body
             say "  network/server error ($CODE), retry $TRIES in $((TRIES * 5)) s"
             sleep $((TRIES * 5))
             api GET "/uploads/$ID"; [ "$CODE" = 200 ] && OFF=$(jget received) ;;
        *) fail_with_body ;;
    esac
done

# --- commit -------------------------------------------------------------------

set -- -F "dry_run=$DRY"
if [ -n "$CHANGELOG_FILE" ]; then
    [ -f "$CHANGELOG_FILE" ] || die "no such changelog file: $CHANGELOG_FILE"
    set -- "$@" -F "changelog=<$CHANGELOG_FILE"
elif [ -n "$CHANGELOG_TEXT" ]; then
    set -- "$@" --form-string "changelog=$CHANGELOG_TEXT"
fi
OLDIFS=$IFS; IFS='
'
for s in $SCREENS; do [ -n "$s" ] && set -- "$@" -F "screenshots[]=@$s"; done
IFS=$OLDIFS

api POST "/uploads/$ID/commit" "$@"
case "$CODE" in
    202) ;;
    409|422|403) fail_with_body 2 ;;
    *) fail_with_body ;;
esac
REL=$(jget release_id)
say "queued as release $REL ($(jget version))"
echo "$REL"
[ "$WAIT" = 1 ] || exit 0

# --- wait for the catalog run (every 15 minutes) ------------------------------

END=$(( $(date +%s) + TIMEOUT ))
while :; do
    sleep 30
    api GET "/releases/$REL"
    ST=$(jget status)
    case "$ST" in
        published)  say "published: $(jget download_url)"; exit 0 ;;
        ok_dry_run) say "dry run passed, nothing published"; exit 0 ;;
        rejected)   say "rejected: $(jget message)"; exit 2 ;;
        failed)     say "failed: $(jget message)"; exit 1 ;;
    esac
    [ "$(date +%s)" -lt "$END" ] || { say "still queued after $TIMEOUT s; check later: $API/releases/$REL"; exit 0; }
done
