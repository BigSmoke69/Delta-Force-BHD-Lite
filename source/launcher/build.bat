@echo off
rem Builds Delta Force BHD Lite with the C# compiler that comes with Windows.
cd /d "%~dp0"
"%WINDIR%\Microsoft.NET\Framework64\v4.0.30319\csc.exe" /nologo /define:LITE /target:winexe /optimize+ /win32icon:launcher.ico /resource:bhdmod.dll,bhdmod.dll /resource:dfv.cfg,dfv.cfg /out:"Delta Force BHD Lite.exe" /r:System.Windows.Forms.dll /r:System.Drawing.dll Core.cs App.cs
pause
