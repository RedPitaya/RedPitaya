"""SshTransport with a fake ssh that runs the remote command locally."""

from __future__ import annotations

import os
import shlex
import stat
import sys
import threading
import time
from pathlib import Path

import pytest

from rp_agent.core.cancel import CancelToken
from rp_agent.drivers.ssh import SshTransport, parse_describe_output

FAKE_SSH = r'''#!{python}
import os, sys
args = sys.argv[1:]
i = args.index("--")
board, remote = args[i + 1], args[i + 2] if len(args) > i + 2 else None
with open(os.environ["FAKE_SSH_LOG"], "a") as f:
    f.write(repr(args) + "\n")
if board == "unreachable":
    sys.stderr.write("ssh: connect to host unreachable port 22: No route to host\n")
    sys.exit(255)
if remote is None:
    sys.exit(0)
os.execvp("sh", ["sh", "-c", remote])
'''

FAKE_TOOL = r'''#!/bin/sh
trap 'echo "{\"schema\":\"rp-cli/1\",\"tool\":\"rp-acquire\",\"ok\":false,\"error\":{\"code\":130,\"name\":\"E_INTERRUPTED\",\"message\":\"Interrupted\",\"remedy\":\"Run again\",\"details\":{}},\"warnings\":[],\"elapsed_s\":0.1}"; exit 130' TERM
case "$*" in
  --describe) echo '{"schema":"rp-cli-describe/1","tool":"rp-acquire"}'; exit 0;;
  *--slow*) while :; do sleep 0.05; done;;
  *--deaf*) trap '' TERM; while :; do sleep 0.05; done;;
esac
printf '{"schema":"rp-cli/1","tool":"rp-acquire","ok":true,"result":{"argv":"%s","token":"%s","client":"%s"},"warnings":[],"elapsed_s":0.0}\n' "$*" "$RP_LEASE_TOKEN" "$RP_CLI_CLIENT"
'''


@pytest.fixture
def fake(tmp_path, monkeypatch):
    bindir = tmp_path / "bin"
    bindir.mkdir()
    ssh = bindir / "fake-ssh"
    ssh.write_text(FAKE_SSH.replace("{python}", sys.executable))
    tool = bindir / "rp-acquire"
    tool.write_text(FAKE_TOOL)
    for p in (ssh, tool):
        p.chmod(p.stat().st_mode | stat.S_IEXEC)
    log = tmp_path / "ssh.log"
    monkeypatch.setenv("FAKE_SSH_LOG", str(log))
    monkeypatch.setenv("PATH", f"{bindir}{os.pathsep}{os.environ['PATH']}")
    t = SshTransport(str(ssh), multiplex=False, control_dir=tmp_path / "ctl")
    t.log = log
    return t


def test_argv_options(tmp_path):
    t = SshTransport(multiplex=True, control_dir=tmp_path / "c")
    argv = t.ssh_argv("rp30", "true")
    joined = " ".join(argv)
    assert "BatchMode=yes" in joined and "ConnectTimeout=5" in joined
    assert "ControlMaster=auto" in joined and f"ControlPath={t.control_dir / '%C'}" in joined
    assert argv[-3:] == ["--", "rp30", "true"]
    assert "ControlMaster" not in " ".join(SshTransport(multiplex=False).ssh_argv("rp30", "true"))


def test_control_path_fits_a_socket(tmp_path):
    from rp_agent.drivers.ssh import SOCKET_PATH_MAX, short_control_dir
    short = Path("/tmp/x")
    assert short_control_dir(short) == short
    deep = tmp_path / ("d" * 60)
    got = short_control_dir(deep)
    assert got == Path("/tmp") / f"rp-agent-{os.getuid()}"
    t = SshTransport(multiplex=True, control_dir=deep)
    path = [a for a in t.ssh_argv("rp30", "true") if a.startswith("ControlPath=")][0][len("ControlPath="):]
    assert len(path.replace("%C", "x" * 40)) + 17 < SOCKET_PATH_MAX


def test_control_dir_made_private(tmp_path):
    from rp_agent.drivers.ssh import ensure_private_dir
    d = tmp_path / "c"
    d.mkdir(mode=0o755)
    ensure_private_dir(d)
    assert d.stat().st_mode & 0o777 == 0o700


@pytest.mark.parametrize("board", ["-oProxyCommand=x", "a b", "", "x;y", "$(id)"])
def test_bad_boards(board):
    with pytest.raises(ValueError):
        SshTransport(multiplex=False).ssh_argv(board, "true")


def test_remote_command_quoting():
    cmd = SshTransport.remote_command("rp-generate", ["--set", "--arb=a b'; rm -rf /"], {"RP_LEASE_TOKEN": "t$x"})
    assert "exec env" in cmd and "RP_CLI_CLIENT=rp-agent-mcp" in cmd
    words = shlex.split(cmd.split("exec env", 1)[1])
    assert words[-4:] == ["rp-generate", "--json", "--set", "--arb=a b'; rm -rf /"]
    assert "RP_LEASE_TOKEN=t$x" in words


