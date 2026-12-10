"""The transport interface: run a whitelisted tool on a board and give back its exit code and output."""

from __future__ import annotations

import abc
import re
from dataclasses import dataclass, field
from pathlib import Path

from rp_agent.core.cancel import CancelToken

VERSION_FILE = "/opt/redpitaya/version.txt"
CLIENT_NAME = "rp-agent-mcp"
STREAMING_STATE = "/run/redpitaya/streaming/state.json"
REMOTE_RUNS = "/tmp/rp-agent"
_RUN_ID_RE = re.compile(r"^[A-Za-z0-9._-]{1,128}$")
# GET paths of the web server of the board that the server reads (read-only pages only)
HTTP_PATHS = ("/streaming_manager_get_clients_list?format=json", "/streaming_manager_service")


def remote_run_dir(run_id: str) -> str:
    """The directory of a run on the board; the id is checked so that it can not leave /tmp/rp-agent."""
    if not _RUN_ID_RE.match(run_id) or run_id in (".", ".."):
        raise ValueError(f"bad run id {run_id!r}")
    return f"{REMOTE_RUNS}/{run_id}"


def inside_run_dir(path: str, run_id: str) -> bool:
    base = remote_run_dir(run_id) + "/"
    return path.startswith(base) and "/../" not in path and "/./" not in path and "/" not in path[len(base):]


@dataclass
class RunResult:
    exit_code: int
    stdout: str
    stderr: str
    elapsed_s: float = 0.0
    cancelled: bool = False
    timed_out: bool = False


@dataclass
class DescribeAll:
    """--describe of several tools in one round trip: the JSON line of each, or why there is none."""
    lines: dict[str, str] = field(default_factory=dict)
    missing: dict[str, str] = field(default_factory=dict)


class Transport(abc.ABC):
    @abc.abstractmethod
    def run(self, board: str, tool: str, args: list[str], *, env: dict[str, str] | None = None,
            timeout_s: float = 30.0, cancel: CancelToken | None = None, run_id: str | None = None) -> RunResult:
        """Run `tool --json args...` on the board (the tool is from the whitelist); with `run_id` the
        directory remote_run_dir(run_id) is made first (mode 0700)."""

    @abc.abstractmethod
    def describe_all(self, board: str, tools: list[str], timeout_s: float = 30.0) -> DescribeAll:
        """`tool --describe` for every tool, one round trip where the transport can."""

    @abc.abstractmethod
    def read_text(self, board: str, path: str, timeout_s: float = 10.0) -> str | None:
        """A small text file of the board (None if it is not there)."""

    @abc.abstractmethod
    def fetch(self, board: str, remote_path: str, local_path: Path, timeout_s: float = 120.0) -> str | None:
        """Copy a file of the board to `local_path`; None on success, else why not."""

    @abc.abstractmethod
    def remove_run_dir(self, board: str, run_id: str) -> None:
        """Remove remote_run_dir(run_id) on the board (errors are only logged)."""

    def http_get(self, board: str, path: str, timeout_s: float = 10.0) -> tuple[int | None, str]:
        """GET http://localhost<path> on the board (path from HTTP_PATHS): (HTTP status or None, body)."""
        return None, "this transport has no HTTP"

    def close(self) -> None:
        """Release connections (the ssh master)."""


class AliasTransport(Transport):
    """Maps a board alias to the address of the config ([boards.<alias>] host) for another transport."""

    def __init__(self, inner: Transport, hosts: dict[str, str]):
        self.inner = inner
        self.hosts = dict(hosts)

    def _a(self, board: str) -> str:
        return self.hosts.get(board, board)

    def run(self, board, tool, args, *, env=None, timeout_s=30.0, cancel=None, run_id=None):
        return self.inner.run(self._a(board), tool, args, env=env, timeout_s=timeout_s, cancel=cancel, run_id=run_id)

    def describe_all(self, board, tools, timeout_s=30.0):
        return self.inner.describe_all(self._a(board), tools, timeout_s)

    def read_text(self, board, path, timeout_s=10.0):
        return self.inner.read_text(self._a(board), path, timeout_s)

    def fetch(self, board, remote_path, local_path, timeout_s=120.0):
        return self.inner.fetch(self._a(board), remote_path, local_path, timeout_s)

    def remove_run_dir(self, board, run_id):
        self.inner.remove_run_dir(self._a(board), run_id)

    def http_get(self, board, path, timeout_s=10.0):
        return self.inner.http_get(self._a(board), path, timeout_s)

    def close(self):
        self.inner.close()
