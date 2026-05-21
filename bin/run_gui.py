"""Launcher that can be used from the bin directory."""

import sys
from pathlib import Path

PROJECT_ROOT = Path(__file__).resolve().parents[1]
SRC_DIR = PROJECT_ROOT / "src"

if str(SRC_DIR) not in sys.path:
    sys.path.insert(0, str(SRC_DIR))

from serial_gui.app import main


if __name__ == "__main__":
    sys.exit(main())
