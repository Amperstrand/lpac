/* "+CME ERROR" and "+CMS ERROR" are final results: they end the command.
 *
 * Amperstrand/lpac#24. ETSI TS 127 007 defines both as equivalent to the plain
 * final result ERROR. Read as a line of data instead, the command is never
 * ended: it waits out its whole deadline and is reported as a timeout, which
 * hides the cause and makes every modem refusal look like a dead port.
 *
 * at_process_line is static, so at_cmd_unix.c is compiled INTO the test. The
 * last test goes through the real entry point with a pipe for the modem.
 */
#include <criterion/criterion.h>

#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "../driver/apdu/at_cmd_unix.c"

static struct at_userdata *modem_with(const char *wire) {
    struct at_userdata *userdata = calloc(1, sizeof(*userdata));
    userdata->fd = -1;
    memcpy(userdata->at_read_buffer, wire, strlen(wire));
    userdata->at_read_buffer_len = strlen(wire);
    return userdata;
}

/* One call, as at_expect_with_deadline makes it: a command asking for +CCHO:. */
static int next_line(struct at_userdata *userdata, char **response, int *result) {
    char line[AT_BUFFER_SIZE];
    return at_process_line(userdata, line, sizeof(line), "+CCHO:", response, result);
}

Test(at_final_result, cme_error_ends_the_command) {
    struct at_userdata *userdata = modem_with("+CME ERROR: 13\r\n");
    char *response = NULL;
    int result = 99;

    cr_expect_eq(next_line(userdata, &response, &result), 0);
    cr_expect_eq(result, -1);
    cr_expect_str_eq(userdata->last_error, "modem final result: +CME ERROR: 13");
    cr_expect_eq(userdata->at_read_buffer_len, 0);
    free(userdata);
}

Test(at_final_result, cms_error_ends_the_command) {
    struct at_userdata *userdata = modem_with("+CMS ERROR: 500\r\n");
    char *response = NULL;
    int result = 99;

    cr_expect_eq(next_line(userdata, &response, &result), 0);
    cr_expect_eq(result, -1);
    cr_expect_str_eq(userdata->last_error, "modem final result: +CMS ERROR: 500");
    free(userdata);
}

Test(at_final_result, the_data_before_the_error_is_kept) {
    struct at_userdata *userdata = modem_with("+CCHO: 1\r\n+CME ERROR: 0\r\n");
    char *response = NULL;
    int result = 99;

    cr_expect_eq(next_line(userdata, &response, &result), 1);
    cr_expect_str_eq(response, "1");
    cr_expect_eq(result, 99);
    cr_expect_eq(next_line(userdata, &response, &result), 0);
    cr_expect_eq(result, -1);
    cr_expect_str_eq(userdata->last_error, "modem final result: +CME ERROR: 0");
    free(response);
    free(userdata);
}

Test(at_final_result, a_response_that_only_contains_the_words_is_data) {
    struct at_userdata *userdata = modem_with("+CCHO: 1,\"+CME ERROR\"\r\n");
    char *response = NULL;
    int result = 99;

    cr_expect_eq(next_line(userdata, &response, &result), 1);
    cr_expect_str_eq(response, "1,\"+CME ERROR\"");
    cr_expect_eq(result, 99);
    cr_expect_str_eq(userdata->last_error, "");
    free(response);
    free(userdata);
}

Test(at_final_result, plain_error_and_ok_are_unchanged) {
    char *response = NULL;
    int result = 99;

    struct at_userdata *userdata = modem_with("ERROR\r\n");
    cr_expect_eq(next_line(userdata, &response, &result), 0);
    cr_expect_eq(result, -1);
    cr_expect_str_eq(userdata->last_error, "");
    free(userdata);

    userdata = modem_with("OK\r\n");
    result = 99;
    cr_expect_eq(next_line(userdata, &response, &result), 0);
    cr_expect_eq(result, 0);
    free(userdata);
}

Test(at_final_result, expect_returns_at_once_and_names_the_cause) {
    /* The modem has already answered: the command must not wait for its deadline. */
    const char *wire = "+CME ERROR: 13\r\n";
    int fds[2];
    cr_expect_eq(pipe(fds), 0);
    cr_expect_eq(write(fds[1], wire, strlen(wire)), (ssize_t)strlen(wire));
    close(fds[1]);

    struct at_userdata *userdata = calloc(1, sizeof(*userdata));
    userdata->fd = fds[0];
    const struct timespec start = get_current_clock(CLOCK_MONOTONIC);

    char *response = NULL;
    cr_expect_eq(at_expect_with_deadline(userdata, &response, "+CCHO:", 5000), -1);

    const struct timespec now = get_current_clock(CLOCK_MONOTONIC);
    const long elapsed_ms = (now.tv_sec - start.tv_sec) * 1000 + (now.tv_nsec - start.tv_nsec) / 1000000;
    cr_expect_lt(elapsed_ms, 1000); /* the deadline was 5000 ms */
    cr_expect_str_eq(userdata->last_error, "modem final result: +CME ERROR: 13");
    close(fds[0]);
    free(userdata);
}
