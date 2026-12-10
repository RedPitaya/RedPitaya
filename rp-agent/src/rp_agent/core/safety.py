"""What the server may run on a board: a constant whitelist; the schema generator only narrows it."""

from __future__ import annotations

import re

# Board tools the server calls (design 3.4/3.5). Not here on purpose: updater, overlay.sh, reboot,
# systemctl (admin, no tools in this phase), rpsa_client (a host client, only referenced).
BOARD_TOOLS = (
    "profiles", "rp-board-check", "lease",
    "rp-generate", "rp-acquire", "rp-measure", "rp-la", "rp-spectrum",
    "dio", "bode", "lcr", "monitor", "calib", "daisy_tool", "led_control",
)

# A board is an ssh alias or user@host; it must not look like an ssh option.
_BOARD_RE = re.compile(r"^[A-Za-z0-9_][A-Za-z0-9._@:%\[\]-]{0,252}$")


def check_board(board: str) -> str:
    if not isinstance(board, str) or not _BOARD_RE.match(board):
        raise ValueError(f"not a board address: {board!r} (an ssh alias or user@host)")
    return board


def check_tool(tool: str) -> str:
    if tool not in BOARD_TOOLS:
        raise ValueError(f"{tool!r} is not a tool this server runs")
    return tool
