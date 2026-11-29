#!/usr/bin/env bash
set -euo pipefail
# build-lpac-openwrt-25.12.sh — generalized cross-build of the Amperstrand lpac
# pin for OpenWrt 25.12.x. Generalizes build-lpac-openwrt-24.10.1.sh:
#   - any target pair via TARGET_PAIR (default ath79/nand -> mips_24kc, the
#     GL-E750 / MF286D class; ramips/mt7621 -> mipsel_24kc, the NR7101 class)
#   - builds from Amperstrand/lpac pin/nr7101-known-good (LPAC_APDU_AT_HEX,
#     bounded at_expect deadlines, channel-leak fix, zero-init teardown)
#   - drivers: at_csim + at + stdio APDU backends, curl HTTP backend (openssl)
#     — pcsc/libusb deliberately NOT built (host-header leak; path B doesn't
#     need them)
#   - NON-INVASIVE install bundle: everything except /usr/bin/lpac lives under
#     /usr/lib/lpac/{lib,driver} with $ORIGIN-relative RPATHs — the bundled
#     libcurl/openssl NEVER replace system libs (the 24.10-era and
#     route1-gate2 artifacts did; see KNOWN-GOOD-ONDEVICE-PROVISIONING.md §3)
# Usage:
#   TARGET_PAIR=ath79/nand SDK_VER=25.12.5 ./build-lpac-openwrt-25.12.sh
# Env: TLS_BACKEND (default openssl), LPAC_REF (default pin/nr7101-known-good),
#      WORK_MNT (default <script-dir>/work), MAKEJ

SDK_VER="${SDK_VER:-25.12.5}"
TARGET_PAIR="${TARGET_PAIR:-ath79/nand}"
TARGET_FAM="${TARGET_PAIR%%/*}"
TARGET_SUB="${TARGET_PAIR##*/}"
TLS_BACKEND="${TLS_BACKEND:-openssl}"
LPAC_REPO="${LPAC_REPO:-https://github.com/Amperstrand/lpac.git}"
LPAC_REF="${LPAC_REF:-amperstrand/ssl-verify-default-on}"
WORK_MNT="${WORK_MNT:-$(cd "$(dirname "$0")" && pwd)/work}"
MAKEJ="${MAKEJ:-$(nproc)}"

case "$TARGET_PAIR" in
  ath79/nand)     ARCH=mips;     TRIPLET=mips-openwrt-linux-musl;     TGTDIR=mips_24kc;               MUSLSUF=musl ;;
  ramips/mt7621)  ARCH=mipsel;   TRIPLET=mipsel-openwrt-linux-musl;   TGTDIR=mipsel_24kc;             MUSLSUF=musl ;;
  mediatek/filogic) ARCH=aarch64; TRIPLET=aarch64-openwrt-linux-musl; TGTDIR=aarch64_cortex-a53;      MUSLSUF=musl ;;
  ipq40xx/generic) ARCH=arm;     TRIPLET=arm-openwrt-linux-muslgnueabi; TGTDIR="arm_cortex-a7+neon-vfpv4"; MUSLSUF=musl_eabi ;;
  *) echo "unsupported TARGET_PAIR=$TARGET_PAIR (add a case: arch+triplet+target dir)"; exit 1 ;;
esac

OUT_DIR="$WORK_MNT/out"; LOG_DIR="$OUT_DIR/logs"
SDK_DIR="$WORK_MNT/sdk"; SRC_DIR="$WORK_MNT/src"; LPAC_DIR="$SRC_DIR/lpac"
mkdir -p "$OUT_DIR" "$LOG_DIR" "$SRC_DIR"
log(){ printf "\n>>> %s\n" "$*"; }

# ---------- host deps (idempotent) ----------
if ! command -v cmake >/dev/null || ! command -v zstd >/dev/null; then
  apt-get update -qq || true
  apt-get install -y --no-install-recommends build-essential cmake git pkg-config file \
    rsync gawk wget curl xz-utils unzip ca-certificates zstd patchelf >/dev/null
fi

# ---------- SDK ----------
SDK_BASE="https://downloads.openwrt.org/releases/${SDK_VER}/targets/${TARGET_FAM}/${TARGET_SUB}"
if [[ ! -d "$SDK_DIR" ]]; then
  log "Fetching SDK ${SDK_VER} ${TARGET_PAIR}"
  SDK_NAME=$(wget -qO- "$SDK_BASE/" | sed -n 's/.*href="\(openwrt-sdk-.*Linux-x86_64\.tar\.\(xz\|zst\)\)".*/\1/p' | head -n1)
  [[ -n "$SDK_NAME" ]] || { echo "no SDK tarball found at $SDK_BASE/"; exit 1; }
  TMP_TAR="$WORK_MNT/sdk.tar.${SDK_NAME##*.}"
  wget -O "$TMP_TAR" "$SDK_BASE/$SDK_NAME"
  tar -C "$WORK_MNT" -xf "$TMP_TAR"
  rm -f "$TMP_TAR"
  SDK_EXTRACTED=$(find "$WORK_MNT" -maxdepth 1 -type d -name "openwrt-sdk-${SDK_VER}-${TARGET_FAM}-${TARGET_SUB}_*" | head -n1)
  mv "$SDK_EXTRACTED" "$SDK_DIR"
