@echo off
setlocal
set "DXC=%WINSDK_PATH%\x64\dxc.exe"
if not exist "%DXC%" (
    echo [ERROR] dxc.exe not found at "%DXC%"
    exit /b 1
)
set "DIR=%~dp0"
"%DXC%" -T vs_6_6 -E VSMain -Fo "%DIR%gbuffer_vs.cso" "%DIR%gbuffer.hlsl" || exit /b 1
"%DXC%" -T ps_6_6 -E PSMain -Fo "%DIR%gbuffer_ps.cso" "%DIR%gbuffer.hlsl" || exit /b 1
"%DXC%" -T vs_6_6 -E VSMain -Fo "%DIR%pbr_deferred_lighting_vs.cso" "%DIR%pbr_deferred_lighting.hlsl" || exit /b 1
"%DXC%" -T ps_6_6 -E PSMain -Fo "%DIR%pbr_deferred_lighting_ps.cso" "%DIR%pbr_deferred_lighting.hlsl" || exit /b 1
"%DXC%" -T vs_6_6 -E VSMain -Fo "%DIR%tone_mapping_vs.cso" "%DIR%tone_mapping.hlsl" || exit /b 1
"%DXC%" -T ps_6_6 -E PSMain -Fo "%DIR%tone_mapping_ps.cso" "%DIR%tone_mapping.hlsl" || exit /b 1
"%DXC%" -T vs_6_6 -E VSMain -Fo "%DIR%shadow_vs.cso" "%DIR%shadow.hlsl" || exit /b 1
"%DXC%" -T vs_6_6 -E VSMain -Fo "%DIR%cubemap_vs.cso" "%DIR%cubemap.hlsl" || exit /b 1
"%DXC%" -T ps_6_6 -E PSMain -Fo "%DIR%cubemap_ps.cso" "%DIR%cubemap.hlsl" || exit /b 1
"%DXC%" -T vs_6_6 -E VSMain -Fo "%DIR%transparent_vs.cso" "%DIR%transparent.hlsl" || exit /b 1
"%DXC%" -T ps_6_6 -E PSMain -Fo "%DIR%transparent_ps.cso" "%DIR%transparent.hlsl" || exit /b 1
"%DXC%" -T cs_6_6 -E CSMain -Fo "%DIR%blur_cs.cso" "%DIR%blur.hlsl" || exit /b 1
echo Compiled shaders successfully.
if /i "%~1" neq "--nopause" pause