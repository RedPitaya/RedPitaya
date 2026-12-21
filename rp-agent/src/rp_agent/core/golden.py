"""The golden --describe files and the model facts (PD/tools/golden/describe).

Layout: <tool>/<MODEL_ENUM>.json for tools whose ranges follow the model, <tool>.json for the
others, board_models.json with the facts of every model.
"""

from __future__ import annotations

import json
import os
from functools import lru_cache
from pathlib import Path

ENV_DIR = "RP_AGENT_GOLDEN_DIR"
# The model whose ranges tools/list shows before a board is known (design 3.4).
BASELINE_MODEL = "STEM_125_14_v1_1"


def default_dir() -> Path | None:
    """$RP_AGENT_GOLDEN_DIR, else the copy in the wheel (rp_agent/data/golden), else the checkout this
    package sits in (rp-agent/../tools/golden/describe)."""
    env = os.environ.get(ENV_DIR)
    if env:
        return Path(env)
    here = Path(__file__).resolve()
    packaged = here.parent.parent / "data" / "golden"
    if (packaged / "board_models.json").is_file():
        return packaged
    for parent in here.parents:
        cand = parent / "tools" / "golden" / "describe"
        if (cand / "board_models.json").is_file():
            return cand
    return None


class Golden:
    def __init__(self, root: Path):
        self.root = Path(root)
        if not (self.root / "board_models.json").is_file():
            raise FileNotFoundError(f"no board_models.json in {self.root}")
        self._extra: dict[str, Path] = {}   # extension tools: one --describe for every model

    def add_describe(self, tool: str, path: Path) -> None:
        """The --describe of an extension tool (not per model)."""
        self._extra[tool] = Path(path)

    @lru_cache(maxsize=None)
    def models(self) -> list[dict]:
        return json.loads((self.root / "board_models.json").read_text(encoding="utf-8"))

    def model(self, model_enum: str) -> dict | None:
        return next((m for m in self.models() if m["model_enum"] == model_enum), None)

    def model_by_id(self, model_id: int) -> dict | None:
        return next((m for m in self.models() if m["model_id"] == model_id), None)

    def tools(self) -> list[str]:
        names = set()
        for p in self.root.iterdir():
            if p.is_dir():
                names.add(p.name)
            elif p.suffix == ".json" and p.name != "board_models.json":
                names.add(p.stem)
        return sorted(names | set(self._extra))

    def describe_path(self, tool: str, model_enum: str) -> Path | None:
        if tool in self._extra:
            return self._extra[tool]
        per_model = self.root / tool / f"{model_enum}.json"
        if per_model.is_file():
            return per_model
        single = self.root / f"{tool}.json"
        return single if single.is_file() else None

    def describe_line(self, tool: str, model_enum: str) -> str | None:
        path = self.describe_path(tool, model_enum)
        if path is None:
            return None
        # One line, as the tool prints it.
        return json.dumps(json.loads(path.read_text(encoding="utf-8")), separators=(",", ":"))

    def describe(self, tool: str, model_enum: str) -> dict | None:
        line = self.describe_line(tool, model_enum)
        return None if line is None else json.loads(line)


def load(root: Path | str | None = None) -> Golden | None:
    path = Path(root) if root else default_dir()
    if path is None:
        return None
    try:
        return Golden(path)
    except FileNotFoundError:
        return None