fi

# ---------- feeds: openssl + curl only ----------
cd "$SDK_DIR"
if [[ ! -f "$SDK_DIR/feeds_curated" ]]; then
  ./scripts/feeds update -a >"$LOG_DIR/feeds-update.log" 2>&1
  ./scripts/feeds install openssl curl ca-bundle >"$LOG_DIR/feeds-install.log" 2>&1 || ./scripts/feeds install openssl curl >"$LOG_DIR/feeds-install.log" 2>&1
  touch feeds_curated
fi

# ---------- config: curl with openssl TLS ----------
sed -i '/^CONFIG_CURL_SSL=/d;/^CONFIG_LIBCURL_/d;/^CONFIG_PACKAGE_libcurl=/d;/^CONFIG_PACKAGE_curl=/d;/^CONFIG_PACKAGE_ca-bundle=/d;/^CONFIG_PACKAGE_libopenssl=/d' .config || true
cat >> .config <<'EOF'
CONFIG_CURL_SSL=openssl
CONFIG_LIBCURL_OPENSSL=y
CONFIG_PACKAGE_libopenssl=y
CONFIG_PACKAGE_curl=y
CONFIG_PACKAGE_libcurl=y
CONFIG_PACKAGE_ca-bundle=y
EOF
make defconfig >"$LOG_DIR/defconfig.log" 2>&1

log "Building openssl + curl for target (logs in $LOG_DIR)"
if [[ ! -f "$SDK_DIR/deps_built" ]]; then
  make -j"$MAKEJ" package/openssl/{clean,prepare,compile} V=s >"$LOG_DIR/openssl-build.log" 2>&1
  make -j"$MAKEJ" package/curl/{clean,prepare,compile} V=s >"$LOG_DIR/curl-build.log" 2>&1
  touch "$SDK_DIR/deps_built"
fi
# ca-bundle always (outside the deps guard: cached SDKs predate it; no-op when staged)
make -j"$MAKEJ" package/ca-bundle/{clean,prepare,compile} V=s >"$LOG_DIR/ca-bundle-build.log" 2>&1 || true

TARGET_SYSROOT="$SDK_DIR/staging_dir/target-${TGTDIR}_${MUSLSUF}"
ls "$TARGET_SYSROOT/usr/include/curl/curl.h" >/dev/null

# ---------- lpac ----------
mkdir -p "$SRC_DIR"; cd "$SRC_DIR"
if [[ ! -d "$LPAC_DIR" ]]; then git clone "$LPAC_REPO" "$LPAC_DIR"; fi
cd "$LPAC_DIR"
git fetch origin "$LPAC_REF" 2>/dev/null || git fetch origin
git checkout -q "$(git rev-parse FETCH_HEAD 2>/dev/null || echo origin/"$LPAC_REF")"
LPAC_SHA=$(git rev-parse HEAD)
log "lpac at $LPAC_SHA (${LPAC_REF})"
rm -rf build; mkdir build; cd build

export STAGING_DIR="$SDK_DIR/staging_dir"
TOOLCHAIN=$(echo "$STAGING_DIR"/toolchain-${TGTDIR}_gcc-*_${MUSLSUF})
export PATH="$TOOLCHAIN/bin:$PATH"
export PKG_CONFIG_SYSROOT_DIR="$TARGET_SYSROOT"
export PKG_CONFIG_LIBDIR="$TARGET_SYSROOT/usr/lib/pkgconfig"

CC=${TRIPLET}-gcc \
CFLAGS="-I$TARGET_SYSROOT/usr/include -O2" \
LDFLAGS="-L$TARGET_SYSROOT/usr/lib" \
cmake .. -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=$ARCH -DCMAKE_BUILD_TYPE=Release \
  -DLPAC_WITH_APDU_AT=ON -DLPAC_WITH_APDU_PCSC=OFF -DBUILD_TESTING=OFF \
  ${LPAC_APDU_EXTRA:-} \
  >"$LOG_DIR/lpac-cmake.log" 2>&1
make -j"$MAKEJ" >"$LOG_DIR/lpac-make.log" 2>&1

# ---------- non-invasive bundle ----------
BUNDLE="$WORK_MNT/bundle"
rm -rf "$BUNDLE"; mkdir -p "$BUNDLE/usr/bin" "$BUNDLE/usr/lib/lpac/lib" "$BUNDLE/usr/lib/lpac/driver"

