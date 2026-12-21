"""rp-agent-mcp setup with a fake ssh, ssh-keygen and ssh-copy-id."""

from __future__ import annotations

import io
import os
import stat
import sys
from pathlib import Path

import pytest

from rp_agent import onboard
from rp_agent.core import config as config_mod

FAKE_SSH = r'''#!{python}
import os, sys
args = sys.argv[1:]
state = os.environ["FAKE_STATE"]
with open(state + "/log", "a") as f:
    f.write(repr(args) + "\n")
remote = args[-1]
installed = os.path.exists(state + "/installed")
other = os.path.exists(state + "/other_key")  # login works with another key of the user
if "BatchMode=yes" in args and not installed and not other:
    sys.stderr.write("Permission denied (publickey,password).\n"); sys.exit(255)
if remote == "true":
    sys.exit(0)
if "grep -qF" in remote:
    key = sys.stdin.read().strip()
    have = open(state + "/installed").read() if installed else ""
    sys.exit(0 if key and key in have else 1)
if "authorized_keys" in remote:
    key = sys.stdin.read()
    open(state + "/installed", "w").write(key); sys.exit(0)
if "profiles --json" in remote:
    print('{"schema":"rp-cli/1","tool":"profiles","ok":true,"result":{"board":{"name":"STEMlab 125-14","model_id":4}}}')
    sys.exit(0)
sys.exit(1)
'''

FAKE_KEYGEN = r'''#!{python}
import sys
a = sys.argv[1:]
f = a[a.index("-f") + 1]
open(f, "w").write("PRIVATE\n"); open(f + ".pub", "w").write("ssh-ed25519 AAAA rp-agent\n")
open(f + ".args", "w").write(repr(a))
'''

FAKE_COPY_ID = r'''#!{python}
import os, sys
state = os.environ["FAKE_STATE"]
a = sys.argv[1:]
key = open(a[a.index("-i") + 1]).read()
open(state + "/installed", "w").write("by copy-id " + repr(a) + "\n" + key)
'''


def script(path: Path, body: str) -> str:
    path.write_text(body.replace("{python}", sys.executable))
    path.chmod(path.stat().st_mode | stat.S_IXUSR)
    return str(path)


@pytest.fixture
def env(tmp_path, monkeypatch):
    state = tmp_path / "state"
    state.mkdir()
    monkeypatch.setenv("FAKE_STATE", str(state))
    bins = tmp_path / "bin"
    bins.mkdir()
    return {"tmp": tmp_path, "state": state, "ssh": script(bins / "ssh", FAKE_SSH),
            "keygen": script(bins / "ssh-keygen", FAKE_KEYGEN), "copy": script(bins / "ssh-copy-id", FAKE_COPY_ID)}


def run(env, *extra, answers=(), windows=False, copy_id=""):
    t = env["tmp"]
    argv = ["192.168.1.50", "--ssh", env["ssh"], "--ssh-keygen", env["keygen"], "--ssh-copy-id", copy_id,
            "--key", str(t / "home/.ssh/id_ed25519"), "--config", str(t / "cfg/config.toml"),
            "--ssh-config", str(t / "home/.ssh/config"), *extra]
    out = io.StringIO()
    it = iter(answers)
    code = onboard.Setup(onboard.parse_args(argv), out=out, ask=lambda q: next(it), windows=windows).run()
    return code, out.getvalue()


def test_full_setup_with_ssh_install(env):
    code, out = run(env, "--alias", "rp50", answers=["y", "y"])
    assert code == 0
    key = env["tmp"] / "home/.ssh/id_ed25519"
    assert key.exists() and "-N" in (Path(str(key) + ".args")).read_text()
    assert (env["state"] / "installed").read_text() == "ssh-ed25519 AAAA rp-agent\n"
    assert "STEMlab 125-14" in out
    cfg = config_mod.load(env["tmp"] / "cfg/config.toml")
    assert cfg.boards["rp50"].host == "root@192.168.1.50"
    sc = (env["tmp"] / "home/.ssh/config").read_text()
    assert "Host rp50" in sc and "HostName 192.168.1.50" in sc and "User root" in sc
    assert oct((env["tmp"] / "home/.ssh/config").stat().st_mode & 0o777) == "0o600"
    log = (env["state"] / "log").read_text()
    assert "password" not in log.lower()
    # again: nothing new is installed or written
    (env["state"] / "log").write_text("")
    code, out = run(env, "--alias", "rp50")
    assert "works already" in out and "not changed" in out
    assert ">>" not in (env["state"] / "log").read_text()  # only the check, no install


