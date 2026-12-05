# PR #15 repair evidence (synthetic, not hardware-proven)

Base: `6b2e24e` (`aiexperimentalslop`). Existing PR: https://github.com/Amperstrand/lpac/pull/15

## Changes

Merged base into the existing head without rewriting history. Conflict resolution preserves the base AT timeout override and provisioning-profile list gate. Fixed the deleted `es10b_pir_test.c` CMake reference and registered both standalone regressions.

The fake APDU test explicitly sets MSS=250. A 600-byte nonconstant request attempts two 250-byte fragments at offsets 0 and 250, validates every payload byte, Lc, P1 and P2, appends the response status **9000**, then fails the second transport. This is actual request progression, not repeated empty APDUs.

PIR error recovery validates bounded DER structure, requires complete error fields, builds a temporary result, and commits only after validation/allocation. Truncated or malformed input leaves the original result and owned ICCID untouched. Success-result recovery is deliberately declined on the transport-error path. Existing normal-success parser semantics are not changed.

## Executed evidence

- Fresh current-base worktree: same advancing-fragment discriminator linked against baseline libeuicc reports `calls=2 rc=-1 resp=NULL resp_len=0`, **FAILED (3 failures)**. Patched library passes.
- Before atomic-parser repair: malformed reason length test reports three failures (accepted malformed child, changed sequence, allocated ICCID). After repair: passes.
- Native full build: CMake system dependencies, Debug, LTO disabled; **CTest 5/5 passed**.
- ASan+UBSan full build (`-fsanitize=address,undefined -fno-omit-frame-pointer`), `ASAN_OPTIONS=detect_leaks=1 ctest`: **5/5 passed**, no sanitizer report. Includes rejecting callback cleanup.
- Coverage build (`--coverage -O0`): **5/5 passed**. GCC gcov intersected with added executable lines versus current base: es10b.c **59/71 (83.10%)**, euicc.c **3/3 (100%)**, combined **62/74 (83.78%)**. This is changed-production-line coverage, not whole-project or branch coverage. Whole-file coverage remains 6.72% es10b.c and 51.82% euicc.c.

Reproduce native: `cmake -S . -B build -DUSE_SYSTEM_DEPS=ON -DCMAKE_BUILD_TYPE=Debug -DCMAKE_INTERPROCEDURAL_OPTIMIZATION=OFF && cmake --build build -j4 && ctest --test-dir build --output-on-failure`.

Coverage: configure separately with `-DCMAKE_C_FLAGS='--coverage -O0'`; run suite then `gcov -b build-cov/euicc/CMakeFiles/euicc.dir/es10b.c.gcno build-cov/euicc/CMakeFiles/euicc.dir/euicc.c.gcno`.

## Ownership audit

All **18 production call sites** branch to `err`, fall through `exit`, and free `respbuf` on command failure:

- es10a.c: get_euicc_configured_addresses, set_default_dp_address (2).
- es10b.c: prepare_download_r, load_bound_profile_package_tx, get_euicc_challenge_r, get_euicc_info_r, authenticate_server_r, cancel_session_r, list_notification, retrieve_notifications_list, remove_notification_from_list, get_rat (10).
- es10c.c: get_profiles_info, enable_disable_delete_profile, euicc_memory_reset, get_eid, set_nickname (5).
- es10c_ex.c: get_euiccinfo2 (1).

No caller changes were needed for the new ownership contract. Header now explicitly says caller frees the response on both returns. Audit additionally found the pre-existing APDU response leak when a response callback rejects; fixed by freeing before return, exercised under LeakSanitizer.

## Gaps / readiness

- **Independent review is still required.** A delegated audit failed before completing; no review approval is claimed.
- No hardware, router, paid activation codes, SM-DP+ or provisioning operations were used. This does not attribute any historical device failure to this bug.
- Error recovery helper and transport discriminator are tested independently; complete BPP-download flow integration is not exercised. The two recovery-call lines remain uncovered.
- Allocation fault injection, every enum mapping/default, all malformed nesting/tag combinations, and branch coverage >=80% are not claimed. Normal-success PIR parser is outside this repair's scope.
- Native Linux default drivers build; Windows/OpenWrt and optional QMI/MBIM/AT driver matrices were not cross-built. Existing class_guard.c array-address compiler warnings remain.
- No merge performed. Maintainer review and CI at pushed head remain external gates.
