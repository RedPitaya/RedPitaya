"""SshTransport: the system ssh with the user's config and keys (the server keeps no secrets).

- BatchMode (never a password prompt on stdin, which carries MCP), ConnectTimeout, and on POSIX a
  ControlMaster per board so that the second call costs ~30 ms instead of ~300 (Windows OpenSSH has
  no multiplexing: plain connections there).
- The remote command prints the PID of the tool on stderr first (`exec` keeps the PID), so that a
  cancel or a host timeout sends SIGTERM to the tool itself over a second ssh: the tool ends with
  130 and its locks are dropped. Killing the local ssh alone would not reach a tool without a tty.
"""

from __future__ import annotations

import logging
import os
import shlex
import stat
import subprocess
import threading
import time
from pathlib import Path

from rp_agent.core.cancel import CancelToken
from rp_agent.core.safety import check_board, check_tool
from rp_agent.drivers.transport import (CLIENT_NAME, HTTP_PATHS, DescribeAll, RunResult, Transport,
                                        remote_run_dir)

log = logging.getLogger("rp_agent.ssh")

PID_MARK = "@@rp-agent-pid "
DESCRIBE_MARK = "@@rp-agent-tool "
MISSING_MARK = "@@rp-agent-missing "
FAILED_MARK = "@@rp-agent-failed "

REMOTE_PATH = "/opt/redpitaya/bin:/opt/redpitaya/sbin"
REMOTE_LIB = "/opt/redpitaya/lib"

TERM_GRACE_S = 5.0  # after SIGTERM: time for the tool to print its 130 envelope


# A unix socket path holds at most 104 bytes (macOS; 108 on Linux). ssh adds 17 characters
# (".XXXXXXXXXXXXXXXX") to the ControlPath while it creates the socket, %C gives 40.
SOCKET_PATH_MAX = 104
CONTROL_NAME = "%C"
CONTROL_NAME_LEN = 40 + 17


def default_control_dir() -> Path:
    base = os.environ.get("XDG_CACHE_HOME") or os.path.join(os.path.expanduser("~"), ".cache")
    return Path(base) / "rp-agent"


def short_control_dir(wanted: Path) -> Path:
    """`wanted` if a socket in it fits SOCKET_PATH_MAX, else /tmp/rp-agent-<uid> (POSIX only)."""
    if len(os.fsencode(str(wanted))) + 1 + CONTROL_NAME_LEN < SOCKET_PATH_MAX:
        return wanted
    return Path("/tmp") / f"rp-agent-{os.getuid()}"


def ensure_private_dir(path: Path) -> None:
    """Create `path` 0700; refuse one that belongs to another user or is open to others."""
    path.mkdir(parents=True, exist_ok=True, mode=0o700)
    st = os.lstat(path)
    if not stat.S_ISDIR(st.st_mode) or st.st_uid != os.getuid():
        raise PermissionError(f"{path}: not a directory of this user")
    if st.st_mode & 0o077:
        os.chmod(path, 0o700)


