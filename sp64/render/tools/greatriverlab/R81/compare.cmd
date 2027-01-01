@echo off
setlocal
cd /d "%~dp0..\..\..\..\.."
py -3.12 "%~dp0compare.py" prep || exit /b 1
call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
"C:\Program Files\LLVM\bin\clang-cl.exe" /nologo /EHsc /MD /std:c++14 /O2 /D_CRT_SECURE_NO_WARNINGS  /I%CD%\sp64\server\src\render /I%CD%\sp64\server\src /I%CD%\sp64\shell\common /I%CD%\sp64\shell\frame /I%CD%\sp64\render\include /I%CD%\sp64\options\include /I%CD%\sp64\models\include /I%CD%\sp64\exebuild\include /I%CD%\BuildTemp\WaterR75\gen-exebuild /DVP_REQUIRE_EXE_TABLES sp64/render/tools/greatriverlab/R81/render.cpp /FoBuildTemp/R81/render.obj /FeBuildTemp/R81/render.exe /link BuildTemp/WaterR75/render/c5render.lib d3d11.lib d3dcompiler.lib dxgi.lib user32.lib gdi32.lib ole32.lib windowscodecs.lib
if errorlevel 1 exit /b 1
pushd BuildTemp\R81
render.exe <nul || exit /b 1
popd
py -3.12 "%~dp0compare.py"
