#!/usr/bin/env python3
"""The program resume protocol (OSC 7577): the REPL records how to resume its conversation, keeps
the terminal's token from the commands it runs, and withdraws the record on a deliberate quit."""

import base64
import hashlib
import re

import harness

TOKEN = "e2e-token-0123456789abcdef"
REPORT = re.compile(rb"\x1b\]7577;([^\x1b]*):mac=([0-9a-f]{64})\x1b\\")


def reports(output: bytes) -> list[dict[str, str]]:
    """Every report in `output`, its mac checked against TOKEN, as key-value pairs."""
    found = []
    for body, mac in REPORT.findall(output):
        expected = hashlib.sha256(body + b":" + TOKEN.encode()).hexdigest().encode()
        harness.expect(mac == expected, f"report {body!r} is signed with the terminal's token")
        found.append(dict(pair.split("=", 1) for pair in body.decode().split(":")))
    return found


def decode(value: str) -> str:
    return base64.b64decode(value).decode()


def test_records_the_conversation_and_clears_on_quit() -> None:
    """Once the conversation has a session, each prompt records it; the bash tool runs without the
    token, and Ctrl-D withdraws the record."""
    term = harness.Terminal(
        """
        tool bash {"command":"echo token:${OSC7577_TOKEN-unset}"}
        end-turn

        text Done
        end-turn
        """,
        extra_env={"HAX_NO_SESSION": "0", "OSC7577_TOKEN": TOKEN},
    )
    term.wait_for("try /help")
    term.record_output()
    term.type("go")
    term.send("Enter")
    term.wait_for("Done")
    term.wait_for("token:unset")
    output = term.wait_output(b"\x1b]7577;")

    report = reports(output)[-1]
    argv = [decode(element) for element in report["argv"].split(",")]
    harness.expect(argv[0].startswith("/") and argv[0].endswith("hax"), f"program {argv[0]!r}")
    harness.expect(len(argv) == 2 and argv[1].startswith("--resume="), f"argv {argv!r}")
    harness.expect(decode(report["cwd"]) == str(term.workdir.resolve()), "the conversation's cwd")
    harness.expect("clear" not in report, "a report, not a clear")

    term.send("C-d")
    output = term.wait_output(b"clear=1")
    harness.expect(reports(output)[-1].get("clear") == "1", "a deliberate quit clears the record")
    term.wait_for("resume with: hax " + argv[1])


harness.main(globals())
