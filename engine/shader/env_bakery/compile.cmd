@echo off
setlocal
set "DXC=%WINSDK_PATH%\x64\dxc.exe"
if not exist "%DXC%" (
    echo [ERROR] dxc.exe not found at "%DXC%"
    exit /b 1
)
set "DIR=%~dp0"
"%DXC%" -T cs_6_6 -E CSMain -Fo "%DIR%equirect_to_cubemap_cs.cso" "%DIR%equirect_to_cubemap.hlsl" || exit /b 1
"%DXC%" -T cs_6_6 -E CSMain -Fo "%DIR%irradiance_bake.cso" "%DIR%irradiance_bake.hlsl" || exit /b 1
"%DXC%" -T cs_6_6 -E CSMain -Fo "%DIR%prefilter_env_cs.cso" "%DIR%prefilter_env.hlsl" || exit /b 1
echo Compiled shaders successfully.
if /i "%~1" neq "--nopause" pause
