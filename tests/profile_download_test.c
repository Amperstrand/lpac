#include <criterion/criterion.h>
#include <criterion/redirect.h>

#include <applet/profile/download.h>
#include <main.h>

#include <euicc/euicc.h>
#include <euicc/interface.h>

#include <getopt.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ENV_NO_CANCEL_ON_ERROR "LPAC_PROFILE_DOWNLOAD_NO_CANCEL_ON_ERROR"

struct fake_download {
    int cancel_session_apdus;
    int cancel_session_requests;
    int authenticate_client_fails;
};

/* An ES10x command is a 5-byte APDU header followed by the DER request, which starts with its tag. */
static int fake_apdu_transmit(struct euicc_ctx *ctx, uint8_t **rx, uint32_t *rx_len, const uint8_t *tx,
                              uint32_t tx_len) {
    static const uint8_t get_euicc_challenge[] = {0xBF, 0x2E, 0x03, 0x80, 0x01, 0xAA, 0x90, 0x00};
    static const uint8_t get_euicc_info_1[] = {0xBF, 0x20, 0x03, 0x80, 0x01, 0xBB, 0x90, 0x00};
    static const uint8_t authenticate_server[] = {0xBF, 0x39, 0x03, 0xA0, 0x01, 0x00, 0x90, 0x00};
    static const uint8_t cancel_session[] = {0xBF, 0x41, 0x05, 0xA0, 0x03, 0x80, 0x01, 0x00, 0x90, 0x00};
    const uint8_t *response;
    uint32_t response_len;
    struct fake_download *fake = ctx->userdata;

    if (tx_len < 7) {
        return -1;
    }

    switch (tx[5] << 8 | tx[6]) {
    case 0xBF2E: // GetEuiccChallenge
        response = get_euicc_challenge;
        response_len = sizeof(get_euicc_challenge);
        break;
    case 0xBF20: // GetEuiccInfo1
        response = get_euicc_info_1;
        response_len = sizeof(get_euicc_info_1);
        break;
    case 0xBF38: // AuthenticateServerRequest
        response = authenticate_server;
        response_len = sizeof(authenticate_server);
        break;
    case 0xBF41: // CancelSessionRequest
        fake->cancel_session_apdus++;
        response = cancel_session;
        response_len = sizeof(cancel_session);
        break;
    default:
        return -1;
    }

    *rx = malloc(response_len);
    if (*rx == NULL) {
        return -1;
    }
    memcpy(*rx, response, response_len);
    *rx_len = response_len;
    return 0;
}

/* The fake SM-DP+ answers InitiateAuthentication with data the eUICC side accepts. AuthenticateClient either fails
 * the way a broken transport does, or returns an empty ProfileMetadata. */
static int fake_http_transmit(struct euicc_ctx *ctx, const char *url, uint32_t *rcode, uint8_t **rx, uint32_t *rx_len,
                              const uint8_t *tx, uint32_t tx_len, const char **headers) {
    static const char initiate_authentication[] =
        "{\"header\":{\"functionExecutionStatus\":{\"status\":\"Executed-Successfully\"}},"
        "\"transactionId\":\"dGVzdA==\",\"serverSigned1\":\"MASAAgEC\",\"serverSignature1\":\"XzcCAwQ=\","
        "\"euiccCiPKIdToBeUsed\":\"BAEF\",\"serverCertificate\":\"MAMCAQE=\"}";
    static const char authenticate_client[] =
        "{\"header\":{\"functionExecutionStatus\":{\"status\":\"Executed-Successfully\"}},"
        "\"profileMetadata\":\"vyUA\",\"smdpSigned2\":\"\",\"smdpSignature2\":\"\",\"smdpCertificate\":\"\"}";
    static const char cancel_session[] =
        "{\"header\":{\"functionExecutionStatus\":{\"status\":\"Executed-Successfully\"}}}";
    const char *body;
    struct fake_download *fake = ctx->userdata;

    (void)tx;
    (void)tx_len;
    (void)headers;

    if (strstr(url, "/initiateAuthentication") != NULL) {
        body = initiate_authentication;
    } else if (strstr(url, "/authenticateClient") != NULL) {
        if (fake->authenticate_client_fails) {
            return -1;
        }
        body = authenticate_client;
    } else if (strstr(url, "/cancelSession") != NULL) {
        fake->cancel_session_requests++;
        body = cancel_session;
    } else {
        return -1;
    }

    *rx_len = (uint32_t)strlen(body);
    *rx = malloc(*rx_len);
    if (*rx == NULL) {
        return -1;
    }
    memcpy(*rx, body, *rx_len);
    *rcode = 200;
    return 0;
}

static const struct euicc_apdu_interface fake_apdu = {
    .transmit = fake_apdu_transmit,
};

static const struct euicc_http_interface fake_http = {
    .transmit = fake_http_transmit,
};

/* euicc_init() is not run here; it would reach the card. It normally sets the maximum segment size. */
static int run_download(struct fake_download *fake, char **argv) {
    int argc = 0;

    while (argv[argc] != NULL) {
        argc++;
    }

    optind = 1;
    memset(&euicc_ctx, 0, sizeof(euicc_ctx));
    euicc_ctx.apdu.interface = &fake_apdu;
    euicc_ctx.http.interface = &fake_http;
    euicc_ctx.es10x_mss = 120;
    euicc_ctx.userdata = fake;
    return applet_profile_download.main(argc, argv);
}

/* The download fails at ES9+ AuthenticateClient: after the eUICC signed the session, the first point at which a
 * cancelSession can actually be sent. */
Test(profile_download, cancel_session_follows_the_opt_in) {
    struct fake_download fake = {0};
    char *argv[] = {"download", "-s", "example.invalid", NULL};
    char *argv_preview[] = {"download", "-s", "example.invalid", "-p", NULL};
    FILE *answer;

    unsetenv(ENV_NO_CANCEL_ON_ERROR);
    fake.authenticate_client_fails = 1;
    cr_assert_eq(run_download(&fake, argv), -1);
    cr_assert_eq(fake.cancel_session_apdus, 1, "by default the eUICC is asked to cancel the session");
    cr_assert_eq(fake.cancel_session_requests, 1, "by default the SM-DP+ is asked to cancel the session");

    setenv(ENV_NO_CANCEL_ON_ERROR, "1", 1);
    memset(&fake, 0, sizeof(fake));
    fake.authenticate_client_fails = 1;
    cr_assert_eq(run_download(&fake, argv), -1);
    cr_assert_eq(fake.cancel_session_apdus, 0, "with the opt-in the eUICC must not be asked to cancel the session");
    cr_assert_eq(fake.cancel_session_requests, 0, "with the opt-in the SM-DP+ must not be asked to cancel the session");

    // A user abort leaves the static `cancelled` flag of download.c set, so it runs last.
    answer = cr_get_redirected_stdin();
    fputs("n\n", answer);
    fflush(answer);
    memset(&fake, 0, sizeof(fake));
    cr_assert_eq(run_download(&fake, argv_preview), -1);
    cr_assert_eq(fake.cancel_session_apdus, 1, "a user abort still cancels the session on the eUICC");
    cr_assert_eq(fake.cancel_session_requests, 1, "a user abort still cancels the session on the SM-DP+");
    unsetenv(ENV_NO_CANCEL_ON_ERROR);
}
