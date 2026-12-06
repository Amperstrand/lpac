#pragma once

#include <stdbool.h>

enum at_hex_case {
    AT_HEX_CASE_LOWER = 0,
    AT_HEX_CASE_UPPER = 1,
};

enum at_hex_case_source {
    AT_HEX_CASE_SOURCE_ENV = 0,
    AT_HEX_CASE_SOURCE_MODEM,
    AT_HEX_CASE_SOURCE_DEFAULT,
};

// Parses "upper" / "lower" (case-insensitive). Returns AT_HEX_CASE_* or -1.
int at_hex_case_parse(const char *value);

// Returns "upper" / "lower", or NULL for an unknown value.
const char *at_hex_case_name(int hex_case);

// In place: strips a leading "+CGMM:" prefix, trims whitespace, uppercases ASCII letters.
void at_model_normalize(char *model);

// Returns the hex case registered for the model identity reported by AT+CGMM, or -1 when the
// model has no registered quirk. The model is normalized before the lookup.
int at_hex_case_for_model(const char *model);

// Decides which hex case to use: a valid env_value overrides everything, otherwise a registered
// modem quirk applies, otherwise the default (lower). *source (optional) tells which rule decided.
int at_hex_case_select(const char *env_value, const char *model, int *source);
