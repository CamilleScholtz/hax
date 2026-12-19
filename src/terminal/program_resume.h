/* SPDX-License-Identifier: MIT */
#ifndef HAX_TERMINAL_PROGRAM_RESUME_H
#define HAX_TERMINAL_PROGRAM_RESUME_H

#include <stdio.h>
#include <time.h>
#include <sys/types.h>

/* Program Resume Protocol (OSC 7577): https://www.superlogical.com/rex/docs/build/program-resume.
 * A terminal that supports it hands each pty's first process a secret in OSC7577_TOKEN; hax
 * signs reports with it so that, after the terminal restarts, the tab reopens with `hax
 * --resume=<id>` in the conversation's directory. */

/* Take OSC7577_TOKEN out of the environment, keeping a valid one for reports. Call first thing in
 * main(), before any thread or child exists, so that no command hax runs can sign reports of its
 * own. `argv0` is main()'s argv[0], which names the program in reports. */
void program_resume_init(const char *argv0);

/* Record `session_id` as the conversation to resume, in the current directory. NULL, while no
 * session file exists yet, withdraws an earlier record. Reports only from an interactive session
 * on a terminal that supplied a token. */
void program_resume_report(const char *session_id);

/* Withdraw the record on a deliberate quit, so only conversations that were cut off come back.
 * Exits by signal deliberately leave it in place. */
void program_resume_clear(void);

/* One report, as program_resume_report() and program_resume_clear() build it. `argv` NULL makes a
 * clear; `cwd` may be NULL. */
struct program_resume_report {
    pid_t pid;
    time_t time;
    const char *const *argv;
    size_t argc;
    const char *cwd;
};

/* Write the signed sequence for `report` to `out`. Returns 0, or -1 without writing when the
 * report cannot be expressed: an element with a control character, or the whole sequence over the
 * 2048 bytes every terminal accepts. A `cwd` that cannot be expressed is left out instead, so the
 * terminal falls back to the process's directory. */
int program_resume_write(FILE *out, const char *token, const struct program_resume_report *report);

/* Whether `token` has the protocol's shape: 22 to 64 of [A-Za-z0-9_-]. */
int program_resume_token_valid(const char *token);

#endif /* HAX_TERMINAL_PROGRAM_RESUME_H */
