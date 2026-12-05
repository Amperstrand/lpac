/* Standalone regression test for issue #12 — no Criterion needed.
 *
 * The class this pins: the eUICC may legitimately return a
 * ProfileInstallationResult BEFORE a later fragment of the same STORE DATA
 * stream fails on the transport. SGP.22 v2.2 2.5.6 says the PIR is created
 * "right after the first BPP's TLV executed with error". Discarding the
 * accumulated bytes on that transport failure is what turns a real card error
 * into `unknown,unknown` — undiagnosable, and for a paid activation code,
 * unrecoverable.
 *
 * Build:  see run_pir_test.sh
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <euicc/euicc.private.h>
#include <euicc/es10b.h>

static int failures = 0;

static void check(const char *what, long got, long want) {
    if (got != want) {
        printf("FAIL %-52s got=%ld want=%ld\n", what, got, want);
        failures++;
    } else {
        printf("ok   %-52s %ld\n", what, got);
    }
}

static void reset_result(struct es10b_load_bound_profile_package_result *r) {
    r->seqNumber = 0;
    r->iccid = NULL;
    r->bppCommandId = ES10B_BPP_COMMAND_ID_UNDEFINED;
    r->errorReason = ES10B_ERROR_REASON_UNDEFINED;
}

/* PIR carrying ErrorResult(bppCommandId=LOAD_PROFILE_ELEMENTS, reason=INVALID_SIGNATURE)
 * Tags per euicc/es10b.c: outer BF37, PIRData BF27, NotificationMetadata BF2F,
 * finalResult A2, ErrorResult A1. Lengths are exact. */
static const unsigned char pir_error[] = {
    0xBF, 0x37, 0x16,
    0xBF, 0x27, 0x13,
    0xBF, 0x2F, 0x06,
          0x80, 0x01, 0x00,
          0x5A, 0x01, 0x11,
    0xA2, 0x08,
          0xA1, 0x06,
                0x80, 0x01, 0x05,
                0x81, 0x01, 0x02,
};

/* Truncated stream: no BF37 anywhere. The helper must decline. */
static const unsigned char junk[] = {0xBF, 0x2D, 0x02, 0xA0, 0x00};

/* PIR carrying SuccessResult: must not fabricate an errorReason. */
static const unsigned char pir_success[] = {
    0xBF, 0x37, 0x11,
    0xBF, 0x27, 0x0E,
    0xBF, 0x2F, 0x06,
          0x80, 0x01, 0x00,
          0x5A, 0x01, 0x11,
    0xA2, 0x03,
          0xA0, 0x01, 0x00,
};

