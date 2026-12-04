# AGENTS.md — Amperstrand/lpac

## What this repo is

This is a **temporary fork** of [lpac](https://github.com/estkme-group/lpac)
maintained for **experimentation and hardware dogfooding** only. It exists so
we can:

- Test changes on real hardware (NR7101, GL-E750, MF286D class devices)
- Dogfood fixes before proposing them upstream
- Carry patches that are useful to us but not yet upstream-ready
- Build custom artifacts (AT-only static ELF, driver .so bundles) for
  /overlay-constrained OpenWrt targets

## Operating rules (same as other Amperstrand projects)

1. **All work stays in this repository.** We never push, PR, file issues,
   comment, or star anything in the upstream repo (estkme-group/lpac) or any
   other external repository. Upstreaming is a **human decision** made by the
   owner after review — agents may draft the upstream proposal as a local
   document but never submit it.

2. **The fork is disposable.** When our patches land upstream, this fork
   goes away. Do not build permanent infrastructure on top of it.

3. **Patches that are proven on hardware** get a clear commit message with
   the evidence (what was tested, on what hardware, what the result was).
   Patches that are NOT hardware-proven are labeled as such.

4. **The build scripts live in [Amperstrand/lpac-openwrt](https://github.com/Amperstrand/lpac-openwrt)**
   (separate repo) — that repo handles the SDK setup, cross-compilation,
   and artifact verification for the various targets we support.

## Current patches carried on this fork (vs upstream)

| Patch | Status | Purpose |
|---|---|---|
| TLS verification ON by default | hardware-proven | `LPAC_HTTP_SSL_VERIFY=0` opts out; `LPAC_HTTP_CURL_CAINFO` for trust store |
| `LPAC_APDU_AT_TIMEOUT_MS` override | logic-tested, hardware-pending | Raises per-APDU deadline for BPP installs on tired cards |
| `LPAC_DEBUG_ES10B=1` hex-dump | deployed (Felix proved on hardware) | Dumps raw card response before DER parsing — diagnoses "unknown,unknown" failures |
| Default MSS **255** (the convergence branch's value; upstream PR #480 carries 250) | deployed + e2e-proven (the 7.8 kB production BPP install) + disassembly-confirmed | SGP.22 §2.5.5: initial SBPP segment (typically 183 B) must fit one APDU; 120 split it → invalidSignature → "unknown,unknown" (estkme-group#474). The fork's default 255 = the spec's own block boundary, proven on AT/CSIM; `LPAC_CUSTOM_ES10X_MSS` overrides (250 for PC/SC per estkme-group#473). Upstream draft #480 submitted (250, portable) |
| PIR delivery after install (E6-F2) | implemented, spec-lab-evidenced | download.c processes the pending notifications post-install (§3.1.3.3 steps 7-12) |
| PPR regime (E6-F3) | implemented, spec-lab-evidenced | es8p parses tag-'99' PprIds; the download flow: PPR1+operational-installed → reject; PPR present → RAT + consent |
| CancelSession reason map (E5-F1) | implemented, spec-lab-evidenced | the failure class carries (user 0 / BPP-install 5 / other 127) per Table 33 |
| SM-DP+ address verification (E6-F4) | implemented, spec-lab-evidenced | ServerSigned1's [3] vs the dialed address — the step-10 anti-redirection check |
| TLS 1.2 floor + bounded retry (F4) | implemented, spec-lab-evidenced | CURLOPT_SSLVERSION TLSv1_2 + the 3-attempt transport retry |
| Provisioning-profile gate (D2-F1) | implemented, spec-lab-evidenced | list hides them (--all shows); enable/disable/delete/nickname refuse without --force — SGP.22 3.2.4/2.4.5.2 |
| CLA channel coding (A1-F1) | implemented, spec-lab-evidenced | channels 4-19 use the ISO 7816-4 5.4.1 further CLA (0xC0-0xCF family, Table 47's full set) — the wwand sim.uc reference coding |
| IMEI Octet8 nibble exception (5f9ae28) | implemented, spec-lab-evidenced (E4-F1); upstream draft #481 | `euicc_hexutil_imei2bin()` — the §5.7.13 line-8674 IMEI exception (check digit high, F low); ICCID callers stay plain TBCD |
| **No-cancel-on-error (b8f921b, merged in)** | live-proven (the refusal runs) | Only the user's own rejection cancels the DP order — tooling failures preserve it (the conwrt #896 lesson: upstream's auto-cancel terminal-kills paid orders) |
| **`-b FILE` offline BPP replay (b8f921b, merged in)** | transfer-diagnostic only | For debugging the load stage without a DP session; a captured BPP is bound to its session — replay invites 6985 by construction |
| `--help` before euicc_init (7ea9513, on this line: `converge/no-cancel-plus-replay`; cherry-pick of 43559a2 from fix/help-no-card-init) + help after a subcommand name (53bcd50) | on the release line, not only on a bench unit; the first commit proven on a bench unit via fix/help-no-card-init; host A/B proven (at_csim, /dev/null) for both | `lpac --help`, `lpac <group> --help` / `-h` and every `lpac <group> <sub> --help` form (15 of 15) print usage and exit 0 with no card access; a real subcommand still initialises the card (`chip info`, `profile list`, `notification process` → euicc_init error with no device). The second commit is host-proven only — not yet run on a unit |
| AT-only static ELF build | hardware-proven | Single binary, libc-only NEEDED — for /overlay-constrained targets |

## Open defects (spec-anchored, not yet fixed)

| Issue | Class | Spec anchor |
|---|---|---|
| #12 | mid-stream transport error discards accumulated response (early PIR from failed BPP install lost) | SGP.22 v2.2 §2.5.6 + estkme-group#474 fix-2 |
| (conwrt #866) | unknown,unknown conflates unmapped-error with parse-failure | SGP.22 v2.2 §2.5.6 ErrorResult surfacing |

## Build-script note (recurring)

`build-lpac-openwrt-25.12.sh` checks out `LPAC_REF` **detached** — after any
build, `git checkout aiexperimentalslop && git merge --ff-only <build-sha>`
before pushing, or commits land on no branch (bit us twice on 2026-11-28).

## External etiquette (hard rule)

**Never interact with repositories outside the Amperstrand organization.**
This includes:
- No issues, PRs, comments, or reviews on estkme-group/lpac
- No starring or watching external repos
- No discussion posts on external forums referencing this fork
- Research and referencing is fine; contributing is not

If a fix is good enough for upstream, the OWNER decides when and how to
propose it. Agents prepare the evidence, not the submission.
