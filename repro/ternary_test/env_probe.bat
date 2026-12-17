@echo off
echo VCToolsInstallDir before=%VCToolsInstallDir%
call "E:\develop\vs2022\Community\VC\Auxiliary\Build\vcvars64.bat"
echo errorlevel=%errorlevel%
echo VCToolsInstallDir after=%VCToolsInstallDir%
where cl
where link
