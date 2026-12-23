@echo off
setlocal

set "MINGW_PATH=C:\mingw64\bin"
set "BUILD_TYPE=%~1"
if "%BUILD_TYPE%"=="" set "BUILD_TYPE=Debug"

if /I "%~1"=="-l" goto level_editor
if /I "%BUILD_TYPE%"=="Debug" goto debug
if /I "%BUILD_TYPE%"=="-d" goto debug
if /I "%BUILD_TYPE%"=="Release" goto release
if /I "%BUILD_TYPE%"=="-r" goto release
if /I "%BUILD_TYPE%"=="Clean" goto clean
if /I "%BUILD_TYPE%"=="-c" goto clean
if /I "%BUILD_TYPE%"=="/?" goto usage
if /I "%BUILD_TYPE%"=="-h" goto usage
if /I "%BUILD_TYPE%"=="--help" goto usage
echo Invalid build type: %BUILD_TYPE%
goto usage_error

:clean
pushd "%~dp0"
if errorlevel 1 exit /b 1
if exist "build" rmdir /S /Q "build" || goto clean_failed
if exist "build-release" rmdir /S /Q "build-release" || goto clean_failed
if exist "Release" rmdir /S /Q "Release" || goto clean_failed
popd
echo Removed Debug and Release build directories.
exit /b 0

:debug
set "BUILD_DIR=build"
set "BUILD_TYPE=Debug"
goto configure

:release
set "BUILD_DIR=build-release"
set "BUILD_TYPE=Release"
goto configure

:level_editor
set "LEVEL_EDITOR_PROJECT=%~2"
if "%LEVEL_EDITOR_PROJECT%"=="" goto usage_error
set "BUILD_DIR=build"
set "BUILD_TYPE=Debug"
set "LEVEL_EDITOR=1"

:configure
pushd "%~dp0"
if errorlevel 1 exit /b 1

if exist "%BUILD_DIR%" rmdir /S /Q "%BUILD_DIR%" || goto failed
mkdir "%BUILD_DIR%" || goto failed
type nul > "%BUILD_DIR%\build-output.log"

echo Syncing submodules...(Make sure you have git installed and available in your PATH)
git submodule sync --recursive > "%BUILD_DIR%\build-output.log" 2>&1
if errorlevel 1 goto configure_failed
git submodule update --init --recursive >> "%BUILD_DIR%\build-output.log" 2>&1
if errorlevel 1 goto configure_failed

echo Engine configuration...
cmake -S . -B "%BUILD_DIR%" -G "MinGW Makefiles" ^
  -DCMAKE_C_COMPILER="%MINGW_PATH%\gcc.exe" ^
  -DCMAKE_CXX_COMPILER="%MINGW_PATH%\g++.exe" ^
  -DCMAKE_MAKE_PROGRAM="%MINGW_PATH%\mingw32-make.exe" ^
  -DCMAKE_BUILD_TYPE=%BUILD_TYPE% >> "%BUILD_DIR%\build-output.log" 2>&1
if errorlevel 1 goto configure_failed

if defined LEVEL_EDITOR goto build_level_editor

echo Building Engine...Please Do not close this window. This may take a few minutes.
cmake --build "%BUILD_DIR%" --parallel >> "%BUILD_DIR%\build-output.log" 2>&1
if errorlevel 1 goto build_failed
set "PATH=%MINGW_PATH%;%PATH%"
cmake --build "%BUILD_DIR%" --target export_scene --parallel >> "%BUILD_DIR%\build-output.log" 2>&1
if errorlevel 1 goto build_failed
goto build_complete

:build_level_editor
echo Building Level Editor...
cmake --build "%BUILD_DIR%" --target LevelEditor --parallel >> "%BUILD_DIR%\build-output.log" 2>&1
if errorlevel 1 goto build_failed
set "PATH=%MINGW_PATH%;%PATH%"
echo Launching Level Editor for %LEVEL_EDITOR_PROJECT%...
"%BUILD_DIR%\Tools\LevelEditor.exe" "%LEVEL_EDITOR_PROJECT%"
if errorlevel 1 goto build_failed
popd
exit /b 0

:configure_failed
set "RESULT=%ERRORLEVEL%"
type "%BUILD_DIR%\build-output.log"
popd
exit /b %RESULT%

:build_failed
set "RESULT=%ERRORLEVEL%"
type "%BUILD_DIR%\build-output.log"
popd
exit /b %RESULT%

:build_complete

if /I not "%BUILD_TYPE%"=="Release" goto success

cmake --install "%BUILD_DIR%" --prefix Release || goto failed
if not exist "Release\Engine\assets" mkdir "Release\Engine\assets"
if not exist "Release\Engine\scenes" mkdir "Release\Engine\scenes"
copy /Y "TheDepths\scenes\the_depths.dscene" "Release\Engine\scenes\" >nul || goto failed
copy /Y "%MINGW_PATH%\libgcc_s_seh-1.dll" "Release\" >nul || goto failed
copy /Y "%MINGW_PATH%\libstdc++-6.dll" "Release\" >nul || goto failed
copy /Y "%MINGW_PATH%\libwinpthread-1.dll" "Release\" >nul || goto failed
copy /Y "%MINGW_PATH%\libgcc_s_seh-1.dll" "Release\Tools\" >nul || goto failed
copy /Y "%MINGW_PATH%\libstdc++-6.dll" "Release\Tools\" >nul || goto failed
copy /Y "%MINGW_PATH%\libwinpthread-1.dll" "Release\Tools\" >nul || goto failed
"Release\Tools\dmesh_compiler.exe" --export-assets depths "Release\Engine\assets" || goto failed
"Release\Tools\dmesh_compiler.exe" --verify-dir "Release\Engine\assets" || goto failed

:success
popd
echo %BUILD_TYPE% build completed successfully.
exit /b 0

:failed
set "RESULT=%ERRORLEVEL%"
popd
exit /b %RESULT%

:clean_failed
set "RESULT=%ERRORLEVEL%"
popd
exit /b %RESULT%

:usage
echo Usage: build.cmd [-d^|-r^|-c] or build.cmd -l ^<project_name^>
echo   -d  Build Debug ^(default^).
echo   -r  Build and stage Release executable, Engine library, compiler, and assets.
echo   -c  Remove Debug and Release build directories.
echo   -l  Build and launch the Level Editor for the named project.
exit /b 0

:usage_error
echo Usage: build.cmd [-d^|-r^|-c] or build.cmd -l ^<project_name^>
exit /b 2
