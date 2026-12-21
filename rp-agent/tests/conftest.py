from __future__ import annotations

import json
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "src"))

from rp_agent.core import golden as golden_mod  # noqa: E402
from rp_agent.core.runs import RunStore  # noqa: E402
from rp_agent.drivers.board import Boards, DescribeCache  # noqa: E402
from rp_agent.drivers.lease import LeaseManager  # noqa: E402
from rp_agent.drivers.tools import Tools  # noqa: E402
from rp_agent.mcp.server import Server  # noqa: E402
from rp_agent.mock.transport import MockTransport  # noqa: E402

GOLDEN_DIR = ROOT.parent / "tools" / "golden" / "describe"


@pytest.fixture(scope="session")
def golden():
    g = golden_mod.load(GOLDEN_DIR)
    assert g is not None, f"no golden files in {GOLDEN_DIR}"
    return g


class FakeChannel:
    """Collects what the server writes; lines go in through Server.handle_line."""

    def __init__(self):
        self.out: list = []

    def read(self):
        return None

    def write(self, message):
        # The server writes from several threads; list.append is atomic.
        self.out.append(json.loads(json.dumps(message)))


class Harness:
    def __init__(self, server: Server):
        self.server = server
        self.channel = FakeChannel()
        server._channel = self.channel  # noqa: SLF001 - in-process driving

    def send(self, msg) -> None:
        self.server.handle_line(msg if isinstance(msg, str) else json.dumps(msg))

    def finish(self) -> list:
        self.server.shutdown(grace_s=10.0)
        return self.channel.out

    def call(self, name: str, arguments: dict, req_id=1) -> dict:
        before = len(self.channel.out)
        self.send({"jsonrpc": "2.0", "id": req_id, "method": "tools/call",
                   "params": {"name": name, "arguments": arguments}})
        assert self.server.wait_idle(30.0)
        answers = [m for m in self.channel.out[before:] if isinstance(m, dict) and m.get("id") == req_id]
        assert len(answers) == 1, self.channel.out[before:]
        return answers[0]


def make_server(golden, transport, cache_root=None, allow_destructive=False, runs_root=None, config=None,
                lease_dir=None, ssh_config=None, extra_specs=()):
    server = Server()
    boards = Boards(transport, golden, DescribeCache(cache_root))
    leases = LeaseManager(transport, lease_dir, owner="tester@host")
    runs = RunStore(runs_root) if runs_root else None
    tools = Tools(server, boards, golden, allow_destructive=allow_destructive, config=config, leases=leases,
                  runs=runs, ssh_config=ssh_config, extra_specs=extra_specs)
    tools.register()
    server.tools_obj = tools
    return server, boards


@pytest.fixture
def mock_harness(golden):
    def make(model="STEM_125_14_v1_1", scenarios=None, cache_root=None, **kw):
        transport = MockTransport(golden, model, scenarios)
        server, boards = make_server(golden, transport, cache_root, **kw)
        h = Harness(server)
        h.transport = transport
        h.boards = boards
        h.tools = server.tools_obj
        return h
    return make
