#include "at_quirks.h"

#include <string.h>

struct at_hex_case_quirk {
    const char *model;
    int hex_case;
};

// Modems answering a bare ERROR to lowercase hexadecimal payloads in AT+CSIM/AT+CGLA and to the
// AID of AT+CCHO. A key is the model identity the modem returns for AT+CGMM (ETSI TS 127 007
// section 7.1), matched as a whole after at_model_normalize(). See docs/DEVICE-SPECIFIC-CAVEATS.md.
static const struct at_hex_case_quirk at_hex_case_quirks[] = {
    {"RG502Q-EA", AT_HEX_CASE_UPPER},
};

static int ascii_toupper(int c) {
    if (c >= 'a' && c <= 'z')
        return c - 'a' + 'A';
    return c;
}

static bool ascii_isspace(int c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\v' || c == '\f'; }

static int ascii_casecmp(const char *left, const char *right) {
    while (*left != '\0' && *right != '\0') {
        const int diff = ascii_toupper((unsigned char)*left++) - ascii_toupper((unsigned char)*right++);
        if (diff != 0)
            return diff;
    }
    return (int)(unsigned char)*left - (int)(unsigned char)*right;
}

int at_hex_case_parse(const char *value) {
    if (value == NULL)
        return -1;

    for (int hex_case = AT_HEX_CASE_LOWER; hex_case <= AT_HEX_CASE_UPPER; hex_case++) {
        if (ascii_casecmp(value, at_hex_case_name(hex_case)) == 0)
            return hex_case;
    }
    return -1;
}

const char *at_hex_case_name(int hex_case) {
    switch (hex_case) {
    case AT_HEX_CASE_LOWER:
        return "lower";
    case AT_HEX_CASE_UPPER:
        return "upper";
    default:
        return NULL;
    }
}

void at_model_normalize(char *model) {
    if (model == NULL)
        return;

    size_t end = strlen(model);
    while (end > 0 && ascii_isspace((unsigned char)model[end - 1]))
        end--;

    size_t start = 0;
    while (start < end && ascii_isspace((unsigned char)model[start]))
        start++;

    static const char prefix[] = "+CGMM:";
    const size_t prefix_len = sizeof(prefix) - 1;
    bool prefixed = end - start >= prefix_len;
    for (size_t i = 0; prefixed && i < prefix_len; i++) {
        if (ascii_toupper((unsigned char)model[start + i]) != (int)prefix[i])
            prefixed = false;
    }
    if (prefixed) {
        start += prefix_len;
        while (start < end && ascii_isspace((unsigned char)model[start]))
            start++;
    }

    if (start > 0)
        memmove(model, model + start, end - start);

    for (size_t i = 0; i < end - start; i++)
        model[i] = (char)ascii_toupper((unsigned char)model[i]);
    model[end - start] = '\0';
}

int at_hex_case_for_model(const char *model) {
    char normalized[128];
    if (model == NULL || strlen(model) >= sizeof(normalized))
        return -1;
    strcpy(normalized, model);
    at_model_normalize(normalized);

    for (size_t i = 0; i < sizeof(at_hex_case_quirks) / sizeof(at_hex_case_quirks[0]); i++) {
        if (strcmp(normalized, at_hex_case_quirks[i].model) == 0)
            return at_hex_case_quirks[i].hex_case;
    }
    return -1;
}

int at_hex_case_select(const char *env_value, const char *model, int *source) {
    int decided_by = AT_HEX_CASE_SOURCE_DEFAULT;
    int hex_case = AT_HEX_CASE_LOWER;

    const int env_hex_case = at_hex_case_parse(env_value);
    if (env_hex_case >= 0) {
        hex_case = env_hex_case;
        decided_by = AT_HEX_CASE_SOURCE_ENV;
    } else {
        const int modem_hex_case = at_hex_case_for_model(model);
        if (modem_hex_case >= 0) {
            hex_case = modem_hex_case;
            decided_by = AT_HEX_CASE_SOURCE_MODEM;
        }
    }

    if (source != NULL)
        *source = decided_by;
    return hex_case;
}
