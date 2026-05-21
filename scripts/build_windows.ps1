$ErrorActionPreference = "Stop"

# Build a standalone Windows executable with PyInstaller.
# Run from the project root:
#   .\scripts\build_windows.ps1

python -m pip install -r requirements.txt
python -m pip install pyinstaller
python -m PyInstaller `
    --noconfirm `
    --windowed `
    --name EducationalSerialGUI `
    --paths src `
    bin\run_gui.py
