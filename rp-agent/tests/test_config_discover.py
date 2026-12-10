"""Config (TOML subset for 3.10) and discovery."""

from __future__ import annotations

import socket
import threading
import time

import pytest

from rp_agent.core import config as cfg
from rp_agent.drivers import discover as disc
from rp_agent.mock.transport import MockTransport

TOML = """
# server
allow_destructive = false
require_lease = true   # comment
runs_dir = "~/runs-x"
max_runs = 7
lease_ttl_s = 120.5

[discover]
ssh_pattern = "lab-*"
mdns = false

[limits]
amplitude_v = 0.8

[boards.rp33]
host = "root@192.168.1.33"
amplitude_v = 0.5

[boards."rp#2"]
offset_v = 0.1
"""


@pytest.mark.parametrize("parser", [cfg.parse_toml, cfg.parse_toml_subset])
def test_toml(parser):
    data = parser(TOML)
    c = cfg.from_dict(data)
    assert c.require_lease is True and c.allow_destructive is False
    assert c.runs_dir.name == "runs-x" and c.max_runs == 7 and c.lease_ttl_s == 120.5
    assert c.discover_ssh_pattern == "lab-*" and c.discover_mdns is False and c.discover_broadcast is True
    assert c.amplitude_v == 0.8
    assert c.boards["rp33"].host == "root@192.168.1.33" and c.boards["rp33"].amplitude_v == 0.5
    assert c.boards["rp#2"].offset_v == 0.1


def test_toml_subset_values():
    d = cfg.parse_toml_subset('a = [1, "x,y", true]\nb = 0x10\nc = \'lit\\\\n\'\nd = "q#not comment"')
    assert d == {"a": [1, "x,y", True], "b": 16, "c": "lit\\\\n", "d": "q#not comment"}
    with pytest.raises(ValueError):
        cfg.parse_toml_subset("nonsense line")


def test_bad_types():
    with pytest.raises(ValueError):
        cfg.from_dict({"require_lease": "yes"})


def test_load_missing(tmp_path):
    c = cfg.load(tmp_path / "none.toml")
    assert c.require_lease is False and c.allow_destructive is False


def test_ssh_config_hosts(tmp_path):
    p = tmp_path / "config"
    p.write_text("Host rp30 rp31\n  HostName 10.0.0.30\nHost rp*\n  User root\nHost other rp-x\n"
                 "Host=rp32\n# Host rp99\nMatch host rp40\n")
    assert disc.ssh_config_hosts(p) == ["rp30", "rp31", "rp-x", "rp32"]
    assert disc.ssh_config_hosts(p, "other") == ["other"]
    assert disc.ssh_config_hosts(tmp_path / "none") == []


def test_parse_avahi():
    text = ("+;eth0;IPv4;rp-f0a1b2;SSH Remote Terminal;local\n"
            "=;eth0;IPv4;rp-f0a1b2;SSH Remote Terminal;local;rp-f0a1b2.local;192.168.1.30;22;\n"
            "=;eth0;IPv6;rp-f0a1b2;SSH Remote Terminal;local;rp-f0a1b2.local;fe80::1;22;\n"
            "=;eth0;IPv4;laptop;SSH Remote Terminal;local;laptop.local;192.168.1.5;22;\n")
    assert disc.parse_avahi(text) == [("rp-f0a1b2.local", "192.168.1.30")]


def test_parse_announcement():
    assert disc.parse_announcement(b"00:26:32:f0:a1:b2\n192.168.1.30\nM\n2 gpio\n") == {
        "mac": "00:26:32:f0:a1:b2", "host": "192.168.1.30", "mode": "M", "model_id": 2, "features": "gpio"}
    assert disc.parse_announcement(b"x\ny\nC\n2\n") is None
    assert disc.parse_announcement(b"junk") is None


def test_broadcast_listen():
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
        s.bind(("127.0.0.1", 0))
        port = s.getsockname()[1]
    found = []
    t = threading.Thread(target=lambda: found.extend(disc.broadcast_hosts(1.0, port)))
    t.start()
    time.sleep(0.2)
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
        for _ in range(3):
            s.sendto(b"00:26:32:aa\n127.0.0.1\nM\n11\n", ("127.0.0.1", port))
    t.join()
    assert len(found) == 1 and found[0]["model_id"] == 11 and found[0]["address"] == "127.0.0.1"


def test_discover_with_mock(golden, tmp_path):
    p = tmp_path / "ssh_config"
    p.write_text("Host rp30\nHost rp31\nHost web\n")
    c = cfg.Config()
    c.boards["rp33"] = cfg.BoardConfig("rp33")
    t = MockTransport(golden, "STEM_250_12_v1_1", {})
    out = disc.discover(t, c, golden, ssh_config=p, mdns=False, broadcast=False, extra=["root@10.0.0.9", "-bad"])
    boards = {b["board"]: b for b in out["boards"]}
    assert set(boards) == {"rp33", "rp30", "rp31", "root@10.0.0.9"}
    assert boards["rp30"]["reachable"] and boards["rp30"]["model_enum"] == "STEM_250_12_v1_1"
    assert boards["rp33"]["sources"] == ["config"]


def test_discover_unreachable(golden, tmp_path):
    t = MockTransport(golden, "STEM_125_14_v1_1", {"profiles": "ssh255"})
    out = disc.discover(t, cfg.Config(), golden, ssh_config=tmp_path / "none", mdns=False, broadcast=False,
                        extra=["rp30"])
    assert out["boards"][0]["reachable"] is False and "E_TRANSPORT" in out["boards"][0]["error"]