class SshTransport(Transport):
    def __init__(self, ssh: str = "ssh", connect_timeout_s: int = 5, multiplex: bool | None = None,
                 control_dir: Path | None = None, control_persist_s: int = 60,
                 extra_options: list[str] | None = None):
        self.ssh = ssh
        self.connect_timeout_s = connect_timeout_s
        self.multiplex = (os.name != "nt") if multiplex is None else multiplex
        self.control_dir = control_dir or default_control_dir()
        if self.multiplex:
            self.control_dir = short_control_dir(self.control_dir)
        self.control_persist_s = control_persist_s
        self.extra_options = list(extra_options or [])
        self._boards: set[str] = set()

    # --- command lines -----------------------------------------------------------------------

    def ssh_argv(self, board: str, remote: str) -> list[str]:
        check_board(board)
        # `--` ends the ssh options: a board can never be read as one (it is checked as well).
        return self._options() + ["--", board, remote]

    def _options(self) -> list[str]:
        argv = [self.ssh, "-o", "BatchMode=yes", "-o", f"ConnectTimeout={self.connect_timeout_s}",
                "-o", "ServerAliveInterval=10", "-o", "ServerAliveCountMax=3"]
        if self.multiplex:
            ensure_private_dir(self.control_dir)
            argv += ["-o", "ControlMaster=auto",
                     "-o", f"ControlPath={self.control_dir / CONTROL_NAME}",
                     "-o", f"ControlPersist={self.control_persist_s}"]
        return argv + self.extra_options

    @staticmethod
    def remote_command(tool: str, args: list[str], env: dict[str, str] | None = None,
                       run_id: str | None = None) -> str:
        check_tool(tool)
        mkdir = f"mkdir -p -m 700 {shlex.quote(remote_run_dir(run_id))} || exit 10; " if run_id else ""
        assigns = [f"LD_LIBRARY_PATH={REMOTE_LIB}", f"RP_CLI_CLIENT={CLIENT_NAME}"]
        for key, value in (env or {}).items():
            if not key.replace("_", "").isalnum() or not key[0].isalpha():
                raise ValueError(f"bad environment name {key!r}")
            assigns.append(f"{key}={shlex.quote(value)}")
        words = " ".join(shlex.quote(a) for a in [tool, "--json", *args])
        return (f"{mkdir}PATH={REMOTE_PATH}:$PATH; export PATH; echo '{PID_MARK}'$$ >&2; "
                f"exec env {' '.join(assigns)} {words}")

    @staticmethod
    def describe_script(tools: list[str]) -> str:
        for t in tools:
            check_tool(t)
        names = " ".join(shlex.quote(t) for t in tools)
        return (f"PATH={REMOTE_PATH}:$PATH; export PATH; export LD_LIBRARY_PATH={REMOTE_LIB}; "
                f"for t in {names}; do echo \"{DESCRIBE_MARK}$t\"; "
                f"if command -v \"$t\" >/dev/null 2>&1; then "
                f"\"$t\" --describe 2>/dev/null || echo \"{FAILED_MARK}$t $?\"; "
                f"else echo \"{MISSING_MARK}$t\"; fi; done")

    # --- Transport ---------------------------------------------------------------------------

    def run(self, board: str, tool: str, args: list[str], *, env: dict[str, str] | None = None,
            timeout_s: float = 30.0, cancel: CancelToken | None = None, run_id: str | None = None) -> RunResult:
        remote = self.remote_command(tool, args, env, run_id)
        return self._exec(board, remote, timeout_s, cancel, track_pid=True)

    def describe_all(self, board: str, tools: list[str], timeout_s: float = 30.0) -> DescribeAll:
        res = self._exec(board, self.describe_script(tools), timeout_s, None, track_pid=False)
        out = parse_describe_output(res.stdout)
        if res.exit_code != 0 and not out.lines:
            for t in tools:
                out.missing.setdefault(t, f"ssh failed (exit code {res.exit_code}): {res.stderr.strip()[-300:]}")
        for t in tools:
            if t not in out.lines and t not in out.missing:
                out.missing[t] = "no --describe output"
        return out

    def read_text(self, board: str, path: str, timeout_s: float = 10.0) -> str | None:
        res = self._exec(board, f"cat {shlex.quote(path)} 2>/dev/null", timeout_s, None, track_pid=False)
        return res.stdout if res.exit_code == 0 else None

    def http_get(self, board: str, path: str, timeout_s: float = 10.0) -> tuple[int | None, str]:
        if path not in HTTP_PATHS:
            raise ValueError(f"path {path!r} is not one of the read-only pages")
        m = max(1, int(timeout_s) - 1)
        cmd = f"curl -s -m {m} -w '\\n%{{http_code}}' {shlex.quote('http://localhost' + path)}"
        res = self._exec(board, cmd, timeout_s + 5, None, track_pid=False)
        if res.exit_code == 255:
            return None, res.stderr.strip()[-300:] or "ssh failed"
        body, _, code = res.stdout.rpartition("\n")
        try:
            status = int(code.strip())
        except ValueError:
            return None, (res.stderr or res.stdout).strip()[-300:] or f"curl ended with {res.exit_code}"
        return (status if status else None), body

    def fetch(self, board: str, remote_path: str, local_path: Path, timeout_s: float = 120.0) -> str | None:
        argv = self.ssh_argv(board, f"cat {shlex.quote(remote_path)}")
        tmp = local_path.with_name(local_path.name + ".part")
        try:
            with open(tmp, "wb") as f:
                proc = subprocess.run(argv, stdin=subprocess.DEVNULL, stdout=f, stderr=subprocess.PIPE,
                                      timeout=timeout_s)
        except subprocess.TimeoutExpired:
            tmp.unlink(missing_ok=True)
            return f"copy of {remote_path} took longer than {timeout_s:.0f} s"
        except OSError as exc:
            tmp.unlink(missing_ok=True)
            return f"cannot copy {remote_path}: {exc}"
        if proc.returncode != 0:
            tmp.unlink(missing_ok=True)
            return f"cat {remote_path} failed ({proc.returncode}): {proc.stderr.decode(errors='replace').strip()[-300:]}"
        os.replace(tmp, local_path)
        return None

    def remove_run_dir(self, board: str, run_id: str) -> None:
        try:
            subprocess.run(self.ssh_argv(board, f"rm -rf {shlex.quote(remote_run_dir(run_id))}"),
                           stdin=subprocess.DEVNULL, capture_output=True, timeout=self.connect_timeout_s + 10)
        except (OSError, subprocess.SubprocessError) as exc:
            log.warning("cannot remove the run directory on %s: %s", board, exc)

    def close(self) -> None:
        if not self.multiplex:
            return
        for board in list(self._boards):
            try:
                argv = self._options() + ["-O", "exit", "--", check_board(board)]
                subprocess.run(argv, stdin=subprocess.DEVNULL, capture_output=True, timeout=5)
            except (OSError, subprocess.SubprocessError, ValueError):
                pass
        self._boards.clear()

    # --- process handling --------------------------------------------------------------------

    def _exec(self, board: str, remote: str, timeout_s: float, cancel: CancelToken | None,
              track_pid: bool) -> RunResult:
        argv = self.ssh_argv(board, remote)
        self._boards.add(board)
        log.debug("ssh %s: %s", board, remote)
        started = time.monotonic()
        try:
            proc = subprocess.Popen(argv, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                                    stderr=subprocess.PIPE, text=True, encoding="utf-8", errors="replace")
        except OSError as exc:
            return RunResult(255, "", f"cannot start {self.ssh}: {exc}", 0.0)

        out_chunks: list[str] = []
        err_lines: list[str] = []
        pid_box: dict[str, int] = {}
        pid_seen = threading.Event()

        def read_out() -> None:
            assert proc.stdout is not None
            out_chunks.append(proc.stdout.read())

        def read_err() -> None:
            assert proc.stderr is not None
            for line in proc.stderr:
                if track_pid and "pid" not in pid_box and line.startswith(PID_MARK):
                    try:
                        pid_box["pid"] = int(line[len(PID_MARK):].strip())
                    except ValueError:
                        err_lines.append(line)
                    pid_seen.set()
                    continue
                err_lines.append(line)
            pid_seen.set()

        readers = [threading.Thread(target=read_out, daemon=True), threading.Thread(target=read_err, daemon=True)]
        for t in readers:
            t.start()

        stop = threading.Event()
        why: dict[str, bool] = {}
        if cancel is not None:
            cancel.on_cancel(lambda: (why.setdefault("cancelled", True), stop.set()))

        deadline = started + timeout_s
        while proc.poll() is None:
            if stop.wait(min(0.05, max(0.0, deadline - time.monotonic()))):
                break
            if time.monotonic() >= deadline:
                why["timed_out"] = True
                break

        if proc.poll() is None:
            self._stop_remote(board, proc, pid_box, pid_seen)
        code = proc.wait()
        for t in readers:
            t.join(2.0)
        return RunResult(code, "".join(out_chunks), "".join(err_lines), time.monotonic() - started,
                         cancelled=why.get("cancelled", False), timed_out=why.get("timed_out", False))

    def _stop_remote(self, board: str, proc: subprocess.Popen, pid_box: dict, pid_seen: threading.Event) -> None:
        pid_seen.wait(1.0)
        pid = pid_box.get("pid")
        if pid is not None:
            log.info("SIGTERM to pid %d on %s", pid, board)
            try:
                subprocess.run(self.ssh_argv(board, f"kill -TERM {int(pid)} 2>/dev/null"),
                               stdin=subprocess.DEVNULL, capture_output=True, timeout=self.connect_timeout_s + 5)
            except (OSError, subprocess.SubprocessError) as exc:
                log.warning("cannot signal the tool on %s: %s", board, exc)
            try:
                proc.wait(TERM_GRACE_S)
                return
            except subprocess.TimeoutExpired:
                pass
        proc.terminate()
        try:
            proc.wait(2.0)
        except subprocess.TimeoutExpired:
            proc.kill()


def parse_describe_output(stdout: str) -> DescribeAll:
    out = DescribeAll()
    current: str | None = None
    for line in stdout.splitlines():
        if line.startswith(DESCRIBE_MARK):
            current = line[len(DESCRIBE_MARK):].strip()
        elif line.startswith(MISSING_MARK):
            out.missing[line[len(MISSING_MARK):].strip()] = "not on the board (older ecosystem)"
            current = None
        elif line.startswith(FAILED_MARK):
            name, _, code = line[len(FAILED_MARK):].strip().partition(" ")
            out.missing[name] = f"--describe failed (exit code {code}): the tool is older than rp-cli"
            current = None
        elif current is not None and line.startswith("{"):
            out.lines[current] = line
            current = None
    return out
