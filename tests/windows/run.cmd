@echo off
rem the finished 0.2.4-alpha zip on real Windows: see check.py. Opens one window for about 15 s.
cd /d "%~dp0"
if exist "a folder with spaces" rmdir /s /q "a folder with spaces"
if exist "user data" rmdir /s /q "user data"
if exist "race user" rmdir /s /q "race user"
del /q race.hash window.hash race.log result.txt 2>nul
mkdir "a folder with spaces"
tar -xf Test_Drive_6-Here_In_My_Recomp-0.2.4-alpha-windows-x86_64.zip -C "a folder with spaces"
if errorlevel 1 (echo FAIL: could not unpack the zip> result.txt & type result.txt & exit /b 1)
"a folder with spaces\td6-recomp\python\python.exe" -B check.py
exit /b %ERRORLEVEL%
