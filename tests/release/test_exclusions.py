"""pyproject.toml leaves out some scripts that are older than its checks. A name that stays in its lists after the
script is gone would leave out, without a word, the next one that is called the same.
"""

import tomllib

import pytest
from version import REPOSITORY

TOOLS = tomllib.loads((REPOSITORY / "pyproject.toml").read_text(encoding="utf-8"))["tool"]
EXCLUDED: dict[str, set[str]] = {
    "ruff": set(TOOLS["ruff"]["extend-exclude"]) - {"*.md"},
    "pyright": set(TOOLS["pyright"]["exclude"]) - {".venv", "build"},
}


@pytest.mark.parametrize("tool", EXCLUDED)
def test_every_script_that_is_left_out_exists(tool: str) -> None:
    assert {name for name in EXCLUDED[tool] if not (REPOSITORY / name).is_file()} == set()


def test_both_tools_leave_out_the_same_scripts() -> None:
    assert EXCLUDED["ruff"] == EXCLUDED["pyright"]