def test_login_with_another_key_installs_this_one(env):
    (env["state"] / "other_key").write_text("")
    code, out = run(env, copy_id=env["copy"], answers=["n"])
    assert code == 0 and "through the key login that works already" in out
    # no ssh-copy-id (no password): appended over the working login
    assert (env["state"] / "installed").read_text() == "ssh-ed25519 AAAA rp-agent\n"


def test_copy_id_used_when_present_not_on_windows(env):
    run(env, copy_id=env["copy"], answers=["n"])
    assert (env["state"] / "installed").read_text().startswith("by copy-id")
    (env["state"] / "installed").unlink()
    run(env, copy_id=env["copy"], windows=True, answers=["n"])
    assert (env["state"] / "installed").read_text().startswith("ssh-ed25519")


def test_no_alias_no_ssh_config_and_refusal(env):
    code, out = run(env, answers=["n"])
    assert code == 0 and not (env["tmp"] / "cfg/config.toml").exists()
    assert not (env["tmp"] / "home/.ssh/config").exists()
    assert "[boards.192_168_1_50]" in out


def test_bad_inputs():
    for argv in (["x;rm -rf /"], ["h", "--alias", "a b"], ["h", "--user", "Root$"]):
        with pytest.raises(onboard.SetupError):
            onboard.Setup(onboard.parse_args(argv))


def test_no_password_option():
    with pytest.raises(SystemExit):
        onboard.parse_args(["h", "--password", "x"])


def test_stdin_is_bytes_without_cr(env, monkeypatch):
    """Text mode on Windows turned "\n" into "\r\n": the check never matched and the install appended
    the key with a CR. The key goes as bytes, CRs dropped, also from a CRLF .pub file."""
    key = env["tmp"] / "home/.ssh/id_ed25519"
    key.parent.mkdir(parents=True)
    key.write_text("PRIVATE\n")
    Path(str(key) + ".pub").write_bytes(b"ssh-ed25519 AAAA rp-agent\r\n")
    seen = []
    real = onboard.subprocess.run

    def spy(argv, **kw):
        seen.append(kw)
        return real(argv, **kw)

    monkeypatch.setattr(onboard.subprocess, "run", spy)
    code, out = run(env, windows=True, answers=["n"])
    assert code == 0
    sent = [kw["input"] for kw in seen if kw.get("input") is not None]
    assert sent and all(isinstance(b, bytes) and b"\r" not in b for b in sent)
    assert not any(kw.get("text") or kw.get("universal_newlines") for kw in seen if "input" in kw)
    assert (env["state"] / "installed").read_bytes() == b"ssh-ed25519 AAAA rp-agent\n"


@pytest.mark.skipif(os.name == "nt", reason="the commands run in the board's sh")
def test_remote_commands_drop_cr_and_repair(tmp_path):
    """CHECK_CMD and INSTALL_CMD in a real sh: a key with CRLF matches, and a copy appended with a CR
    by an older setup is repaired, not appended again."""
    import subprocess
    ssh = tmp_path / ".ssh"
    ssh.mkdir()
    ak = ssh / "authorized_keys"
    ak.write_bytes(b"ssh-rsa OTHER x\nssh-ed25519 AAAA rp-agent\r\n")
    sh = lambda cmd, data: subprocess.run(["sh", "-c", cmd], input=data, env={**os.environ, "HOME": str(tmp_path)})
    assert sh(onboard.INSTALL_CMD, b"ssh-ed25519 AAAA rp-agent\r\n").returncode == 0
    assert ak.read_bytes() == b"ssh-rsa OTHER x\nssh-ed25519 AAAA rp-agent\n"
    assert sh(onboard.CHECK_CMD, b"ssh-ed25519 AAAA\r\n").returncode == 0
    assert sh(onboard.INSTALL_CMD, b"ssh-ed25519 BBBB new\n").returncode == 0
    assert ak.read_bytes().endswith(b"rp-agent\nssh-ed25519 BBBB new\n")
    assert sh(onboard.CHECK_CMD, b"").returncode == 1
    assert sh(onboard.INSTALL_CMD, b"\r\n").returncode != 0 and b"\n\n" not in ak.read_bytes()
