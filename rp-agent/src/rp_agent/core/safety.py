"""What the server may run on a board: a constant whitelist, plus the tools of the extensions the
user loaded (core/extensions.py); the schema generator only narrows it."""

from __future__ import annotations

import re

# Board tools the server calls (design 3.4/3.5). Not here on purpose: updater, overlay.sh, reboot,
# systemctl (admin, no tools in this phase), rpsa_client (a host client, only referenced).
BOARD_TOOLS = (
    "profiles", "rp-board-check", "lease",
    "rp-generate", "rp-acquire", "rp-measure", "rp-la", "rp-spectrum",
    "dio", "bode", "lcr", "monitor", "calib", "daisy_tool", "led_control",
)

# Tools of the loaded extensions (set once at start by add_tools).
_EXTRA_TOOLS: list[str] = []


def board_tools() -> tuple[str, ...]:
    return BOARD_TOOLS + tuple(_EXTRA_TOOLS)


def add_tools(tools) -> None:
    for t in tools:
        if t not in BOARD_TOOLS and t not in _EXTRA_TOOLS:
            _EXTRA_TOOLS.append(t)


def clear_extra_tools() -> None:
    """Tests: forget the extension tools."""
    _EXTRA_TOOLS.clear()


# A board is an ssh alias or user@host; it must not look like an ssh option.
_BOARD_RE = re.compile(r"^[A-Za-z0-9_][A-Za-z0-9._@:%\[\]-]{0,252}$")


def check_board(board: str) -> str:
    if not isinstance(board, str) or not _BOARD_RE.match(board):
        raise ValueError(f"not a board address: {board!r} (an ssh alias or user@host)")
    return board


def check_tool(tool: str) -> str:
    if tool not in BOARD_TOOLS and tool not in _EXTRA_TOOLS:
        raise ValueError(f"{tool!r} is not a tool this server runs")
    return tool
