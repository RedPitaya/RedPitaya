"""rp-agent-mcp setup <board-or-ip>: a one-time, interactive setup of key login to a board.

1. an ed25519 key in ~/.ssh (ssh-keygen) if there is none;
2. key login is tried first (ssh -o BatchMode=yes); if it fails the public key is installed:
   ssh-copy-id where there is one (not on Windows), else ssh with the key on stdin appended to
   ~/.ssh/authorized_keys. The password prompt is the one of ssh itself: this program never asks
   for, takes or stores a password;
3. key login is checked again, then `profiles --json` shows the model;
4. [boards.<name>] is added to ~/.config/rp-agent/config.toml, and with --alias a Host entry to
   ~/.ssh/config; both are shown first and written only after a yes (or --yes).
"""

from __future__ import annotations

import argparse
import json
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path
from typing import Callable

from rp_agent.core import config as config_mod

_HOST_RE = re.compile(r"^[A-Za-z0-9][A-Za-z0-9.:_-]{0,252}$")
_NAME_RE = re.compile(r"^[A-Za-z0-9_-]{1,64}$")
_USER_RE = re.compile(r"^[a-z_][a-z0-9_-]{0,31}$")
REMOTE_PATH = "PATH=/opt/redpitaya/bin:/opt/redpitaya/sbin:$PATH LD_LIBRARY_PATH=/opt/redpitaya/lib"
INSTALL_CMD = ("umask 077; mkdir -p ~/.ssh && touch ~/.ssh/authorized_keys && "
               "k=$(cat) && (grep -qxF \"$k\" ~/.ssh/authorized_keys || echo \"$k\" >> ~/.ssh/authorized_keys)")


class SetupError(Exception):
    pass


def parse_args(argv: list[str]) -> argparse.Namespace:
    p = argparse.ArgumentParser(prog="rp-agent-mcp setup",
                                description="Set up key login to a board and add it to the server config")
    p.add_argument("board", help="host name or IP address of the board")
    p.add_argument("--alias", help="also add 'Host ALIAS' to ~/.ssh/config; the board name in the config")
    p.add_argument("--user", default="root", help="user on the board (default root)")
    p.add_argument("--yes", action="store_true", help="write the config files without asking")
    p.add_argument("--ssh", default="ssh")
    p.add_argument("--ssh-keygen", default="ssh-keygen")
    p.add_argument("--ssh-copy-id", default="ssh-copy-id", help="'' or a missing program: install with ssh")
    p.add_argument("--key", type=Path, help="the private key (default ~/.ssh/id_ed25519)")
    p.add_argument("--config", type=Path, help="server config (default ~/.config/rp-agent/config.toml)")
    p.add_argument("--ssh-config", type=Path, help="default ~/.ssh/config")
    return p.parse_args(argv)


