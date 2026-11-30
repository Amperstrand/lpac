#include "download.h"
#include "../notification/notification_common.h"
#include "main.h"

#include <euicc/es10a.h>
#include <euicc/es10b.h>
#include <euicc/es8p.h>
#include <euicc/es9p.h>
#include <euicc/tostr.h>
#include <lpac/utils.h>

#include <ctype.h>
#include <getopt.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static const char *opt_string = "s:m:i:c:a:b:ph?";

static volatile int cancelled = 0;

#define CANCELPOINT() \
    if (cancelled) {  \
        goto err;     \
    }

#ifdef _WIN32
// https://stackoverflow.com/a/58244503
char *strsep(char **stringp, const char *__delim) {
    char *rv = *stringp;
    if (!rv)
        return rv;
    *stringp += strcspn(*stringp, __delim);
    if (**stringp)
        *(*stringp)++ = '\0';
    else
        *stringp = 0;
    return rv;
}
#endif

static bool is_strict_matching_id(const char *token) {
    const size_t n = strlen(token);
    for (size_t i = 0; i < n; i++) {
        if (isalnum(token[i]) || token[i] == '-')
            continue;
        return false;
    }
    return true;
}

static void sigint_handler(__attribute__((unused)) int x) { cancelled = 1; }

static cJSON *build_download_result_json(const struct es10b_load_bound_profile_package_result *result) {
    cJSON *jdata = cJSON_CreateObject();
    if (jdata == NULL) {
        // Memory allocation failed, return NULL to indicate error
        return NULL;
    }
    cJSON_AddNumberToObject(jdata, "seqNumber", (double)result->seqNumber);
    cJSON_AddStringOrNullToObject(jdata, "iccid", result->iccid);
    cJSON_AddStringToObject(jdata, "bppCommandId", euicc_bppcommandid2str(result->bppCommandId));
    cJSON_AddStringToObject(jdata, "errorReason", euicc_errorreason2str(result->errorReason));
    return jdata;
}

static cJSON *build_access_rules_json(const struct es8p_metadata_access_rule *rules) {
    cJSON *jrules = cJSON_CreateArray();
    const struct es8p_metadata_access_rule *rule = rules;

    if (!jrules) {
        return NULL;
    }

    while (rule) {
        cJSON *jrule = cJSON_CreateObject();
        if (!jrule) {
            cJSON_Delete(jrules);
            return NULL;
        }

        cJSON_AddStringOrNullToObject(jrule, "certificateHash", rule->certificateHash);
        cJSON_AddStringOrNullToObject(jrule, "packageName", rule->packageName);
        cJSON_AddItemToArray(jrules, jrule);

        rule = rule->next;
    }

    return jrules;
}

