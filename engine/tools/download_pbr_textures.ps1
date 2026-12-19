# Downloads free CC0 1K PBR texture sets from Poly Haven into assets/textures/
param(
    [string]$Resolution = "1k",
    [string]$OutRoot = (Join-Path (Split-Path -Parent $PSScriptRoot) "assets\textures")
)

$ErrorActionPreference = "Stop"
New-Item -ItemType Directory -Force -Path $OutRoot | Out-Null

$assets = @(
    @{ id = "marble_01";            dir = "marble" }
    @{ id = "concrete_wall_008";    dir = "concrete" }
    @{ id = "dark_wood";            dir = "wood" }
    @{ id = "metal_plate";          dir = "metal" }
    @{ id = "painted_plaster_wall"; dir = "plaster" }
    @{ id = "granite_tile";         dir = "dark_stone" }
)

$mapTypes = @("Diffuse", "nor_gl", "Rough", "AO", "Metal")

foreach ($item in $assets) {
    $id = $item.id
    $destDir = Join-Path $OutRoot $item.dir
    New-Item -ItemType Directory -Force -Path $destDir | Out-Null

    Write-Host "[PolyHaven] Querying $id ..."
    $info = Invoke-RestMethod -Uri "https://api.polyhaven.com/files/$id" -TimeoutSec 20

    foreach ($m in $mapTypes) {
        if (-not ($info.PSObject.Properties.Name -contains $m)) { continue }
        $resNode = $info.$m.$Resolution
        if ($null -eq $resNode) { continue }

        # Prefer jpg for smaller .glb size, fallback to png
        $fmt = if ($resNode.PSObject.Properties.Name -contains "jpg") { "jpg" }
               elseif ($resNode.PSObject.Properties.Name -contains "png") { "png" }
               else { $null }
        if ($null -eq $fmt) { continue }

        $url = $resNode.$fmt.url
        $outFile = Join-Path $destDir "${m}.${fmt}"
        if (Test-Path $outFile) {
            Write-Host "  [skip] $outFile"
            continue
        }
        Write-Host "  [get]  $m ($fmt) -> $outFile"
        Invoke-WebRequest -Uri $url -OutFile $outFile -TimeoutSec 60
    }
}
Write-Host "[PolyHaven] All CC0 PBR textures downloaded to $OutRoot"