def test_remote_command_refuses_tools_outside_the_whitelist():
    for tool in ("updater", "reboot", "sh", "overlay.sh"):
        with pytest.raises(ValueError):
            SshTransport.remote_command(tool, [])
    with pytest.raises(ValueError):
        SshTransport.remote_command("rp-acquire", [], {"BAD;NAME": "1"})


def test_run_ok(fake):
    r = fake.run("rp30", "rp-acquire", ["--size=1k"], env={"RP_LEASE_TOKEN": "tok1"})
    assert r.exit_code == 0, r.stderr
    assert '"argv":"--json --size=1k"' in r.stdout and '"token":"tok1"' in r.stdout
    assert '"client":"rp-agent-mcp"' in r.stdout
    assert "@@rp-agent-pid" not in r.stderr


def test_unreachable(fake):
    r = fake.run("unreachable", "rp-acquire", [])
    assert r.exit_code == 255 and "No route" in r.stderr


def test_missing_tool(fake):
    r = fake.run("rp30", "rp-la", [])
    assert r.exit_code == 127


def test_cancel_sends_sigterm_to_the_tool(fake):
    token = CancelToken()
    threading.Timer(0.5, token.cancel).start()
    started = time.monotonic()
    r = fake.run("rp30", "rp-acquire", ["--slow"], timeout_s=30, cancel=token)
    assert r.cancelled and r.exit_code == 130, (r.exit_code, r.stderr)
    assert '"E_INTERRUPTED"' in r.stdout
    assert time.monotonic() - started < 10
    assert "kill -TERM" in fake.log.read_text()


def test_host_timeout(fake):
    r = fake.run("rp30", "rp-acquire", ["--slow"], timeout_s=0.5)
    assert r.timed_out and r.exit_code == 130


def test_tool_ignoring_sigterm_is_killed(fake, monkeypatch):
    monkeypatch.setattr("rp_agent.drivers.ssh.TERM_GRACE_S", 0.3)
    r = fake.run("rp30", "rp-acquire", ["--deaf"], timeout_s=0.3)
    assert r.timed_out and r.exit_code != 0


def test_describe_all(fake):
    got = fake.describe_all("rp30", ["rp-acquire", "rp-la"])
    assert '"rp-cli-describe/1"' in got.lines["rp-acquire"]
    assert "older ecosystem" in got.missing["rp-la"]


def test_describe_all_unreachable(fake):
    got = fake.describe_all("unreachable", ["rp-acquire"])
    assert not got.lines and "exit code 255" in got.missing["rp-acquire"]


def test_read_text(fake, tmp_path):
    f = tmp_path / "version.txt"
    f.write_text("3.05-123\n")
    assert fake.read_text("rp30", str(f)) == "3.05-123\n"
    assert fake.read_text("rp30", str(tmp_path / "none")) is None


def test_parse_describe_output():
    out = parse_describe_output("@@rp-agent-tool a\n{\"x\":1}\n@@rp-agent-tool b\n@@rp-agent-failed b 2\n"
                                "@@rp-agent-tool c\n@@rp-agent-missing c\n")
    assert out.lines == {"a": '{"x":1}'}
    assert "exit code 2" in out.missing["b"] and "older" in out.missing["c"]


def test_run_with_run_dir_and_fetch(fake, tmp_path, monkeypatch):
    rid = "20261210-120000-rp30-t-abcd"
    remote_root = tmp_path / "remote"
    monkeypatch.setattr("rp_agent.drivers.ssh.remote_run_dir", lambda r: str(remote_root / r))
    cmd = SshTransport.remote_command("rp-acquire", [], None, rid)
    assert cmd.startswith(f"mkdir -p -m 700 {remote_root / rid} || exit 10; ")
    r = fake.run("rp30", "rp-acquire", [], run_id=rid)
    assert r.exit_code == 0 and (remote_root / rid).is_dir()
    (remote_root / rid / "data.bin").write_bytes(b"\x00\x01binary\xff")
    local = tmp_path / "local.bin"
    assert fake.fetch("rp30", str(remote_root / rid / "data.bin"), local) is None
    assert local.read_bytes() == b"\x00\x01binary\xff"
    err = fake.fetch("rp30", str(remote_root / rid / "none.bin"), tmp_path / "x")
    assert err and not (tmp_path / "x").exists() and not (tmp_path / "x.part").exists()


def test_remove_run_dir_uses_the_checked_path(fake):
    fake.remove_run_dir("rp30", "20261210-120000-rp30-t-abcd")
    assert "rm -rf /tmp/rp-agent/20261210-120000-rp30-t-abcd" in fake.log.read_text()
    with pytest.raises(ValueError):
        fake.remove_run_dir("rp30", "../../")
