/* The discriminator for issue #12 — compiles against BOTH trees.
 *
 * It calls only es10x_command(), which exists before and after the fix, and
 * asserts the single behavioural difference: after a mid-stream transport
 * failure, did the accumulated response survive?
 *
 *   979c6d5 (unfixed) : free(ud.resp) -> *resp == NULL, *resp_len == 0  => FAIL
 *   patched           : buffer handed back        => PASS
 *
 * No helper, no PIR parsing — just the contract, so a green here means the
 * bytes are still available to whoever wants to parse them.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <euicc/euicc.private.h>
#include <euicc/interface.h>

static int failures = 0;

static void check(const char *what, long got, long want) {
    if (got != want) {
        printf("FAIL %-46s got=%ld want=%ld\n", what, got, want);
        failures++;
    } else {
        printf("ok   %-46s %ld\n", what, got);
    }
}

/* A representative mid-stream payload. Content does not matter here: the test
 * asks only whether the bytes survive the failure, so it stays independent of
 * DER layout and of the PIR parser. */
static const unsigned char body[] = {
    0xBF, 0x37, 0x0A, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09,
};

struct fake_state { int call; };

static int f_connect(struct euicc_ctx *ctx) { (void)ctx; return 0; }
static void f_disconnect(struct euicc_ctx *ctx) { (void)ctx; }
static int f_open(struct euicc_ctx *ctx, const uint8_t *a, uint8_t l) {
    (void)ctx; (void)a; (void)l; return 1;
}
static void f_close(struct euicc_ctx *ctx, uint8_t c) { (void)ctx; (void)c; }

/* Fragment 1: body + SW 9000. Fragment 2: transport failure. */
static int f_transmit(struct euicc_ctx *ctx, uint8_t **rx, uint32_t *rx_len,
                      const uint8_t *tx, uint32_t tx_len) {
    struct fake_state *st = (struct fake_state *)ctx->apdu.interface->userdata;
    unsigned offset = (unsigned)st->call * 250;
    unsigned length = sizeof((unsigned char[600]){0}) - offset;
    if (length > 250) length = 250;
    check("APDU length", tx_len, 5 + length);
    check("STORE DATA INS", tx[1], 0xE2);
    check("fragment P1", tx[2], offset + length == 600 ? 0x91 : 0x11);
    check("fragment P2", tx[3], st->call);
    check("fragment Lc", tx[4], length);
    for (unsigned i = 0; i < length && i + 5 < tx_len; i++)
        if (tx[i + 5] != (uint8_t)((offset + i) % 251)) failures++;
    st->call++;
    if (st->call == 1) {
        /* euicc_apdu_transmit() reads the last two bytes as SW1/SW2 and
         * subtracts them, so the status word must be appended. */
        *rx_len = (uint32_t)(sizeof(body) + 2);
        *rx = malloc(sizeof(body) + 2);
        if (*rx == NULL) return -1;
        memcpy(*rx, body, sizeof(body));
        (*rx)[sizeof(body)] = 0x90;
        (*rx)[sizeof(body) + 1] = 0x00;
        return 0;
    }
    *rx = NULL;
    *rx_len = 0;
    return -1;
}

static struct euicc_apdu_interface iface = {
    .connect = f_connect,
    .disconnect = f_disconnect,
    .logic_channel_open = f_open,
    .logic_channel_close = f_close,
    .transmit = f_transmit,
    .userdata = NULL,
};

static int reject_response(struct apdu_response *response, void *userdata) {
    (void)response;
    (void)userdata;
    return -1;
}

int main(void) {
    struct euicc_ctx ctx;
    struct fake_state st = {0};
    uint8_t *resp = NULL;
    unsigned resp_len = 0;
    int rc;
    unsigned char req[600];

    memset(&ctx, 0, sizeof(ctx));
    for (unsigned i = 0; i < sizeof(req); i++) req[i] = (uint8_t)(i % 251);
    ctx.es10x_mss = 250;
    iface.userdata = &st;
    ctx.apdu.interface = &iface;
    ctx.apdu.log_fp = NULL;

    rc = es10x_command(&ctx, &resp, &resp_len, req, sizeof(req));

    printf("calls=%d rc=%d resp=%s resp_len=%u\n",
           st.call, rc, resp ? "non-NULL" : "NULL", resp_len);

    check("two advancing fragments attempted", st.call, 2);
    check("transport failure was reported", rc, -1);
    /* The regression, in one assertion. */
    check("accumulated buffer survived the error", resp != NULL, 1);
    check("accumulated length preserved", (long)resp_len, (long)sizeof(body));

    if (resp && resp_len == sizeof(body)) {
        check("accumulated bytes are intact",
              memcmp(resp, body, sizeof(body)) == 0, 1);
    } else {
        printf("FAIL %-46s (bytes unavailable to parse)\n",
               "accumulated bytes are intact");
        failures++;
    }
    free(resp);
    st.call = 0;
    check("callback failure reported", es10x_command_iter(&ctx, req, sizeof(req), reject_response, NULL), -1);
    check("callback failure stops fragments", st.call, 1);

    printf("\n%s (%d failure%s)\n", failures ? "FAILED" : "PASSED",
           failures, failures == 1 ? "" : "s");
    return failures ? 1 : 0;
}
