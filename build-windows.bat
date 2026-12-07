@echo off
setlocal
set "SOURCE=%~dp0."
set "BUILD=%~dp0build"
where cmake >nul 2>nul || (echo CMake absent du PATH & exit /b 1)

cmake -S "%SOURCE%" -B "%BUILD%" -G "Visual Studio 17 2022" -A x64 -DTRAMAXE_BUILD_SAMPLES=ON -DBUILD_TESTING=ON
if errorlevel 1 exit /b 1
cmake --build "%BUILD%" --config Release --parallel
if errorlevel 1 exit /b 1
ctest --test-dir "%BUILD%" -C Release --output-on-failure
if errorlevel 1 exit /b 1
echo.
echo TronLab: "%BUILD%\Release\TronLab.exe"
echo Minimal: "%BUILD%\Release\Minimal.exe"
echo RenderStress: "%BUILD%\Release\RenderStress.exe"
echo Installation: cmake --install "%BUILD%" --config Release --prefix "%SOURCE%\sdk-install"
endlocal
