@echo off
setlocal
set "DXC=%WINSDK_PATH%\x64\dxc.exe"
if not exist "%DXC%" (
    echo [ERROR] dxc.exe not found at "%DXC%"
    exit /b 1
)
set "DIR=%~dp0"
"%DXC%" -T vs_6_0 -E VSMain -Fo "%DIR%gbuffer_vs.cso" "%DIR%gbuffer.hlsl" || exit /b 1
"%DXC%" -T ps_6_0 -E PSMain -Fo "%DIR%gbuffer_ps.cso" "%DIR%gbuffer.hlsl" || exit /b 1
echo Compiled gbuffer_vs.cso and gbuffer_ps.cso successfully.
