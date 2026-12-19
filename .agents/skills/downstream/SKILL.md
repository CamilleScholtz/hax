---
name: downstream
description: Use when adding, changing, or dropping fork-specific behavior, syncing with OleksandrChekhovskyi/hax, or rebuilding and installing the fork's `camille` branch.
---

# Maintaining this downstream fork

This is a personal fork of https://github.com/OleksandrChekhovskyi/hax. Each local preference
lives on its own topic branch on top of upstream, and one integration branch combines them for
building and installing. Upstream acceptance is not a requirement for local features.

This file lives on `camille-meta`. On a branch without it, read it with
`git show camille-meta:.agents/skills/downstream/SKILL.md`.

## Branches

| Branch | Holds | Based on |
| --- | --- | --- |
| `master` | An exact mirror of `upstream/master`. Never commit to it. | `upstream/master` |
| `camille-<topic>` | One preference: a small commit series, rebased as `master` moves. | `master` |
| `camille-meta` | Fork tooling only: this skill and the fork note in `AGENTS.md`. | `master` |
| `camille` | Integration: `master` plus every topic merged in. Built and installed. | regenerated |

Remotes: `upstream` is OleksandrChekhovskyi/hax, `origin` is CamilleScholtz/hax. Check with
`git remote -v` rather than assuming. `rerere` is enabled so repeated conflict resolutions
between topics are replayed when `camille` is regenerated; keep it on.

Never commit directly to `camille`. It is thrown away and rebuilt from the topics, so a fix made
there is lost; make it on the topic that owns the behavior.

## Topics

Merge order into `camille` is the order of this table. Keep it current: it is the only list.

| Branch | Intended behavior |
| --- | --- |
| `camille-meta` | This skill and the fork note in `AGENTS.md`. |
| `camille-input` | Up/Down move within the prompt's displayed rows, soft wraps included, keeping the column they started in. Only Up on the first row or Down on the last recalls history: Up lands on the recalled entry's first row and Down at its end, so holding either key keeps walking history. Ctrl-P/Ctrl-N stay direct history shortcuts. |
| `camille-bullets` | Rendered Markdown list and reflowed-table bullets are `-` instead of `•`. |
| `camille-display` | `┃` sidebars on the prompt, banner rows (keeping `hax › provider`), tool headers (`┃ bash cmd`, repeated on wrapped rows), tool output, and the picker selection; editable input repeats `┃` on wrapped and blank rows. Elided tool output uses `┇`. Tool status labels drop brackets (`bash running...`), and the transcript view tags tools as `┃ bash`. The spinner is one `•` pulsing in brightness. The ANSI theme's user accent is yellow. |
| `camille-resume` | Program resume (OSC 7577, upstream issue #86): with `OSC7577_TOKEN` set, each prompt records a signed `hax --resume=<id>` plus cwd once the session file exists; Ctrl-D clears it, signal exits keep it. `main()` unsets the token before anything runs so children never see it. |
| `camille-shift-enter` | Shift-Enter sent as `ESC[27;<mod>;13~` or `ESC[13;<mod>u` (as Rex does) inserts a newline. Same patch as the upstream PR from `shift-enter-sequences`, minus its changelog entry; drop it once upstream merges that. |

The default system prompt is upstream's; the fork carries no prompt change.

## Making a change

1. Decide which topic owns it. A new preference that is independent of the others gets a new
   `camille-<name>` branch from `master` and a row in the table above (on `camille-meta`).
   Keep topics independent: one should not need another to build or pass tests.
2. Inspect upstream's ownership boundaries and tests first. Change the module that owns the
   behavior rather than adding a parallel downstream implementation. Avoid unrelated
   formatting, renames, dependencies, and configuration switches.
3. Add regression tests at the lowest level that observes the difference, and update any e2e
   screen snapshots the change affects. Run `make tests` and `make lint` on the topic branch.
4. Do not add `CHANGELOG.md` entries on topics: every topic would touch the same lines and
   conflict in `camille`. The topics table above is the record of fork differences.
5. Commit on the topic, then regenerate `camille`.

To drop a topic, delete its row here, delete the branch, and regenerate `camille`.

## Syncing with upstream

Fetching and fast-forwarding are routine; rebasing, regenerating `camille`, and especially
pushing need the user's go-ahead for this session.

```sh
git fetch upstream origin
git switch master && git merge --ff-only upstream/master
for b in camille-meta camille-input camille-bullets camille-display camille-resume camille-shift-enter; do
    git rebase master "$b" || break
done
```

Resolve rebase conflicts on the topic by preserving its intended behavior, not by keeping a
whole local file. Check whether upstream now provides the behavior; if so, prefer upstream's
implementation and shrink or drop the topic. If upstream changes make a topic costly to keep,
explain the conflict and ask before dropping the preference or adding a larger subsystem.

After a rebase, build and test each topic on its own (`make tests`), since new upstream tests
may assume upstream's look. `camille-display` in particular owns e2e screen snapshots that use
`❯`, `▌`, `›`, `[bash]`, and `┌│└╵` gutters; new upstream scenarios need the same translation.

## Regenerating `camille`

```sh
git switch -C camille master
for b in camille-meta camille-input camille-bullets camille-display camille-resume camille-shift-enter; do
    git merge --no-ff --no-edit "$b" || break
done
make tests && make lint
```

A merge conflict between two topics means they overlap. Resolve it in the merge (rerere records
it); if the same conflict keeps costing effort, move the shared part into one topic. Then check
multiline editing, history boundaries, and the sidebars by hand in a tmux session as
described in `AGENTS.md`.

## Publishing and installing

Topics and `camille` are rewritten on every sync, so they are pushed with
`--force-with-lease`. Push only when the user asks:

```sh
git push origin master
git push --force-with-lease origin camille-meta camille-input camille-bullets camille-display camille-resume camille-shift-enter camille
```

The Homebrew formula (`camillescholtz/formulae/hax`, in the CamilleScholtz/homebrew-formulae
repo) builds `head` from `origin`'s `camille` branch. After pushing `camille`, rebuild it (Homebrew
7 dropped `reinstall --HEAD`; `--fetch-HEAD` makes `upgrade` notice the new commit):

```sh
brew upgrade --fetch-HEAD camillescholtz/formulae/hax
```
