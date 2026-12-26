@echo off
setlocal

set "ACTION=%~1"
if "%ACTION%"=="" set "ACTION=-d"
if /I "%ACTION%"=="Debug" set "ACTION=-d"
if /I "%ACTION%"=="Release" set "ACTION=-r"
if /I "%ACTION%"=="Clean" set "ACTION=-c"
if /I "%ACTION%"=="-h" goto usage
if /I "%ACTION%"=="--help" goto usage
if /I "%ACTION%"=="/?" goto usage
if /I "%ACTION%"=="-c" goto clean
if /I "%ACTION%"=="-p" goto project
if /I "%ACTION%"=="-l" goto project
if /I "%ACTION%"=="-d" goto build
if /I "%ACTION%"=="-r" goto build
goto usage_error

:project
if "%~2"=="" goto usage_error
if not "%~3"=="" goto usage_error
cmake "-DAMBER_ACTION=%ACTION%" "-DAMBER_PROJECT=%~2" -P "%~dp0cmake\AmberProject.cmake"
exit /b %ERRORLEVEL%

:build
if /I "%~2"=="-s" goto default_output
set "PROJECT=%~2"
if "%PROJECT%"=="" set "PROJECT=TheDepths"
if "%~3"=="" goto run_build
if /I not "%~3"=="-s" goto usage_error
if not "%~5"=="" goto usage_error
cmake "-DAMBER_ACTION=%ACTION%" "-DAMBER_PROJECT=%PROJECT%" "-DAMBER_OUTPUT_DIR=%~4" -P "%~dp0cmake\AmberProject.cmake"
exit /b %ERRORLEVEL%

:default_output
if not "%~4"=="" goto usage_error
cmake "-DAMBER_ACTION=%ACTION%" "-DAMBER_PROJECT=TheDepths" "-DAMBER_OUTPUT_DIR=%~3" -P "%~dp0cmake\AmberProject.cmake"
exit /b %ERRORLEVEL%

:run_build
if not "%~4"=="" goto usage_error
cmake "-DAMBER_ACTION=%ACTION%" "-DAMBER_PROJECT=%PROJECT%" -P "%~dp0cmake\AmberProject.cmake"
exit /b %ERRORLEVEL%

:clean
if not "%~2"=="" goto usage_error
if exist "%~dp0build" rmdir /S /Q "%~dp0build"
if errorlevel 1 exit /b 1
echo Removed toolchain build cache. Project packages were kept.
exit /b 0

:usage
echo Usage: build.cmd -p ^<project^> ^| -l ^<project^> ^| -d^|-r [project] [-s ^<output-directory^>]
echo   -p  Create a project.
echo   -l  Build and launch the project's Level Editor.
echo   -d  Build and package Debug ^(default project: TheDepths^).
echo   -r  Build and package Release ^(default project: TheDepths^).
echo   -s  Set the package parent directory ^(default: project directory^).
echo   -c  Remove the toolchain build cache; keep project packages.
exit /b 0

:usage_error
echo Invalid arguments. Run build.cmd --help for usage.
exit /b 2
