@echo off

:: The wrapper lives in scripts/, so run from the repository root.
cd /d "%~dp0.."

set BUILD_DIR=_build_ai

if exist "%BUILD_DIR%" (
	echo Removing old build directory...
	rmdir /s /q %BUILD_DIR%
)

mkdir %BUILD_DIR%

echo Configuring build...

:: Run CMake with the debug preset plus any extra generator/compiler arguments.
cmake -S . -B %BUILD_DIR% --preset debug %1 %2 %3
if %ERRORLEVEL% neq 0 (
	echo Error: CMake failed to configure the project.
	pause
	exit /b %ERRORLEVEL%
)

echo Done configuring the project.

pause