static int applet_main(int argc, char **argv) {
    int fret;
    const char *error_function_name = NULL;
    _cleanup_free_ char *error_detail = NULL;

    int opt;

    char *smdp = NULL;
    char *matchingId = NULL;
    char *imei = NULL;
    char *confirmation_code = NULL;
    char *activation_code = NULL;
    char *bpp_file = NULL;
    int interactive_preview = 0;

    _cleanup_(es10a_euicc_configured_addresses_free) struct es10a_euicc_configured_addresses configured_addresses = {0};
    struct es10b_load_bound_profile_package_result download_result = {0};

    cJSON *jmetadata = NULL;
    cJSON *jaccessRules = NULL;
    _cleanup_(es8p_metadata_free) struct es8p_metadata *profile_metadata = NULL;

    while ((opt = getopt(argc, argv, opt_string)) != -1) {
        switch (opt) {
        case 's':
            smdp = strdup(optarg);
            break;
        case 'm':
            matchingId = strdup(optarg);
            break;
        case 'i':
            imei = strdup(optarg);
            break;
        case 'c':
            confirmation_code = strdup(optarg);
            break;
        case 'a':
            activation_code = strdup(optarg);
            if (strncasecmp(activation_code, "LPA:", 4) == 0)
                activation_code += 4; // ignore uri scheme
            break;
        case 'b':
            bpp_file = strdup(optarg);
            break;
        case 'p':
            interactive_preview = 1;
            break;
        case 'h':
        case '?':
            printf("Usage: %s [OPTIONS]\n", argv[0]);
            printf("\t -s SM-DP+ Domain\n");
            printf("\t -m Matching ID\n");
            printf("\t -i IMEI\n");
            printf("\t -c Confirmation Code (Password)\n");
            printf("\t -a Activation Code (e.g: 'LPA:***')\n");
            printf("\t -b Bound Profile Package file (base64 or raw JSON ES9+ response)\n");
            printf("\t    Loads a CAPTURED package directly and skips ES9+ entirely.\n");
            printf("\t    Reproduces a load-stage failure offline, with no DP and no order.\n");
            printf("\t -p Interactive preview profile\n");
            printf("\t -h This help info\n");
            return -1;
        default:
            break;
        }
    }

    if (activation_code != NULL) {
        // SGP.22 v2.2.2; Page 111
        // Section: 4.1 (Activation Code)

        const char *token = NULL;
        int index = 0;

        while ((token = strsep(&activation_code, "$")) != NULL) {
            switch (index) {
            case 0: // Activation Code Format
                if (strncmp(token, "1", strlen(token)) != 0) {
                    error_function_name = "activation_code";
                    error_detail = strdup("invalid");
                    goto err;
                }
                break;
            case 1: // SM-DP+ Address
                smdp = strdup(token);
                break;
            case 2: // AC_Token or Matching ID
                matchingId = strdup(token);
                if (!is_strict_matching_id(matchingId)) {
                    error_function_name = "matching_id";
                    error_detail = strdup("invalid format, contains character not alphanumeric or dash");
                    goto err;
                }
                break;
            case 3: // SM-DP+ OID
                // ignored; this function is not implemented
                break;
            case 4: // Confirmation Code Required Flag
                if (strncmp(token, "1", strlen(token)) == 0 && confirmation_code == NULL) {
                    error_function_name = "confirmation_code";
                    error_detail = strdup("required");
                    goto err;
                }
                break;
            default:
                break;
            }
            index++;
        }
    }

    /* Offline load stage: load a CAPTURED BoundProfilePackage straight into the
     * card. Every step of the load is local (ES10b store-data over APDU), so a
     * load failure is reproducible with no SM-DP+, no network and no live
     * download order — which is the only way to debug it after an order has
     * been cancelled at the DP. (Ported from conwrt
     * patches/lpac/0001-offline-bpp-replay.patch, #890/#896.) */
    if (bpp_file != NULL) {
        FILE *fh = fopen(bpp_file, "rb");
        char *blob = NULL;
        long blob_len;
        const char *b64;

        if (fh == NULL) {
            error_function_name = "bpp_file";
            error_detail = strdup("cannot open");
            goto err;
        }
        if (fseek(fh, 0, SEEK_END) != 0 || (blob_len = ftell(fh)) < 0 || fseek(fh, 0, SEEK_SET) != 0) {
            fclose(fh);
            error_function_name = "bpp_file";
            error_detail = strdup("cannot size");
            goto err;
        }
        blob = malloc((size_t)blob_len + 1);
        if (blob == NULL || fread(blob, 1, (size_t)blob_len, fh) != (size_t)blob_len) {
            fclose(fh);
            free(blob);
            error_function_name = "bpp_file";
            error_detail = strdup("cannot read");
            goto err;
        }
        fclose(fh);
        blob[blob_len] = '\0';

        /* Accept either a bare base64 "boundProfilePackage" body or the whole
         * ES9+ JSON response captured by the relay. */
        b64 = strstr(blob, "\"boundProfilePackage\"");
        if (b64 != NULL) {
            b64 = strchr(b64, ':');
            if (b64 != NULL) {
                b64++;
                while (*b64 == ' ' || *b64 == '\t' || *b64 == '\r' || *b64 == '\n')
                    b64++;
                if (*b64 == '"') {
                    const char *end;
                    b64++;
                    end = strchr(b64, '"');
                    if (end != NULL)
                        *(char *)end = '\0';
                }
            }
        } else {
            char *p = blob;
            while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')
                p++;
            b64 = p;
        }
        if (b64 == NULL || strlen(b64) == 0) {
            free(blob);
            error_function_name = "bpp_file";
            error_detail = strdup("no boundProfilePackage found");
            goto err;
        }

        jprint_progress("es10b_load_bound_profile_package", NULL);
        if (es10b_load_bound_profile_package_r(&euicc_ctx, &download_result, b64)) {
            jprint_progress_obj("es10b_load_bound_profile_package:result", build_download_result_json(&download_result));
            {
                char buffer[256];
                snprintf(buffer, sizeof(buffer), "%s,%s",
                         euicc_bppcommandid2str(download_result.bppCommandId), euicc_errorreason2str(download_result.errorReason));
                error_function_name = "es10b_load_bound_profile_package";
                error_detail = strdup(buffer);
            }
            free(blob);
            goto err;
        }
        free(blob);
        jprint_success(build_download_result_json(&download_result));
        fret = 0;
        goto exit;
    }

    if (smdp == NULL) {
        jprint_progress("es10a_get_euicc_configured_addresses", NULL);
        if (es10a_get_euicc_configured_addresses(&euicc_ctx, &configured_addresses)) {
            error_function_name = "es10a_get_euicc_configured_addresses";
            error_detail = NULL;
            goto err;
        } else {
            smdp = configured_addresses.defaultDpAddress;
        }
    }

    if (!smdp || (strlen(smdp) == 0)) {
        error_function_name = "smdp";
        error_detail = strdup("empty");
        goto err;
    }

    signal(SIGINT, sigint_handler);

    euicc_ctx.http.server_address = smdp;

    CANCELPOINT();
    jprint_progress("es10b_get_euicc_challenge_and_info", smdp);
    if (es10b_get_euicc_challenge_and_info(&euicc_ctx)) {
        error_function_name = "es10b_get_euicc_challenge_and_info";
        error_detail = NULL;
        goto err;
    }

    CANCELPOINT();
    jprint_progress("es9p_initiate_authentication", smdp);
    if (es9p_initiate_authentication(&euicc_ctx)) {
        error_function_name = "es9p_initiate_authentication";
        error_detail = strdup(euicc_ctx.http.status.message);
        goto err;
    }

    CANCELPOINT();
    jprint_progress("es10b_authenticate_server", smdp);
    if (es10b_authenticate_server(&euicc_ctx, matchingId, imei)) {
        error_function_name = "es10b_authenticate_server";
        error_detail = NULL;
        goto err;
    }

    CANCELPOINT();
    jprint_progress("es9p_authenticate_client", smdp);
    if (es9p_authenticate_client(&euicc_ctx)) {
        error_function_name = "es9p_authenticate_client";
        error_detail = strdup(euicc_ctx.http.status.message);
        goto err;
    }

    // preview here
    if (euicc_ctx.http._internal.prepare_download_param->b64_profileMetadata) {
        CANCELPOINT();
        if (es8p_metadata_parse(&profile_metadata,
                                euicc_ctx.http._internal.prepare_download_param->b64_profileMetadata)) {
            error_function_name = "es8p_metadata_parse";
            error_detail = NULL;
            goto err;
        }

        /* SGP.22 v2.2 3.1.3 steps 7a-7c + step 8 (spec-lab E6-F3): the PPR
         * regime. PPR1 + an installed operational profile → download
         * rejection (pprNotAllowed). Other PPRs → fetch the RAT; the
         * un-modelable consent arm degrades to an explicit operator prompt
         * (this is an operator CLI, not an end-user LUI). */
        if (profile_metadata->pprIds[0] != 0 || profile_metadata->pprIds[1] != 0) {
            int ppr1 = (profile_metadata->pprIds[0] & 0x80) != 0; /* first bit of PprIds */
            if (ppr1) {
                struct es10c_profile_info_list *installed = NULL;
                int operational_installed = 0;
                if (es10c_get_profiles_info(&euicc_ctx, &installed) == 0) {
                    for (struct es10c_profile_info_list *q = installed; q; q = q->next) {
                        if (q->profileClass == ES10C_PROFILE_CLASS_OPERATIONAL) {
                            operational_installed = 1;
                            break;
                        }
                    }
                    es10c_profile_info_list_free_all(installed);
                }
                if (operational_installed) {
                    error_function_name = "ppr_not_allowed";
                    error_detail = strdup("PPR1 with an installed operational profile (SGP.22 3.1.3 step 7c)");
                    goto err;
                }
            }
            /* step 7b: fetch the RAT (the policy table) for the record */
            {
                struct es10b_rat *rat = NULL;
                if (es10b_get_rat(&euicc_ctx, &rat) == 0 && rat) {
                    fprintf(stderr, "PPR present (pprIds=%02X%02X); the card's Rules Authorisation Table governs them\n",
                            profile_metadata->pprIds[0], profile_metadata->pprIds[1]);
                }
            }
            printf("Install this profile with its Policy Rules? [y/N] ");
            fflush(stdout);
            int c = getchar();
            if (c != 'y' && c != 'Y') {
                error_function_name = "cancelled";
                error_detail = NULL;
                cancelled = 1;
                goto err;
            }
        }

        jmetadata = cJSON_CreateObject();

        cJSON_AddStringOrNullToObject(jmetadata, "iccid", profile_metadata->iccid);
        cJSON_AddStringOrNullToObject(jmetadata, "serviceProviderName", profile_metadata->serviceProviderName);
        cJSON_AddStringOrNullToObject(jmetadata, "profileName", profile_metadata->profileName);
        cJSON_AddStringOrNullToObject(jmetadata, "iconType", euicc_icontype2str(profile_metadata->iconType));
        cJSON_AddStringOrNullToObject(jmetadata, "icon", profile_metadata->icon);
        cJSON_AddStringOrNullToObject(jmetadata, "profileClass",
                                      euicc_profileclass2str(profile_metadata->profileClass));
        if (profile_metadata->accessRules) {
            jaccessRules = build_access_rules_json(profile_metadata->accessRules);
            if (jaccessRules) {
                cJSON_AddItemToObject(jmetadata, "accessRules", jaccessRules);
                jaccessRules = NULL;
            }
        }

        jprint_progress_obj("es8p_metadata_parse", jmetadata);

        if (interactive_preview) {
            int c;
            jprint_progress("preview", "y/n");
            c = getchar();
            if (c != 'y' && c != 'Y') {
                cancelled = 1;
            }
        }
    }

    CANCELPOINT();
    jprint_progress("es10b_prepare_download", smdp);
    if (es10b_prepare_download(&euicc_ctx, confirmation_code)) {
        error_function_name = "es10b_prepare_download";
        error_detail = NULL;
        goto err;
    }

    CANCELPOINT();
    jprint_progress("es9p_get_bound_profile_package", smdp);
    if (es9p_get_bound_profile_package(&euicc_ctx)) {
        error_function_name = "es9p_get_bound_profile_package";
        error_detail = strdup(euicc_ctx.http.status.message);
        goto err;
    }

    CANCELPOINT();
    jprint_progress("es10b_load_bound_profile_package", smdp);
    if (es10b_load_bound_profile_package(&euicc_ctx, &download_result)) {
        jprint_progress_obj("es10b_load_bound_profile_package:result", build_download_result_json(&download_result));

        char buffer[256];

        snprintf(buffer, sizeof(buffer), "%s,%s", euicc_bppcommandid2str(download_result.bppCommandId),
                 euicc_errorreason2str(download_result.errorReason));
        error_function_name = "es10b_load_bound_profile_package";
        error_detail = strdup(buffer);

        goto err;
    }

    jprint_success(build_download_result_json(&download_result));

    /* SGP.22 v2.2 §3.1.3.3 steps 7-12 (spec-lab E6-F2): after a successful
     * install, the LPA SHALL deliver the Profile Installation Result —
     * ES9+.HandleNotification, then ES10b.RemoveNotificationFromList once
     * the SM-DP+ has acknowledged. The pair was previously reachable only
     * via the separate "notification process" command. */
    {
        _cleanup_es10b_notification_metadata_list_ struct es10b_notification_metadata_list *notifications = NULL,
                                                                                                   *rptr = NULL;
        jprint_progress("es10b_list_notification", smdp);
        if (es10b_list_notification(&euicc_ctx, &notifications) == 0) {
            rptr = notifications;
            while (rptr) {
                _cleanup_(es10b_pending_notification_free) struct es10b_pending_notification notification = {0};
                char str_seq[11];
                int keep = 0;
                snprintf(str_seq, sizeof(str_seq), "%u", (uint32_t)rptr->seqNumber);

                if (es10b_retrieve_notifications_list(&euicc_ctx, &notification, rptr->seqNumber) == 0 &&
                    notification.notificationAddress) {
                    char *addr = notification_strstrip(notification.notificationAddress);
                    if (addr && *addr) {
                        const char *saved = euicc_ctx.http.server_address;
                        euicc_ctx.http.server_address = addr;
                        if (es9p_handle_notification(&euicc_ctx, notification.b64_PendingNotification) == 0) {
                            if (es10b_remove_notification_from_list(&euicc_ctx, rptr->seqNumber) == 0) {
                                keep = 1; /* delivered + removed */
                            }
                        }
                        euicc_ctx.http.server_address = saved;
                    }
                }
                if (!keep) {
                    fprintf(stderr, "notification %s not delivered (will remain on the card; process manually)\n", str_seq);
                }
                rptr = rptr->next;
            }
        }
    }

    fret = 0;
    goto exit;

err:
    fret = -1;
    /* THE CONVERGED CANCEL POLICY (both lines' lessons):
     * 1. Only the USER's own rejection cancels the DP order (SGP.22 §3.1.3.1
     *    steps 8-10: cancelSession is TERMINAL for the matching ID — a
     *    tooling/transport failure must NOT destroy the order. Incidents:
     *    conwrt #896, a load failure auto-cancelled a paid order; the
     *    2026-11-29 live refusals proved the preserve path).
     * 2. WHEN the user rejects, the reason carries the failure class
     *    (spec-lab E5-F1, Table 33): endUserRejection(0) for the user's
     *    own Ctrl-C rejection, loadBppExecutionError(5) when the user
     *    aborted after a failed BPP install — never a bare 0 for every
     *    failure as the old code sent. */
    if (cancelled && bpp_file == NULL) {
        enum es10b_cancel_session_reason reason = ES10B_CANCEL_SESSION_REASON_ENDUSERREJECTION;
        if (error_function_name && strcmp(error_function_name, "es10b_load_bound_profile_package") == 0) {
            reason = ES10B_CANCEL_SESSION_REASON_LOADBPPEXECUTIONERROR;
        }
        jprint_progress("es10b_cancel_session", smdp);
        es10b_cancel_session(&euicc_ctx, reason);
        jprint_progress("es9p_cancel_session", smdp);
        es9p_cancel_session(&euicc_ctx);
    } else {
        /* An error path must not destroy the order; offline replay (-b) has
         * no session to cancel at all. */
        jprint_progress("no_cancel_on_error_order_preserved", smdp);
    }
    if (!cancelled) {
        jprint_error(error_function_name, error_detail);
    } else {
        jprint_error("cancelled", NULL);
    }
exit:
    euicc_http_cleanup(&euicc_ctx);
    return fret;
}

struct applet_entry applet_profile_download = {
    .name = "download",
    .main = applet_main,
};
