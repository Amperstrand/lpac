# The OpenWrt SDK cross-build lane for this fork

`build-lpac-openwrt-25.12.sh` cross-builds the fork for any OpenWrt 25.12.x
target (default `ath79/nand` mips_24kc; `ramips/mt7621` mipsel_24kc for the
NR7101 class — the target of the `v2.3.0-amperstrand-r484` release).

Read the header of the script for the full environment surface
(TARGET_PAIR, SDK_VER, LPAC_REF, TLS_BACKEND). The build:

- fetches the OpenWrt SDK for the target pair (sha-verified),
- builds lpac with the `at_csim`/`at`/`stdio` APDU backends and the
  curl+openssl HTTP backend (pcsc/libusb deliberately excluded),
- emits a NON-INVASIVE bundle: everything except /usr/bin/lpac lives under
  /usr/lib/lpac/ with $ORIGIN-relative RPATHs, so the bundled
  libcurl/openssl never replace system libraries.

Reproduce the release: `TARGET_PAIR=ramips/mt7621 SDK_VER=25.12.4
LPAC_REF=fix/no-cancel-on-error ./contrib/openwrt-sdk/build-lpac-openwrt-25.12.sh` —
the resulting tarball is byte-stable for a given source commit and SDK.
