#include <criterion/criterion.h>

#include "at_quirks.h"

#include <string.h>

Test(at_quirks, hex_case_parse_accepts_both_values_in_any_case) {
    cr_assert_eq(at_hex_case_parse("upper"), AT_HEX_CASE_UPPER);
    cr_assert_eq(at_hex_case_parse("UPPER"), AT_HEX_CASE_UPPER);
    cr_assert_eq(at_hex_case_parse("Upper"), AT_HEX_CASE_UPPER);
    cr_assert_eq(at_hex_case_parse("lower"), AT_HEX_CASE_LOWER);
    cr_assert_eq(at_hex_case_parse("LOWER"), AT_HEX_CASE_LOWER);
    cr_assert_eq(at_hex_case_parse("Lower"), AT_HEX_CASE_LOWER);
}

Test(at_quirks, hex_case_parse_rejects_unknown_values) {
    cr_assert_eq(at_hex_case_parse("uppercase"), -1);
    cr_assert_eq(at_hex_case_parse("0"), -1);
    cr_assert_eq(at_hex_case_parse(""), -1);
    cr_assert_eq(at_hex_case_parse(NULL), -1);
}

Test(at_quirks, hex_case_name_round_trips) {
    cr_assert_str_eq(at_hex_case_name(AT_HEX_CASE_LOWER), "lower");
    cr_assert_str_eq(at_hex_case_name(AT_HEX_CASE_UPPER), "upper");
    cr_assert_null(at_hex_case_name(-1));
}

Test(at_quirks, model_normalize_strips_prefix_whitespace_and_case) {
    char prefixed[] = "  +cgmm: rg502q-ea \t\r\n";
    at_model_normalize(prefixed);
    cr_assert_str_eq(prefixed, "RG502Q-EA");

    char bare[] = "\tRG502Q-EA\r";
    at_model_normalize(bare);
    cr_assert_str_eq(bare, "RG502Q-EA");

    char glued[] = "+CGMM:RG502Q-EA";
    at_model_normalize(glued);
    cr_assert_str_eq(glued, "RG502Q-EA");
}

Test(at_quirks, model_normalize_keeps_non_prefix_text) {
    char lookalike[] = "+cgmx rg502q-ea";
    at_model_normalize(lookalike);
    cr_assert_str_eq(lookalike, "+CGMX RG502Q-EA");
}

Test(at_quirks, model_normalize_handles_empty_and_blank_input) {
    char empty[] = "";
    at_model_normalize(empty);
    cr_assert_str_eq(empty, "");

    char blank[] = "  +CGMM: \t";
    at_model_normalize(blank);
    cr_assert_str_eq(blank, "");
}

Test(at_quirks, hex_case_for_model_matches_registered_model_as_a_whole) {
    cr_assert_eq(at_hex_case_for_model("RG502Q-EA"), AT_HEX_CASE_UPPER);
    cr_assert_eq(at_hex_case_for_model("rg502q-ea"), AT_HEX_CASE_UPPER);
    cr_assert_eq(at_hex_case_for_model(" +CGMM: RG502Q-EA "), AT_HEX_CASE_UPPER);

    cr_assert_eq(at_hex_case_for_model("RG502Q-NA"), -1);
    cr_assert_eq(at_hex_case_for_model("RG502Q-EAX"), -1);
    cr_assert_eq(at_hex_case_for_model("EM7565"), -1);
    cr_assert_eq(at_hex_case_for_model(""), -1);
    cr_assert_eq(at_hex_case_for_model(NULL), -1);
}

Test(at_quirks, select_lets_env_override_modem_quirk) {
    int source = AT_HEX_CASE_SOURCE_DEFAULT;

    cr_assert_eq(at_hex_case_select("lower", "RG502Q-EA", &source), AT_HEX_CASE_LOWER);
    cr_assert_eq(source, AT_HEX_CASE_SOURCE_ENV);

    cr_assert_eq(at_hex_case_select("UPPER", "unknown-model", &source), AT_HEX_CASE_UPPER);
    cr_assert_eq(source, AT_HEX_CASE_SOURCE_ENV);
}

Test(at_quirks, select_falls_back_to_quirk_then_default) {
    int source = AT_HEX_CASE_SOURCE_DEFAULT;

    cr_assert_eq(at_hex_case_select(NULL, "RG502Q-EA", &source), AT_HEX_CASE_UPPER);
    cr_assert_eq(source, AT_HEX_CASE_SOURCE_MODEM);

    cr_assert_eq(at_hex_case_select(NULL, "EM7565", &source), AT_HEX_CASE_LOWER);
    cr_assert_eq(source, AT_HEX_CASE_SOURCE_DEFAULT);

    cr_assert_eq(at_hex_case_select(NULL, NULL, NULL), AT_HEX_CASE_LOWER);
}
