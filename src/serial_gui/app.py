"""Application bootstrap code."""

import sys

from PySide6.QtWidgets import QApplication

from .main_window import MainWindow
from .metadata import APP_NAME, APP_VERSION


def main():
    """Create the Qt application and show the main window."""

    app = QApplication(sys.argv)
    app.setApplicationName(APP_NAME)
    app.setApplicationVersion(APP_VERSION)
    app.setStyle("Fusion")

    window = MainWindow()
    window.show()

    return app.exec()