class Setup:
    def __init__(self, args: argparse.Namespace, out=None, ask: Callable[[str], str] | None = None,
                 windows: bool | None = None):
        if not _HOST_RE.match(args.board):
            raise SetupError(f"bad board address {args.board!r}")
        if args.alias is not None and not _NAME_RE.match(args.alias):
            raise SetupError(f"bad alias {args.alias!r}: letters, digits, '_' and '-'")
        if not _USER_RE.match(args.user):
            raise SetupError(f"bad user {args.user!r}")
        self.a = args
        self.out = out or sys.stdout
        self.ask = ask or input
        self.windows = os.name == "nt" if windows is None else windows
        home = Path(os.path.expanduser("~"))
        self.key = args.key or home / ".ssh" / "id_ed25519"
        self.config_path = args.config or config_mod.default_config_path()
        self.ssh_config = args.ssh_config or home / ".ssh" / "config"
        self.dest = f"{args.user}@{args.board}"
        self.name = args.alias or re.sub(r"[^A-Za-z0-9_-]", "_", args.board)

    def say(self, text: str) -> None:
        print(text, file=self.out, flush=True)

    def yes(self, question: str) -> bool:
        if self.a.yes:
            return True
        return self.ask(f"{question} [y/N] ").strip().lower() in ("y", "yes")

    def _ssh(self, *extra: str, remote: str, batch: bool, stdin: str | None = None,
             capture: bool = True) -> subprocess.CompletedProcess:
        argv = [self.a.ssh, "-o", "ConnectTimeout=10", "-o", "StrictHostKeyChecking=accept-new",
                "-i", str(self.key)]
        if batch:
            argv += ["-o", "BatchMode=yes"]
        argv += [*extra, "--", self.dest, remote]
        return subprocess.run(argv, input=stdin, text=True, capture_output=capture, timeout=120)

    # --- steps -------------------------------------------------------------------------------

    def ensure_key(self) -> None:
        pub = Path(str(self.key) + ".pub")
        if self.key.exists() and pub.exists():
            self.say(f"key: {self.key} (there)")
            return
        if self.key.exists():
            raise SetupError(f"{self.key} has no {pub.name}: make it with ssh-keygen -y -f {self.key}")
        self.key.parent.mkdir(parents=True, exist_ok=True, mode=0o700)
        self.say(f"key: making {self.key} (ed25519, no passphrase)")
        r = subprocess.run([self.a.ssh_keygen, "-t", "ed25519", "-f", str(self.key), "-N", "", "-C", "rp-agent"],
                           capture_output=True, text=True)
        if r.returncode != 0 or not pub.exists():
            raise SetupError(f"ssh-keygen failed ({r.returncode}): {r.stderr.strip()[-300:]}")

    def batch_ok(self) -> bool:
        try:
            return self._ssh(remote="true", batch=True).returncode == 0
        except subprocess.TimeoutExpired:
            return False

    def install(self) -> None:
        pub = Path(str(self.key) + ".pub")
        copy_id = shutil.which(self.a.ssh_copy_id) if (self.a.ssh_copy_id and not self.windows) else None
        self.say(f"installing {pub.name} on {self.dest}: ssh asks for the password of the board")
        if copy_id:
            r = subprocess.run([copy_id, "-i", str(pub), "-o", "StrictHostKeyChecking=accept-new", self.dest])
        else:
            r = self._ssh(remote=INSTALL_CMD, batch=False, stdin=pub.read_text().strip() + "\n", capture=False)
        if r.returncode != 0:
            raise SetupError(f"installing the key failed ({r.returncode})")

    def model(self) -> dict:
        r = self._ssh(remote=f"{REMOTE_PATH} profiles --json", batch=True)
        try:
            env = json.loads(r.stdout.strip().splitlines()[-1])
            board = (env.get("result") or {}).get("board") or {}
        except (ValueError, IndexError, AttributeError):
            self.say(f"profiles --json gave no envelope ({r.returncode}): an ecosystem without the rp-cli tools?")
            return {}
        self.say(f"board: {board.get('name')} (model id {board.get('model_id')})")
        return board

    def write_config(self) -> bool:
        text = self.config_path.read_text(encoding="utf-8") if self.config_path.exists() else ""
        try:
            boards = (config_mod.parse_toml(text).get("boards") or {}) if text else {}
        except ValueError as exc:
            raise SetupError(f"{self.config_path}: {exc}") from None
        if self.name in boards:
            self.say(f"config: [boards.{self.name}] is in {self.config_path} already: not changed")
            return False
        block = f'\n[boards.{self.name}]\nhost = "{self.dest}"\n'
        self.say(f"config: add to {self.config_path}:{block}")
        if not self.yes("Write it?"):
            return False
        self.config_path.parent.mkdir(parents=True, exist_ok=True)
        with open(self.config_path, "a", encoding="utf-8") as f:
            f.write(("\n" if text and not text.endswith("\n") else "") + block)
        return True

    def write_ssh_config(self) -> bool:
        if not self.a.alias:
            return False
        text = self.ssh_config.read_text(encoding="utf-8") if self.ssh_config.exists() else ""
        for line in text.splitlines():
            words = line.strip().split()
            if len(words) >= 2 and words[0].lower() == "host" and self.a.alias in words[1:]:
                self.say(f"ssh config: Host {self.a.alias} is in {self.ssh_config} already: not changed")
                return False
        block = (f"\nHost {self.a.alias}\n    HostName {self.a.board}\n    User {self.a.user}\n"
                 f"    IdentityFile {self.key}\n")
        self.say(f"ssh config: add to {self.ssh_config}:{block}")
        if not self.yes("Write it?"):
            return False
        self.ssh_config.parent.mkdir(parents=True, exist_ok=True, mode=0o700)
        with open(self.ssh_config, "a", encoding="utf-8") as f:
            f.write(("\n" if text and not text.endswith("\n") else "") + block)
        if not self.windows:
            os.chmod(self.ssh_config, 0o600)
        return True

    def run(self) -> int:
        self.ensure_key()
        if self.batch_ok():
            self.say(f"key login to {self.dest} works already")
        else:
            self.install()
            if not self.batch_ok():
                raise SetupError(f"key login to {self.dest} still fails (ssh -o BatchMode=yes)")
            self.say(f"key login to {self.dest} works")
        self.model()
        self.write_config()
        self.write_ssh_config()
        self.say(f"done: the board is '{self.name}' for rp_board_info")
        return 0


def main(argv: list[str]) -> int:
    args = parse_args(argv)
    try:
        return Setup(args).run()
    except SetupError as exc:
        print(f"setup: {exc}", file=sys.stderr)
        return 1
    except (KeyboardInterrupt, EOFError):
        print("\nsetup: stopped", file=sys.stderr)
        return 130
