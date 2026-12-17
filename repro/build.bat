@echo off
call "E:\develop\vs2022\Community\VC\Auxiliary\Build\vcvars64.bat"
"D:\Qt\Qt5.15.2\Tools\Ninja\ninja.exe" -C "F:\Project\plugins\QmlFormatSelection\repro\build"
