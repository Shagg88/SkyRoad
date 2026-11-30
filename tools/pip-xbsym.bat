@echo off
rem Installs PyXbSymbolDatabase (it builds C code) into our Python environment, inside Visual Studio's environment.
call C:\CrimsonSkies-Recomp\tools\vsenv.bat C:\CrimsonSkies-Recomp\tools\py\Scripts\python.exe -m pip install --disable-pip-version-check PyXbSymbolDatabase==0.0.1
