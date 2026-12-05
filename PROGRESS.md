# PR #15 repair progress

- Merged current `aiexperimentalslop` (6b2e24e); conflicts retain base's AT timeout override and provisioning-profile list gate.
- Restored CMake registration of the existing standalone PIR test and registered the accumulated-response test.
- Fake APDU discriminator now uses MSS 250, asserts header/Lc/sequence and every request byte across two distinct fragments; responses append SW 9000.
- Full native configure/build and CTest: 5/5 passing at this milestone.
- Still pending: baseline RED, atomic PIR validation, complete caller ownership audit, coverage and independent review.
- No hardware, router, paid activation code or SM-DP+ access. Synthetic tests do not establish the cause of any previous device failure.
