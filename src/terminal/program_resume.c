/* SPDX-License-Identifier: MIT */
#include "terminal/program_resume.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "buf.h"
#include "xalloc.h"
#include "terminal/ansi.h"
#include "text/base64.h"
#include "text/sha256.h"
#include "text/utf8.h"

#define TOKEN_ENV        "OSC7577_TOKEN"
#define TOKEN_MIN_LEN    22
#define TOKEN_MAX_LEN    64
#define SEQUENCE_MAX_LEN 2048
#define SEQUENCE_PREFIX  ANSI_ESC "]7577;"
#define DEFAULT_PROGRAM  "hax"
#define RESUME_FLAG      "--resume="
#define MAC_KEY          ":mac="
#define MAC_HEX_LEN      (2 * SHA256_DIGEST_LEN)

/* Main-thread state; an empty token means reports are off. */
static char token[TOKEN_MAX_LEN + 1];
static char *program;
static int reported;

int program_resume_token_valid(const char *candidate)
{
    size_t len = candidate ? strlen(candidate) : 0;
    if (len < TOKEN_MIN_LEN || len > TOKEN_MAX_LEN)
        return 0;
    for (size_t i = 0; i < len; i++) {
        char c = candidate[i];
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
              c == '_' || c == '-'))
            return 0;
    }
    return 1;
}

/* The protocol looks a bare name up on PATH and wants any other name absolute. */
static char *program_name(const char *argv0)
{
    if (!argv0 || !*argv0 || *argv0 == '-' || strchr(argv0, '\\'))
        return xstrdup(DEFAULT_PROGRAM);
    if (!strchr(argv0, '/'))
        return xstrdup(argv0);
    char *absolute = realpath(argv0, NULL);
    return absolute ? absolute : xstrdup(DEFAULT_PROGRAM);
}

void program_resume_init(const char *argv0)
{
    const char *value = getenv(TOKEN_ENV);
    if (program_resume_token_valid(value)) {
        memcpy(token, value, strlen(value) + 1);
        free(program);
        program = program_name(argv0);
    }
    /* Removed even when malformed: a child has no use for it either way. */
    unsetenv(TOKEN_ENV);
}

/* UTF-8 with no C0, DEL, or C1 control: the only text the protocol carries. */
static int text_expressible(const char *text)
{
    size_t len = strlen(text);
    if (!utf8_is_valid(text, len))
        return 0;
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)text[i];
        if (c < 0x20 || c == 0x7f)
            return 0;
        /* U+0080..U+009F encode as C2 80..C2 9F. */
        if (c == 0xc2 && i + 1 < len && (unsigned char)text[i + 1] <= 0x9f)
            return 0;
    }
    return 1;
}

static void append_base64(struct buf *body, const char *text)
{
    char *encoded = base64_encode(text, strlen(text), NULL);
    buf_append_str(body, encoded);
    free(encoded);
}

static void append_mac(struct buf *body, const char *secret)
{
    struct buf preimage;
    buf_init(&preimage);
    buf_append(&preimage, body->data, body->len);
    buf_append_str(&preimage, ":");
    buf_append_str(&preimage, secret);
    unsigned char digest[SHA256_DIGEST_LEN];
    sha256(preimage.data, preimage.len, digest);
    /* The preimage holds the secret. */
    memset(preimage.data, 0, preimage.len);
    buf_free(&preimage);

    static const char HEX[] = "0123456789abcdef";
    char hex[MAC_HEX_LEN];
    for (size_t i = 0; i < SHA256_DIGEST_LEN; i++) {
        hex[2 * i] = HEX[digest[i] >> 4];
        hex[2 * i + 1] = HEX[digest[i] & 0xf];
    }
    buf_append_str(body, MAC_KEY);
    buf_append(body, hex, sizeof(hex));
}

static size_t sequence_len(size_t body_len)
{
    return strlen(SEQUENCE_PREFIX) + body_len + strlen(MAC_KEY) + MAC_HEX_LEN +
           strlen(ANSI_STRING_TERMINATOR);
}

/* The body up to its mac, or NULL when it cannot be expressed; `with_cwd` adds the cwd key. */
static char *build_body(const struct program_resume_report *report, int with_cwd)
{
    char *head = xasprintf("pid=%ld:time=%lld", (long)report->pid, (long long)report->time);
    struct buf body;
    buf_init(&body);
    buf_append_str(&body, head);
    free(head);

    if (!report->argv) {
        buf_append_str(&body, ":clear=1");
        return buf_steal(&body);
    }
    buf_append_str(&body, ":argv=");
    for (size_t i = 0; i < report->argc; i++) {
        const char *element = report->argv[i];
        if (!text_expressible(element) || (i == 0 && !*element)) {
            buf_free(&body);
            return NULL;
        }
        if (i > 0)
            buf_append_str(&body, ",");
        append_base64(&body, element);
    }
    if (with_cwd) {
        buf_append_str(&body, ":cwd=");
        append_base64(&body, report->cwd);
    }
    return buf_steal(&body);
}

int program_resume_write(FILE *out, const char *secret, const struct program_resume_report *report)
{
    if (report->argv && report->argc == 0)
        return -1;
    int with_cwd =
        report->argv && report->cwd && report->cwd[0] == '/' && text_expressible(report->cwd);
    char *body = build_body(report, with_cwd);
    if (body && with_cwd && sequence_len(strlen(body)) > SEQUENCE_MAX_LEN) {
        free(body);
        body = build_body(report, 0);
    }
    if (!body || sequence_len(strlen(body)) > SEQUENCE_MAX_LEN) {
        free(body);
        return -1;
    }

    struct buf signed_body;
    buf_init(&signed_body);
    buf_append_str(&signed_body, body);
    free(body);
    append_mac(&signed_body, secret);
    fputs(SEQUENCE_PREFIX, out);
    fwrite(signed_body.data, 1, signed_body.len, out);
    fputs(ANSI_STRING_TERMINATOR, out);
    buf_free(&signed_body);
    return 0;
}

static int reports_enabled(void)
{
    return token[0] && isatty(STDIN_FILENO) && isatty(STDOUT_FILENO);
}

static void send_report(const struct program_resume_report *report)
{
    if (program_resume_write(stdout, token, report) == 0)
        fflush(stdout);
}

static void send_clear(void)
{
    struct program_resume_report report = {.pid = getpid(), .time = time(NULL)};
    send_report(&report);
    reported = 0;
}

void program_resume_report(const char *session_id)
{
    if (!reports_enabled())
        return;
    if (!session_id) {
        if (reported)
            send_clear();
        return;
    }

    char *flag = xasprintf(RESUME_FLAG "%s", session_id);
    const char *argv[] = {program, flag};
    char *cwd = getcwd(NULL, 0);
    struct program_resume_report report = {
        .pid = getpid(),
        .time = time(NULL),
        .argv = argv,
        .argc = sizeof(argv) / sizeof(argv[0]),
        .cwd = cwd,
    };
    if (program_resume_write(stdout, token, &report) == 0) {
        fflush(stdout);
        reported = 1;
    } else if (reported) {
        /* A command that cannot be reported must not leave the previous one standing. */
        send_clear();
    }
    free(cwd);
    free(flag);
}

void program_resume_clear(void)
{
    if (reported && reports_enabled())
        send_clear();
}
