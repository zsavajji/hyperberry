#!/bin/sh
# Builds build/hyperberry.bar: the engine, then the Cascades UI in the Native SDK 10.3.1 image, packaged
# unsigned with both binaries, the root addons (../rlimit-patch, ../camlog-patch, ../contacts-patch) and the helper hb-install-patcher.
# Each package gets the next build id from build/buildid.txt, so the installer never keeps an older app.
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
IMAGE=${BB10_NDK_IMAGE:-yamsergey/bb10-ndk:0.6}
# lupdate parses syntax but cannot resolve our QTimer registration. Each
# document needs its own import even when the parent already imports it.
for qml in "$ROOT"/app/assets/*.qml; do
	if grep -Eq '(^|[[:space:]{:,]|\[)Timer[[:space:]]*\{' "$qml" &&
		! grep -Eq '^[[:space:]]*import[[:space:]]+hyperberry[[:space:]]+1\.0[[:space:]]*;?[[:space:]]*(//.*)?$' "$qml"; then
		echo "build-app.sh: $qml uses Timer without import hyperberry 1.0" >&2
		exit 1
	fi
done
"$ROOT/scripts/build-engine.sh" >/dev/null
"$ROOT/scripts/fetch-emoji.sh"
"$ROOT/scripts/fetch-qrcodegen.sh"
"$ROOT/scripts/fetch-omxil.sh"
"$ROOT/scripts/fetch-libwebp.sh"
"$ROOT/scripts/fetch-tgs.sh"
# The docker mount covers only this project, so the root addons' zips have to be real copies.
mkdir -p "$ROOT/build"
for addon in rlimit-patch/build/headless-mem.zip camlog-patch/build/camera-log.zip contacts-patch/build/contact-rows.zip; do
	patch=$ROOT/../${addon%%/*}
	if [ ! -x "$patch/build.sh" ]; then
		echo "build-app.sh: ../${addon%%/*} is missing: the package bundles its ${addon##*/}" >&2
		exit 2
	fi
	"$patch/build.sh" >/dev/null
	cp "$ROOT/../$addon" "$ROOT/build/${addon##*/}"
done
[ -f "$ROOT/build/buildid.txt" ] || echo 1 >"$ROOT/build/buildid.txt"
docker run --rm -v "$ROOT:/src" -w /src "$IMAGE" bash -c '
	source /root/bbndk/bbndk-env_10_3_1_995.sh >/dev/null
	set -eu
	mkdir -p build/ui app/assets/translations
	qcc -Vgcc_ntoarmv7le -O2 -o build/ui/hb-install-patcher app/helper/hb-install-patcher.c
	# lupdate parses QML with Qt 4.8, as the phone does; the Qt 6 lint lets through syntax that fails a
	# whole page there.
	if lupdate app/assets/*.qml app/assets/*.js -ts /tmp/qml-check.ts 2>&1 | grep -A2 "error:"; then
		echo "build-app.sh: QML that Qt 4.8 cannot parse" >&2
		exit 1
	fi
	# lupdate takes `readonly property`, the phone refuses the page ("Readonly not yet supported").
	if grep -n "readonly property" app/assets/*.qml; then
		echo "build-app.sh: readonly properties fail on the phone" >&2
		exit 1
	fi
	for ts in app/translations/hyperberry_*.ts; do
		lrelease "$ts" -qm "app/assets/translations/$(basename "$ts" .ts).qm" >/dev/null
	done
	(cd build/ui && qmake -spec blackberry-armv7le-qcc CONFIG+=device ../../app/hyperberry.pro >/dev/null &&
		make -j"$(nproc)" >/dev/null)
	cd app && blackberry-nativepackager -package ../build/hyperberry.bar -buildIdFile ../build/buildid.txt \
		bar-descriptor.xml -configuration Device-Release
	rm -f assets/.assets.index
'
unzip -p "$ROOT/build/hyperberry.bar" META-INF/MANIFEST.MF | grep -E '^Package-(Id|Version):'
