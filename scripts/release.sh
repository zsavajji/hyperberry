#!/bin/sh
# Releases the version in app/bar-descriptor.xml. Run it only when the user asks for that version's tag.
# It builds build/hyperberry-<version>.bar, tags HEAD and pushes the tag, attaches the .bar to a GitHub
# release, then publishes it to the BAR Installer catalog (https://barinstaller.online/developers) through
# scripts/barinstaller-publish.sh, the catalog's own script as it serves it.
#   scripts/release.sh            the release
#   scripts/release.sh --dry-run  build and let the catalog check it: no tag, nothing published
# The notes are docs/changelog/<version>.md (local-only, written at the version bump for the user to edit):
# English, 1500 characters at most, shown by both GitHub and the catalog.
# The catalog token comes from BI_TOKEN or ~/.config/barinstaller/token, never from the repo; GitHub's from gh.
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
cd "$ROOT"
die() { echo "release.sh: $*" >&2; exit 1; }
DRY=${1:-}
VER=$(sed -n 's:.*<versionNumber>\(.*\)</versionNumber>.*:\1:p' app/bar-descriptor.xml)
NOTES=docs/changelog/$VER.md
[ -f "$NOTES" ] || die "no changelog $NOTES"
[ "$(wc -m <"$NOTES" | tr -d ' ')" -le 1500 ] || die "the changelog is over 1500 characters"
BI_TOKEN=${BI_TOKEN:-$(cat ~/.config/barinstaller/token)}
export BI_TOKEN
curl -fsS -o /dev/null -H "Authorization: Bearer $BI_TOKEN" \
	https://barinstaller.online/api/v1/apps/com.zsavajji.hyperberry || die "the catalog refuses the token"

if [ "$DRY" != --dry-run ]; then
	gh auth status >/dev/null 2>&1 || die "gh is not logged in: gh auth login"
	[ -z "$(git status --porcelain)" ] || die "the tree is not clean"
	git fetch -q origin
	git merge-base --is-ancestor HEAD origin/master || die "HEAD is not on origin/master: push master first"
	! gh release view "$VER" >/dev/null 2>&1 || die "GitHub already has release $VER: bump versionNumber"
	if git rev-parse -q --verify "refs/tags/$VER" >/dev/null; then
		[ "$(git rev-parse "$VER^{commit}")" = "$(git rev-parse HEAD)" ] ||
			die "tag $VER is on another commit: bump versionNumber"
	fi
fi

scripts/build-app.sh
BAR=build/hyperberry-$VER.bar
cp build/hyperberry.bar "$BAR"

if [ "$DRY" = --dry-run ]; then
	exec scripts/barinstaller-publish.sh --bar "$BAR" --changelog-file "$NOTES" --dry-run --wait
fi

git rev-parse -q --verify "refs/tags/$VER" >/dev/null || git tag -a "$VER" -m "$(git log -1 --format=%s)"
git push origin "refs/tags/$VER"
gh release create "$VER" "$BAR" --verify-tag --title "HyperBerry $VER" --notes-file "$NOTES"
scripts/barinstaller-publish.sh --bar "$BAR" --changelog-file "$NOTES" --wait ||
	die "the GitHub release is out, the catalog step failed. Retry it alone:
  BI_TOKEN=\$(cat ~/.config/barinstaller/token) scripts/barinstaller-publish.sh --bar $BAR --changelog-file $NOTES --wait"