int main(void) {
    struct es10b_load_bound_profile_package_result r;

    /* 1. The regression: an early PIR survives the transport failure. */
    reset_result(&r);
    check("early PIR is parsed", es10x_parse_pir_on_error(&r, pir_error,
                                                          sizeof(pir_error)), 0);
    check("bppCommandId recovered",
          (long)r.bppCommandId, (long)ES10B_BPP_COMMAND_ID_LOAD_PROFILE_ELEMENTS);
    check("errorReason recovered", (long)r.errorReason,
          (long)ES10B_ERROR_REASON_INVALID_SIGNATURE);
    free(r.iccid);

    /* 2. No PIR present: decline rather than invent. */
    reset_result(&r);
    check("junk buffer declines", es10x_parse_pir_on_error(&r, junk, sizeof(junk)) < 0, 1);
    check("no fabricated commandId", (long)r.bppCommandId,
          (long)ES10B_BPP_COMMAND_ID_UNDEFINED);
    check("no fabricated reason", (long)r.errorReason,
          (long)ES10B_ERROR_REASON_UNDEFINED);

    /* Duplicate singleton fields must be rejected, not decoded.
     *
     * The independent review's reproducer: a valid first command/reason
     * followed by an OVERSIZED duplicate command. The preflight validated only
     * the first occurrence, so the duplicate reached the int converter — an
     * unchecked length there is undefined behaviour — and could silently
     * override the validated value. Recovery must decline the whole PIR and
     * leave the owned result untouched. */
    {
        static const unsigned char dup_command[] = {
            0xBF, 0x37, 0x21, 0xBF, 0x27, 0x1E, 0xBF, 0x2F, 0x06,
            0x80, 0x01, 0x00, 0x5A, 0x01, 0x11,
            0xA2, 0x13, 0xA1, 0x11,
            0x80, 0x01, 0x05, 0x81, 0x01, 0x02,
            0x80, 0x09, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x05,
        };
        static const unsigned char dup_reason[] = {
            0xBF, 0x37, 0x21, 0xBF, 0x27, 0x1E, 0xBF, 0x2F, 0x06,
            0x80, 0x01, 0x00, 0x5A, 0x01, 0x11,
            0xA2, 0x13, 0xA1, 0x11,
            0x80, 0x01, 0x05, 0x81, 0x01, 0x02,
            0x81, 0x09, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x05,
        };
        reset_result(&r);
        r.seqNumber = 77;
        check("duplicate oversized command rejected",
              es10x_parse_pir_on_error(&r, dup_command, sizeof(dup_command)), -1);
        check("duplicate command preserves sequence", (long)r.seqNumber, 77);
        check("duplicate command sets no commandId",
              (long)r.bppCommandId, (long)ES10B_BPP_COMMAND_ID_UNDEFINED);
        check("duplicate command sets no reason",
              (long)r.errorReason, (long)ES10B_ERROR_REASON_UNDEFINED);

        reset_result(&r);
        r.seqNumber = 77;
        check("duplicate oversized reason rejected",
              es10x_parse_pir_on_error(&r, dup_reason, sizeof(dup_reason)), -1);
        check("duplicate reason preserves sequence", (long)r.seqNumber, 77);
        check("duplicate reason sets no reason",
              (long)r.errorReason, (long)ES10B_ERROR_REASON_UNDEFINED);
    }

    /* Every truncated prefix and malformed error child must be atomic. */
    for (unsigned n = 0; n < sizeof(pir_error); n++) {
        reset_result(&r);
        r.seqNumber = 77;
        check("truncated PIR rejected", es10x_parse_pir_on_error(&r, pir_error, n), -1);
        check("truncation preserves sequence", (long)r.seqNumber, 77);
        check("truncation preserves ICCID", r.iccid == NULL, 1);
    }
    /* Rejecting malformed input must preserve an already-owned result too. */
    reset_result(&r);
    r.iccid = malloc(4);
    memcpy(r.iccid, "old", 4);
    char *old_iccid = r.iccid;
    r.seqNumber = 77;
    r.bppCommandId = ES10B_BPP_COMMAND_ID_CONFIGURE_ISDP;
    r.errorReason = ES10B_ERROR_REASON_INVALID_SIGNATURE;
    check("existing result rejection", es10x_parse_pir_on_error(&r, junk, sizeof(junk)), -1);
    check("existing ICCID pointer preserved", r.iccid == old_iccid, 1);
    check("existing ICCID content preserved", strcmp(r.iccid, "old"), 0);
    check("existing command preserved", r.bppCommandId, ES10B_BPP_COMMAND_ID_CONFIGURE_ISDP);
    check("existing reason preserved", r.errorReason, ES10B_ERROR_REASON_INVALID_SIGNATURE);
    free(r.iccid);
    unsigned char malformed[sizeof(pir_error)];
    memcpy(malformed, pir_error, sizeof(malformed));
    malformed[sizeof(malformed) - 2] = 2; /* reason value exceeds parent */
    reset_result(&r);
    r.seqNumber = 77;
    check("malformed child rejected", es10x_parse_pir_on_error(&r, malformed, sizeof(malformed)), -1);
    check("malformed child preserves sequence", (long)r.seqNumber, 77);
    check("malformed child preserves ICCID", r.iccid == NULL, 1);
    free(r.iccid);

    /* 3. Success PIR must not become a fake error. */
    reset_result(&r);
    check("success PIR is not error recovery", es10x_parse_pir_on_error(&r, pir_success,
                                                         sizeof(pir_success)), -1);
    check("success PIR sets no error", (long)r.errorReason,
          (long)ES10B_ERROR_REASON_UNDEFINED);
    free(r.iccid);

    printf("\n%s (%d failure%s)\n", failures ? "FAILED" : "PASSED",
           failures, failures == 1 ? "" : "s");
    return failures ? 1 : 0;
}
