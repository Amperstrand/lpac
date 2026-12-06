#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "at_helpers.h"
#include "at_quirks.h"

#include <lpac/utils.h>
#include <unistd.h>

inline void at_warning_message(void) {
    static char *message =
        "WARNING: AT driver is for demo purposes only.\n"
        "WARNING: AT driver strictly complies with \"ETSI TS 127 007\" specification.\n"
        "WARNING: Some operations (e.g: download, delete, etc.), may fail due to insufficient response time.\n";

    if (isatty(fileno(stdin))) {
        fprintf(stderr, "\033[0;31m%s\033[0m", message);
    } else {
        fprintf(stderr, "%s", message);
    }
}

// ETSI TS 127 007 defines the APDU payloads of AT+CSIM/AT+CGLA (and the AID of
// AT+CCHO) as "hexadecimal character format; refer +CSCS", and its "HEX" TE
// character set is defined — and every example given ("00 to FF", "032FE6") —
// with uppercase digits only. Most modems accept either case, but some modems
// (e.g. Sierra EM7565, Foxconn T99W696, Quectel RG502Q-EA) reject lowercase
// payloads with a bare ERROR. See docs/DEVICE-SPECIFIC-CAVEATS.md.
//
// LPAC_APDU_AT_HEX decides the case; when it is not set, the model identity
// reported by the modem (AT+CGMM) is looked up in the quirk table, and modems
// without a registered quirk get the lowercase form.
static char *at_model_query(struct at_userdata *userdata) {
    char *model = NULL;

    at_emit_command(userdata, "AT+CGMM");
    // An empty prefix makes at_expect() keep the last line before OK, so both response shapes
    // allowed by ETSI TS 127 007 ("<model>" and "+CGMM: <model>") are captured.
    if (at_expect(userdata, &model, "") != 0 || model == NULL)
        return NULL;

    at_model_normalize(model);
    if (model[0] == '\0') {
        free(model);
        return NULL;
    }
    return model;
}

void at_hex_case_resolve(struct at_userdata *userdata) {
    const char *env_value = getenv(ENV_AT_HEX);
    if (env_value != NULL && env_value[0] != '\0' && at_hex_case_parse(env_value) < 0) {
        fprintf(stderr, "WARNING: Invalid value '%s' for environment variable '%s', falling back to default\n",
                env_value, ENV_AT_HEX);
        env_value = NULL;
    }

    // The modem is only asked when the user did not decide.
    _cleanup_free_ char *model = NULL;
    if (at_hex_case_parse(env_value) < 0)
        model = at_model_query(userdata);

    int source = AT_HEX_CASE_SOURCE_DEFAULT;
    userdata->hex_case = at_hex_case_select(env_value, model, &source);

    if (getenv_or_default(ENV_AT_DEBUG, (bool)false)) {
        const char *reason = "default";
        if (source == AT_HEX_CASE_SOURCE_ENV)
            reason = ENV_AT_HEX;
        else if (source == AT_HEX_CASE_SOURCE_MODEM)
            reason = "quirk";

        char line[256];
        snprintf(line, sizeof(line), "hex payload case: %s (%s, model %s)", at_hex_case_name(userdata->hex_case),
                 reason, model != NULL ? model : "unknown");
        AT_DEBUG("HEX", line);
    }
}

void at_apply_hex_case(struct at_userdata *userdata, char *hex) {
    if (userdata->hex_case != AT_HEX_CASE_UPPER)
        return;

    for (char *p = hex; *p != '\0'; p++) {
        if (*p >= 'a' && *p <= 'f') {
            *p = (char)toupper((unsigned char)*p);
        }
    }
}

char *at_channel_get(struct at_userdata *userdata, const int index) {
    if (index <= 0 || index > AT_MAX_LOGICAL_CHANNELS)
        return NULL;

    char **channels = userdata->channels;
    return channels[index];
}

int at_channel_set(struct at_userdata *userdata, const int index, const char *identifier) {
    if (index <= 0 || index > AT_MAX_LOGICAL_CHANNELS)
        return -1;

    char **channels = userdata->channels;

    if (channels[index]) {
        free(channels[index]);
    }

    channels[index] = identifier ? strdup(identifier) : NULL;
    return 0;
}

int at_channel_next_id(struct at_userdata *userdata) {
    int index = 1;
    char **channels = userdata->channels;

    while (index <= AT_MAX_LOGICAL_CHANNELS && channels[index] != NULL)
        index++;

    if (index > AT_MAX_LOGICAL_CHANNELS)
        return -1;

    return index;
}

int at_emit_command(struct at_userdata *userdata, const char *fmt, ...) {
    va_list args, args_length;
    va_start(args, fmt);

    va_copy(args_length, args);
    const int n = vsnprintf(NULL, 0, fmt, args_length);
    va_end(args_length);

    _cleanup_free_ char *formatted = calloc(n + 2 /* CR+LF */ + 1, 1);
    if (formatted == NULL) {
        va_end(args);
        return -1;
    }

    vsnprintf(formatted, n + 1, fmt, args);
    va_end(args);

    formatted[n + 0] = '\r'; // CR
    formatted[n + 1] = '\n'; // LF
    formatted[n + 2] = '\0'; // NUL

    AT_DEBUG_TX(formatted);

    int ret = at_write_command(userdata, formatted);
    return ret;
}
