@echo off
rem Makes the release package (out\package\SkyRoad-v<version>-Windows-x64.7z) from the built games and the launcher.
rem Build first (build.bat). "release.bat -Version 1.0.0" writes the version the launcher's updater reads. Nothing is deleted: an earlier package is moved to _old-files.
cd /d "%~dp0"
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0tools\make_release.ps1" %*
