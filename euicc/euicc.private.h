#pragma once

#include "euicc.h"
#include "interface.private.h"

int es10x_command_iter(struct euicc_ctx *ctx, const uint8_t *der_req, unsigned req_len,
                       int (*callback)(struct apdu_response *response, void *userdata), void *userdata);
/* On success AND failure, *resp is caller-owned (free it); *resp_len is
 * the number of accumulated bytes, which may be an incomplete DER stream. */
int es10x_command(struct euicc_ctx *ctx, uint8_t **resp, unsigned *resp_len, const uint8_t *der_req, unsigned req_len);

/* Best-effort parse of a ProfileInstallationResult that arrived before a
 * transport failure, so a real card error is reported instead of
 * `unknown,unknown`. Exposed for tests. */
struct es10b_load_bound_profile_package_result;
int es10x_parse_pir_on_error(struct es10b_load_bound_profile_package_result *result,
                             const uint8_t *respbuf, unsigned resplen);