cp -f src/lpac "$BUNDLE/usr/bin/lpac"
cp -a euicc/libeuicc.so* "$BUNDLE/usr/lib/lpac/lib/"
cp -a driver/libeuicc-drivers.so* driver/libeuicc-driver-loader.so* "$BUNDLE/usr/lib/lpac/lib/"
cp -a utils/liblpac-utils.so* "$BUNDLE/usr/lib/lpac/lib/" 2>/dev/null || true
cp -a cjson-ext/*.so* "$BUNDLE/usr/lib/lpac/lib/" 2>/dev/null || true
find driver -maxdepth 1 -name 'driver_*.so' -exec cp -a {} "$BUNDLE/usr/lib/lpac/driver/" \;

# bundled curl+openssl (private — never overwrite system libs)
for lib in "$TARGET_SYSROOT/usr/lib/libcurl.so.4" \
            "$TARGET_SYSROOT/usr/lib/libssl.so.3" \
            "$TARGET_SYSROOT/usr/lib/libcrypto.so.3" \
            "$TARGET_SYSROOT/usr/lib/libnghttp2.so.14" \
            "$TARGET_SYSROOT/usr/lib/libzstd.so.1" \
            "$TARGET_SYSROOT/usr/lib/libz.so.1"; do
  [[ -e "$lib" ]] && cp -a "$lib" "$BUNDLE/usr/lib/lpac/lib/" || true
done
# Trust store: feed CA bundle + GSMA live eSIM CIs (RSP2 Root CI1 et al.).
# Verify-ON default needs anchors: SM-DP+ TLS chains terminate at the GSMA CI
# roots, NOT WebPKI — a plain ca-bundle alone cannot validate a profile server.
# Pinned: osmocom live-CI bundle (extract of chromium hermes certs), 5 certs.
GSMA_CI_URL="https://euicc-manual.osmocom.org/docs/pki/ci/bundle.pem"
GSMA_CI_SHA256="144b689998de37b75053d6a21053e1093c3d6d8b281405a876512a157d06a8e2"
GSMA_BUNDLE="$WORK_MNT/gsma-ci-bundle.pem"
curl -fsSL "$GSMA_CI_URL" -o "$GSMA_BUNDLE"
echo "$GSMA_CI_SHA256  $GSMA_BUNDLE" | sha256sum -c - || { echo "GSMA CI bundle sha mismatch — trust-anchor drift, refusing"; exit 1; }
mkdir -p "$BUNDLE/usr/lib/lpac/etc/ssl/certs"
BASE_CA="$TARGET_SYSROOT/etc/ssl/certs/ca-certificates.crt"
if [[ ! -e "$BASE_CA" ]]; then BASE_CA=$(find "$SDK_DIR/build_dir" -name ca-certificates.crt -path "*target*" 2>/dev/null | head -n1); fi
AUG_CA="$BUNDLE/usr/lib/lpac/etc/ssl/certs/ca-certificates-gsma.crt"
: > "$AUG_CA"
[[ -e "$BASE_CA" ]] && cat "$BASE_CA" >> "$AUG_CA"
cat "$GSMA_BUNDLE" >> "$AUG_CA"
echo "augmented CA: $(grep -c 'BEGIN CERT' "$AUG_CA") certs at usr/lib/lpac/etc/ssl/certs/ca-certificates-gsma.crt (incl. GSM Association RSP2 Root CI1)"

# RPATHs: binary finds private lib dir + driver dir; drivers find sibling ../lib
# RPATH order matters: the driver loader's runpath fallback takes the FIRST
# entry and appends /driver — the prefix (/usr/lib/lpac) must come before the
# lib dir, or on-device driver discovery fails without LPAC_DRIVER_HOME.
patchelf --set-rpath '/usr/lib/lpac:/usr/lib/lpac/lib' "$BUNDLE/usr/bin/lpac"
for so in "$BUNDLE"/usr/lib/lpac/driver/*.so; do
  patchelf --set-rpath '$ORIGIN/../lib' "$so" 2>/dev/null || true
done
for so in "$BUNDLE"/usr/lib/lpac/lib/*.so*; do
  [[ -L "$so" ]] && continue
  patchelf --set-rpath '$ORIGIN' "$so" 2>/dev/null || true
done

# strip for size (fingerprints live in .rodata — survive stripping)
MIPS_STRIP=$(echo "$SDK_DIR"/staging_dir/toolchain-${TGTDIR}_gcc-*_musl/bin/${TRIPLET}-strip)
"$MIPS_STRIP" "$BUNDLE/usr/bin/lpac" "$BUNDLE"/usr/lib/lpac/lib/*.so* "$BUNDLE"/usr/lib/lpac/driver/*.so 2>/dev/null || true

ART="$OUT_DIR/lpac-${SDK_VER}-${TARGET_FAM}-${TARGET_SUB}-${ARCH}.tar.gz"
tar -C "$BUNDLE" -czf "$ART" .
sha256sum "$ART" | tee "$ART.sha256"

log "FINGERPRINTS (expect: LPAC_APDU_AT_HEX in binary; at_expect deadline; curl+openssl private)"
strings -a "$BUNDLE/usr/bin/lpac" | grep -o 'LPAC_APDU_AT_HEX' | head -1 || true
grep -l 'at_expect_with_deadline\|LPAC_AT_DEFAULT_DEADLINE' -r "$BUNDLE/usr/bin/lpac" 2>/dev/null || strings -a "$BUNDLE/usr/bin/lpac" "$BUNDLE"/usr/lib/lpac/driver/*.so | grep -o 'DEADLINE[A-Z_]*' | sort -u || true
file "$BUNDLE/usr/bin/lpac"
log "DONE -> $ART (lpac $LPAC_SHA)"
