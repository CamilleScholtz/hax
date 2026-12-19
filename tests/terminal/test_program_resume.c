/* SPDX-License-Identifier: MIT */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "harness.h"
#include "terminal/program_resume.h"

/* The protocol's published test token and examples. */
#define TOKEN        "dummy-token-replace-me"
#define PID          74877
#define TIME         1795543200
#define REPORT(body) "\x1b]7577;" body "\x1b\\"

/* Returns the bytes written, or NULL when the write was refused; *result receives its return. */
static char *write_report(const struct program_resume_report *report, int *result)
{
    char *written = NULL;
    size_t written_len = 0;
    FILE *out = open_memstream(&written, &written_len);
    EXPECT(out != NULL);
    *result = program_resume_write(out, TOKEN, report);
    EXPECT(fclose(out) == 0);
    return written;
}

static void expect_report(const struct program_resume_report *report, const char *want)
{
    int result = 0;
    char *written = write_report(report, &result);
    EXPECT(result == 0);
    EXPECT_STR_EQ(written, want);
    free(written);
}

static void expect_refused(const struct program_resume_report *report)
{
    int result = 0;
    char *written = write_report(report, &result);
    EXPECT(result == -1);
    EXPECT_STR_EQ(written, "");
    free(written);
}

static void test_signs_the_published_examples(void)
{
    const char *lazygit[] = {"lazygit"};
    struct program_resume_report with_cwd = {
        .pid = PID, .time = TIME, .argv = lazygit, .argc = 1, .cwd = "/home/user/src/project"};
    expect_report(&with_cwd,
                  REPORT("pid=74877:time=1795543200:argv=bGF6eWdpdA==:cwd="
                         "L2hvbWUvdXNlci9zcmMvcHJvamVjdA==:mac="
                         "35cb909805c380336efd3689a125acc774a9dec8422a1d21492ebec06ca758e1"));

    const char *nvim[] = {"nvim", "-S", "/home/user/.local/state/nvim/sessions/8f2c1d.vim"};
    struct program_resume_report elements = {.pid = PID, .time = TIME, .argv = nvim, .argc = 3};
    expect_report(&elements,
                  REPORT("pid=74877:time=1795543200:argv=bnZpbQ==,LVM=,"
                         "L2hvbWUvdXNlci8ubG9jYWwvc3RhdGUvbnZpbS9zZXNzaW9ucy84ZjJjMWQudmlt:mac="
                         "9dbb99bfb856749a87563839d7ce9062818d78cf25909db93f309e0cd3b1909b"));

    struct program_resume_report clear = {.pid = PID, .time = TIME};
    expect_report(&clear,
                  REPORT("pid=74877:time=1795543200:clear=1:mac="
                         "c30603369f98fef581a4098be889175b0c74f0641e49f8b25f4326cb38f97c93"));
}

static void test_leaves_out_a_cwd_it_cannot_express(void)
{
    const char *argv[] = {"lazygit"};
    const char *const unexpressible[] = {"project", "/home/user/new\nline", "/home/\xc2\x85user"};
    for (size_t i = 0; i < sizeof(unexpressible) / sizeof(unexpressible[0]); i++) {
        struct program_resume_report report = {
            .pid = PID, .time = TIME, .argv = argv, .argc = 1, .cwd = unexpressible[i]};
        int result = 0;
        char *written = write_report(&report, &result);
        EXPECT(result == 0);
        EXPECT(strstr(written, ":argv=bGF6eWdpdA==:mac=") != NULL);
        free(written);
    }

    char long_cwd[1600];
    long_cwd[0] = '/';
    memset(long_cwd + 1, 'd', sizeof(long_cwd) - 2);
    long_cwd[sizeof(long_cwd) - 1] = '\0';
    struct program_resume_report report = {
        .pid = PID, .time = TIME, .argv = argv, .argc = 1, .cwd = long_cwd};
    int result = 0;
    char *written = write_report(&report, &result);
    EXPECT(result == 0);
    EXPECT(strstr(written, ":cwd=") == NULL);
    EXPECT(strlen(written) <= 2048);
    free(written);
}

static void test_refuses_argv_it_cannot_express(void)
{
    const char *control[] = {"hax", "--resume=a\tb"};
    struct program_resume_report report = {.pid = PID, .time = TIME, .argv = control, .argc = 2};
    expect_refused(&report);

    const char *empty_program[] = {""};
    report =
        (struct program_resume_report){.pid = PID, .time = TIME, .argv = empty_program, .argc = 1};
    expect_refused(&report);

    report = (struct program_resume_report){.pid = PID, .time = TIME, .argv = control, .argc = 0};
    expect_refused(&report);

    char huge[1600];
    memset(huge, 'x', sizeof(huge) - 1);
    huge[sizeof(huge) - 1] = '\0';
    const char *too_long[] = {"hax", huge};
    report = (struct program_resume_report){.pid = PID, .time = TIME, .argv = too_long, .argc = 2};
    expect_refused(&report);
}

static void test_token_shape(void)
{
    EXPECT(program_resume_token_valid(TOKEN));
    EXPECT(program_resume_token_valid("abcdefghijklmnopqrstuv"));
    EXPECT(!program_resume_token_valid("abcdefghijklmnopqrstu"));
    EXPECT(!program_resume_token_valid("abcdefghijklmnopqrstu!"));
    EXPECT(!program_resume_token_valid(""));
    EXPECT(!program_resume_token_valid(NULL));
    char longest[66];
    memset(longest, 'a', 64);
    longest[64] = '\0';
    EXPECT(program_resume_token_valid(longest));
    longest[64] = 'a';
    longest[65] = '\0';
    EXPECT(!program_resume_token_valid(longest));
}

/* Children inherit the process environment, so removing it here keeps it from every command. */
static void test_init_takes_the_token_out_of_the_environment(void)
{
    setenv("OSC7577_TOKEN", TOKEN, 1);
    program_resume_init("hax");
    EXPECT(getenv("OSC7577_TOKEN") == NULL);

    setenv("OSC7577_TOKEN", "short", 1);
    program_resume_init("hax");
    EXPECT(getenv("OSC7577_TOKEN") == NULL);
}

int main(void)
{
    test_signs_the_published_examples();
    test_leaves_out_a_cwd_it_cannot_express();
    test_refuses_argv_it_cannot_express();
    test_token_shape();
    test_init_takes_the_token_out_of_the_environment();
    T_REPORT();
}
