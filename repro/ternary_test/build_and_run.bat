@echo off
call "E:\develop\vs2022\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
if exist "F:\Project\plugins\QmlFormatSelection\repro\ternary_test\build" rmdir /s /q "F:\Project\plugins\QmlFormatSelection\repro\ternary_test\build"
"D:\Qt\Qt5.15.2\Tools\CMake_64\bin\cmake.exe" -S "F:\Project\plugins\QmlFormatSelection\repro\ternary_test" -B "F:\Project\plugins\QmlFormatSelection\repro\ternary_test\build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_MAKE_PROGRAM="D:\Qt\Qt5.15.2\Tools\Ninja\ninja.exe" -DCMAKE_PREFIX_PATH="D:\Qt\Qt5.15.2\6.12.1\msvc2022_64" -DCMAKE_C_COMPILER="E:\develop\vs2022\Community\VC\Tools\MSVC\14.43.34808\bin\Hostx64\x64\cl.exe" -DCMAKE_CXX_COMPILER="E:\develop\vs2022\Community\VC\Tools\MSVC\14.43.34808\bin\Hostx64\x64\cl.exe"
if errorlevel 1 exit /b 1
"D:\Qt\Qt5.15.2\Tools\Ninja\ninja.exe" -C "F:\Project\plugins\QmlFormatSelection\repro\ternary_test\build"
