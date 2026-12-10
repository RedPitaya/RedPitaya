"""Copies the golden --describe files and board_models.json into the wheel (rp_agent/data/golden).

The source is ../tools/golden/describe of this checkout (or $RP_AGENT_GOLDEN_SRC). A build from an
sdist that already carries the copy keeps it.
"""

import os
import shutil
from pathlib import Path

from setuptools import setup
from setuptools.command.build_py import build_py

HERE = Path(__file__).resolve().parent


class BuildWithGolden(build_py):
    def run(self):
        super().run()
        src = Path(os.environ.get("RP_AGENT_GOLDEN_SRC", HERE.parent / "tools" / "golden" / "describe"))
        dst = Path(self.build_lib) / "rp_agent" / "data" / "golden"
        if (src / "board_models.json").is_file():
            if dst.exists():
                shutil.rmtree(dst)
            shutil.copytree(src, dst, ignore=shutil.ignore_patterns("*.cpp", "*.h", "CMakeLists.txt", "*.md"))
        elif not (dst / "board_models.json").is_file():
            raise SystemExit(f"no golden files in {src}: set RP_AGENT_GOLDEN_SRC")


setup(cmdclass={"build_py": BuildWithGolden})
