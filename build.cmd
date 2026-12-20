@echo off
setlocal

set "MINGW_PATH=C:\mingw64\bin"
set "BUILD_TYPE=%~1"
if "%BUILD_TYPE%"=="" set "BUILD_TYPE=Debug"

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

:configure
pushd "%~dp0"
if errorlevel 1 exit /b 1

git submodule sync --recursive || goto failed
git submodule update --init --recursive || goto failed

if exist "%BUILD_DIR%" rmdir /S /Q "%BUILD_DIR%" || goto failed

cmake -S . -B "%BUILD_DIR%" -G "MinGW Makefiles" ^
  -DCMAKE_C_COMPILER="%MINGW_PATH%\gcc.exe" ^
  -DCMAKE_CXX_COMPILER="%MINGW_PATH%\g++.exe" ^
  -DCMAKE_MAKE_PROGRAM="%MINGW_PATH%\mingw32-make.exe" ^
  -DCMAKE_BUILD_TYPE=%BUILD_TYPE% || goto failed

echo Building Engine...Please Do not close this window. This may take a few minutes.
cmake --build "%BUILD_DIR%" --parallel > "%BUILD_DIR%\build-output.log" 2>&1
if errorlevel 1 goto build_failed
del /Q "%BUILD_DIR%\build-output.log" >nul
goto build_complete

:build_failed
set "RESULT=%ERRORLEVEL%"
type "%BUILD_DIR%\build-output.log"
del /Q "%BUILD_DIR%\build-output.log" >nul
popd
exit /b %RESULT%

:build_complete

if /I not "%BUILD_TYPE%"=="Release" goto success

cmake --install "%BUILD_DIR%" --prefix Release || goto failed
if not exist "Release\Engine\assets" mkdir "Release\Engine\assets"
copy /Y "%MINGW_PATH%\libgcc_s_seh-1.dll" "Release\" >nul || goto failed
copy /Y "%MINGW_PATH%\libstdc++-6.dll" "Release\" >nul || goto failed
copy /Y "%MINGW_PATH%\libwinpthread-1.dll" "Release\" >nul || goto failed
copy /Y "%MINGW_PATH%\libgcc_s_seh-1.dll" "Release\Tools\" >nul || goto failed
copy /Y "%MINGW_PATH%\libstdc++-6.dll" "Release\Tools\" >nul || goto failed
copy /Y "%MINGW_PATH%\libwinpthread-1.dll" "Release\Tools\" >nul || goto failed
"Release\Tools\dmesh_compiler.exe" --generate-depths "Release\Engine\assets" || goto failed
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
echo Usage: build.cmd [-d^|-r^|-c]
echo   -d  Build Debug ^(default^).
echo   -r  Build and stage Release executable, Engine library, compiler, and assets.
echo   -c  Remove Debug and Release build directories.
exit /b 0

:usage_error
echo Usage: build.cmd [-d^|-r^|-c]
exit /b 2
