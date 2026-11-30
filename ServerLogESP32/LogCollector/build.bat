@echo off
rem Build ESP32_LogCollector.exe without Visual Studio.
rem Uses csc.exe from .NET Framework 4.x (already installed in Windows 7 SP1 / 8 / 10 / 11).
cd /d "%~dp0"
set CSC=%WINDIR%\Microsoft.NET\Framework\v4.0.30319\csc.exe
if not exist "%CSC%" set CSC=%WINDIR%\Microsoft.NET\Framework64\v4.0.30319\csc.exe
if not exist "%CSC%" (
  echo csc.exe not found. Install .NET Framework 4.0 or newer.
  pause
  exit /b 1
)
"%CSC%" /nologo /target:winexe /codepage:65001 /optimize+ /out:ESP32_LogCollector.exe /r:System.Windows.Forms.dll /r:System.Drawing.dll LogCollector.cs
if errorlevel 1 (
  echo BUILD FAILED
  pause
  exit /b 1
)
copy /y app.config ESP32_LogCollector.exe.config >nul
echo OK: ESP32_LogCollector.exe
pause
