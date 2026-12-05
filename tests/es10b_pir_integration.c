/* Integration test for the PIR-on-error recovery in
 * es10b_load_bound_profile_package_tx() (port of Amperstrand/lpac PR #15 to the
 * release line; the test first ran inside that PR's review).
 *
 * Drives the REAL static load function through a scripted transport: the card
 * answers fragment 1 with a complete ProfileInstallationResult, then something
 * goes wrong on fragment 2. tests/es10x_accumulated_discriminator.c proves that
 * es10x_command() hands the accumulated bytes back; this proves that the load
 * function reports them.
 *
 * es10b.c is included here as a translation unit because the function is
 * static; the remaining euicc sources are compiled into the same executable by
 * CMake, so nothing is linked from libeuicc in either the shared or the static
 * build.
 */
#include "euicc/es10b.c"
#include <euicc/es10b.h>
#include <euicc/euicc.private.h>
#include <euicc/interface.h>
#include <euicc/tostr.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int t_calls;
static int t_mode;

enum { MODE_TRANSPORT_FAIL = 1, MODE_CARD_REFUSE_6A88 = 2, MODE_NOTHING = 3, MODE_DUP_REASON = 4 };

/* BF37 { BF27 { BF2F { [0] seq = 1 }, A2 { A1 { [0] cmd = 5, [1] reason = 2 } } } } */
static uint8_t pir_error[] = {
    0xBF, 0x37, 0x13, 0xBF, 0x27, 0x10, 0xBF, 0x2F, 0x03, 0x80, 0x01,
    0x01, 0xA2, 0x08, 0xA1, 0x06, 0x80, 0x01, 0x05, 0x81, 0x01, 0x02,
};

/* The same result with a SECOND reason field (0x81), oversized. The parser
 * must decline the whole thing: an unchecked duplicate once reached the int
 * converter with an undefined shift. */
static uint8_t pir_dup_reason[] = {
    0xBF, 0x37, 0x17, 0xBF, 0x27, 0x14, 0xBF, 0x2F, 0x03, 0x80, 0x01, 0x01, 0xA2,
    0x0C, 0xA1, 0x0A, 0x80, 0x01, 0x05, 0x81, 0x01, 0x02, 0x81, 0x02, 0x00, 0x00,
};

static int t_connect(struct euicc_ctx *ctx) {
    (void)ctx;
    return 0;
}
static void t_disconnect(struct euicc_ctx *ctx) { (void)ctx; }
static int t_open(struct euicc_ctx *ctx, const uint8_t *a, uint8_t l) {
    (void)ctx;
    (void)a;
    (void)l;
    return 1;
}
static void t_close(struct euicc_ctx *ctx, uint8_t c) {
    (void)ctx;
    (void)c;
}

static int t_reply(uint8_t **rx, uint32_t *rx_len, const uint8_t *body, unsigned n, uint8_t sw1, uint8_t sw2) {
    *rx = malloc(n + 2);
    if (!*rx)
        return -1;
    if (n)
        memcpy(*rx, body, n);
    (*rx)[n] = sw1;
    (*rx)[n + 1] = sw2;
    *rx_len = n + 2;
    return 0;
}

static int t_transmit(struct euicc_ctx *ctx, uint8_t **rx, uint32_t *rx_len, const uint8_t *tx, uint32_t tx_len) {
    (void)ctx;
    (void)tx;
    (void)tx_len;
    t_calls++;
    *rx = NULL;
    *rx_len = 0;
    if (t_mode == MODE_NOTHING)
        return -1;
    if (t_calls == 1) {
        return t_reply(rx, rx_len, t_mode == MODE_DUP_REASON ? pir_dup_reason : pir_error,
                       t_mode == MODE_DUP_REASON ? sizeof(pir_dup_reason) : sizeof(pir_error), 0x90, 0x00);
    }
    if (t_mode == MODE_TRANSPORT_FAIL || t_mode == MODE_DUP_REASON)
        return -1;                                   /* modem never answers */
    return t_reply(rx, rx_len, NULL, 0, 0x6A, 0x88); /* card refuses (#474 shape) */
}

static struct euicc_apdu_interface t_iface = {
    .connect = t_connect,
    .disconnect = t_disconnect,
    .logic_channel_open = t_open,
    .logic_channel_close = t_close,
    .transmit = t_transmit,
    .userdata = NULL,
};

static int t_failures;

static void t_run(const char *name, int m, int reqlen, int want_cmd, int want_reason) {
    struct euicc_ctx ctx;
    struct es10b_load_bound_profile_package_result result;
    uint8_t req[600];
    int ret;

    memset(&ctx, 0, sizeof(ctx));
    memset(req, 0x5A, sizeof(req));
    t_calls = 0;
    t_mode = m;
    ctx.es10x_mss = 250;
    ctx.apdu.interface = &t_iface;
    ctx.apdu.log_fp = NULL;

    ret = es10b_load_bound_profile_package_tx(&ctx, &result, req, reqlen);

    printf("%-48s ret=%d calls=%d cmd=%-24s reason=%-52s seq=%ld\n", name, ret, t_calls,
           euicc_bppcommandid2str(result.bppCommandId), euicc_errorreason2str(result.errorReason),
           (long)result.seqNumber);
    if (result.iccid) {
        free(result.iccid);
    }

    if (ret == 0) {
        printf("  FAIL: a failed load reported success\n");
        t_failures++;
    }
    if ((int)result.bppCommandId != want_cmd || (int)result.errorReason != want_reason) {
        printf("  FAIL: want cmd=%d reason=%d\n", want_cmd, want_reason);
        t_failures++;
    }
}

int main(void) {
    /* the command/reason these scripts encode */
    t_run("A: PIR on frag 1, transport dies on frag 2", MODE_TRANSPORT_FAIL, 600,
          ES10B_BPP_COMMAND_ID_LOAD_PROFILE_ELEMENTS, ES10B_ERROR_REASON_INVALID_SIGNATURE);
    t_run("B: PIR on frag 1, card refuses 6A88 (#474)", MODE_CARD_REFUSE_6A88, 600,
          ES10B_BPP_COMMAND_ID_LOAD_PROFILE_ELEMENTS, ES10B_ERROR_REASON_INVALID_SIGNATURE);
    t_run("C: nothing at all arrives", MODE_NOTHING, 600, ES10B_BPP_COMMAND_ID_UNDEFINED, ES10B_ERROR_REASON_UNDEFINED);
    t_run("D: PIR with a duplicate reason field", MODE_DUP_REASON, 600, ES10B_BPP_COMMAND_ID_UNDEFINED,
          ES10B_ERROR_REASON_UNDEFINED);

    printf("%s: %d failure(s)\n", t_failures ? "FAILED" : "ALL OK", t_failures);
    return t_failures ? 1 : 0;
}
