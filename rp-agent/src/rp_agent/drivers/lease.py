"""Leases of boards (design 3.8, user decision 3): the token in memory and in a 0600 file in
~/.cache/rp-agent/lease/<board>, so a restart of the MCP client keeps the lease until its TTL.

- take: `lease --take --ttl --purpose --client --owner`; a lease of our own is renewed instead;
- every call to a board passes RP_LEASE_TOKEN; when less than 20 % of the TTL is left it is renewed
  first, quietly;
- at exit (EOF of stdin, SIGTERM) every lease of ours is released.
"""

from __future__ import annotations

import getpass
import json
import logging
import os
import re
import socket
import threading
import time
from dataclasses import asdict, dataclass
from pathlib import Path

from rp_agent.core import errors
from rp_agent.core.cancel import CancelToken
from rp_agent.drivers.transport import Transport

log = logging.getLogger("rp_agent.lease")

RENEW_FRACTION = 0.2
_UNSAFE = re.compile(r"[^A-Za-z0-9.@_-]+")


@dataclass
class Lease:
    token: str
    ttl_s: float
    until: float
    owner: str
    purpose: str


def default_owner() -> str:
    try:
        user = getpass.getuser()
    except Exception:  # noqa: BLE001
        user = "user"
    return f"{user}@{socket.gethostname()}"


class LeaseManager:
    def __init__(self, transport: Transport, token_dir: Path | None, owner: str | None = None):
        self.transport = transport
        self.token_dir = Path(token_dir) if token_dir else None
        self.owner = owner or default_owner()
        self.client = "rp-agent-mcp"
        self._leases: dict[str, Lease] = {}
        self._lock = threading.RLock()

    # --- token storage -----------------------------------------------------------------------

    def _file(self, alias: str) -> Path | None:
        if self.token_dir is None:
            return None
        return self.token_dir / (_UNSAFE.sub("_", alias) or "_")

    def _save(self, alias: str, lease: Lease) -> None:
        path = self._file(alias)
        if path is None:
            return
        try:
            self.token_dir.mkdir(parents=True, exist_ok=True, mode=0o700)  # type: ignore[union-attr]
            fd = os.open(path, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
            with os.fdopen(fd, "w", encoding="utf-8") as f:
                json.dump(asdict(lease), f)
            os.chmod(path, 0o600)
        except OSError as exc:
            log.warning("cannot keep the lease token of %s: %s", alias, exc)

    def _forget(self, alias: str) -> None:
        self._leases.pop(alias, None)
        path = self._file(alias)
        if path is not None:
            try:
                path.unlink()
            except FileNotFoundError:
                pass

    def get(self, alias: str) -> Lease | None:
        with self._lock:
            lease = self._leases.get(alias)
            if lease is None:
                path = self._file(alias)
                if path is not None and path.is_file():
                    try:
                        lease = Lease(**json.loads(path.read_text(encoding="utf-8")))
                        self._leases[alias] = lease
                    except (OSError, ValueError, TypeError):
                        lease = None
            if lease is not None and lease.until <= time.time():
                self._forget(alias)
                return None
            return lease

    def env(self, alias: str) -> dict[str, str]:
        lease = self.get(alias)
        return {"RP_LEASE_TOKEN": lease.token} if lease else {}

    def holds(self, alias: str) -> bool:
        return self.get(alias) is not None

    # --- lease tool --------------------------------------------------------------------------

    def _run(self, alias: str, args: list[str], env: dict, cancel: CancelToken | None) -> errors.Outcome:
        res = self.transport.run(alias, "lease", args, env=env, timeout_s=20, cancel=cancel)
        return errors.outcome("lease", res.exit_code, res.stdout, res.stderr, cancelled=res.cancelled,
                              timed_out=res.timed_out, mcp_tool="rp_lock")

    def take(self, alias: str, ttl_s: float, purpose: str, client: str | None = None,
             cancel: CancelToken | None = None) -> errors.Outcome:
        with self._lock:
            ttl = max(1, int(round(ttl_s)))
            own = self.get(alias)
            if own is not None:
                out = self._run(alias, ["--renew", f"--ttl={ttl}"], {"RP_LEASE_TOKEN": own.token}, cancel)
                if not out.is_error:
                    res = out.structured.get("result") or {}
                    own.until = float(res.get("until") or time.time() + ttl)
                    own.ttl_s = ttl
                    own.purpose = purpose or own.purpose
                    self._save(alias, own)
                    out.structured["server"]["renewed"] = True
                    return out
                log.info("renew of the lease of %s failed (%s): taking a new one", alias, out.text)
                self._forget(alias)
            args = ["--take", f"--ttl={ttl}", f"--owner={self.owner}", f"--client={client or self.client}"]
            if purpose:
                args.append(f"--purpose={purpose}")
            out = self._run(alias, args, {}, cancel)
            if out.is_error:
                return out
            res = out.structured.get("result") or {}
            token = res.get("token")
            if not token:
                env = errors.server_error("rp_lock", errors.E_INTERNAL, "lease --take gave no token",
                                          "Report it with the board's ecosystem version.", {"report": True})
                return errors.Outcome(True, errors.short_text(env), env)
            lease = Lease(token, ttl, float(res.get("until") or time.time() + ttl), self.owner, purpose)
            self._leases[alias] = lease
            self._save(alias, lease)
            # The token stays on the host: the agent does not need it.
            res["token"] = "(kept by the server)"
            return out

    def release(self, alias: str, cancel: CancelToken | None = None) -> errors.Outcome:
        with self._lock:
            own = self.get(alias)
            env = {"RP_LEASE_TOKEN": own.token} if own else {}
            out = self._run(alias, ["--release"], env, cancel)
            if not out.is_error or own is None:
                self._forget(alias)
            return out

    def maybe_renew(self, alias: str) -> None:
        with self._lock:
            own = self.get(alias)
            if own is None or own.until - time.time() >= RENEW_FRACTION * own.ttl_s:
                return
            out = self._run(alias, ["--renew", f"--ttl={int(own.ttl_s)}"], {"RP_LEASE_TOKEN": own.token}, None)
            if out.is_error:
                log.warning("quiet renew of the lease of %s failed: %s", alias, out.text)
                return
            res = out.structured.get("result") or {}
            own.until = float(res.get("until") or time.time() + own.ttl_s)
            self._save(alias, own)
            log.info("renewed the lease of %s", alias)

    def aliases(self) -> list[str]:
        with self._lock:
            names = set(self._leases)
        if self.token_dir is not None and self.token_dir.is_dir():
            names.update(p.name for p in self.token_dir.iterdir() if p.is_file())
        return sorted(names)

    def release_all(self) -> None:
        for alias in self.aliases():
            try:
                if self.get(alias) is not None:
                    out = self.release(alias)
                    log.info("released the lease of %s: %s", alias, out.text)
            except Exception:  # noqa: BLE001
                log.exception("release of %s failed", alias)
