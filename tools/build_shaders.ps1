# Compiles every shader in shaders/ into the headers in src/generated/ (0.5.12). Run from the project root.
# Usage: powershell -File tools\build_shaders.ps1
# 0.48.11: pinned. The Windows SDK's compiler moved to 1.9 and rebuilt every shader differently. This is DXC 1.8.2502.8
# (dxc_2025_02_20.zip from the v1.8.2502 release on github.com/microsoft/DirectXShaderCompiler), unpacked next to the project.
$dxc = if ($env:STARLIGHT_DXC) { $env:STARLIGHT_DXC } else { Join-Path $PSScriptRoot "..\..\dxc-1.8.2502\dxc\bin\x64\dxc.exe" }
if (-not (Test-Path $dxc)) { Write-Host "DXC 1.8.2502 not found at $dxc (set STARLIGHT_DXC)"; exit 1 }
$jobs = @(
    @("cs_6_0", "main",         "g_MaskTestPatternCS",   "MaskTestPatternCS",   "MaskTestPattern"),
    @("cs_6_0", "main",         "g_CopyGeometryCS",      "CopyGeometryCS",      "CopyGeometry"),
    @("cs_6_6", "main",         "g_BuildInstancesCS",    "BuildInstancesCS",    "BuildInstances"),
    @("cs_6_6", "main",         "g_SkinVerticesCS",      "SkinVerticesCS",      "SkinVertices"),
    @("cs_6_6", "CullStretched", "g_SkinCullStretchedCS", "SkinCullStretchedCS", "SkinVertices"),
    @("cs_6_6", "main",         "g_RtProbeCS",           "RtProbeCS",           "RtProbe"),
    @("cs_6_6", "main",         "g_RtSunShadowCS",       "RtSunShadowCS",       "RtSunShadow"),
    @("cs_6_6", "Denoise",      "g_RtSunDenoiseCS",      "RtSunDenoiseCS",      "RtSunShadow"),
    @("cs_6_6", "main",         "g_RtReflectDebugCS",    "RtReflectDebugCS",    "RtReflectDebug"),
    @("cs_6_6", "TraceMain",    "g_RtReflectTraceCS",    "RtReflectTraceCS",    "RtReflectDebug"),
    @("cs_6_6", "Resolve",      "g_RtReflectResolveCS",  "RtReflectResolveCS",  "RtReflectDebug"),
    @("cs_6_6", "Glass",        "g_RtGlassCS",           "RtGlassCS",           "RtReflectDebug"),
    @("cs_6_6", "GlassScoreUpdate", "g_RtGlassScoreCS",  "RtGlassScoreCS",      "RtReflectDebug"),
    @("cs_6_6", "PhantomScan",  "g_RtPhantomScanCS",     "RtPhantomScanCS",     "RtReflectDebug"),
    @("cs_6_6", "GlassComposite", "g_RtGlassCompositeCS", "RtGlassCompositeCS", "RtReflectDebug"),
    @("cs_6_6", "GiTrace",      "g_RtGiTraceCS",         "RtGiTraceCS",         "RtReflectDebug"),
    @("cs_6_6", "GiTemporal",   "g_RtGiTemporalCS",      "RtGiTemporalCS",      "RtReflectDebug"),
    @("cs_6_6", "GiRestirTemporal", "g_RtGiRestirTCS",   "RtGiRestirTCS",       "RtReflectDebug"),
    @("cs_6_6", "GiRestirSpatial",  "g_RtGiRestirSCS",   "RtGiRestirSCS",       "RtReflectDebug"),
    @("cs_6_6", "GiResolve",    "g_RtGiResolveCS",       "RtGiResolveCS",       "RtReflectDebug"),
    @("cs_6_6", "AoTrace", "g_RtAoTraceCS", "RtAoTraceCS", "RtReflectDebug"),
    @("cs_6_6", "AoTemporal", "g_RtAoTemporalCS", "RtAoTemporalCS", "RtReflectDebug"),
    @("cs_6_6", "AoApply", "g_RtAoApplyCS", "RtAoApplyCS", "RtReflectDebug"),
    @("cs_6_6", "EmitterUpdate", "g_RtEmitterUpdateCS",  "RtEmitterUpdateCS",   "RtReflectDebug"),
    @("cs_6_6", "GiCapture",    "g_RtGiCaptureCS",       "RtGiCaptureCS",       "RtReflectDebug"),
    @("cs_6_6", "ReflTemporal", "g_RtReflTemporalCS",    "RtReflTemporalCS",    "RtReflectDebug"),
    @("cs_6_6", "DlCull",       "g_RtDlCullCS",          "RtDlCullCS",          "RtReflectDebug"),
    @("cs_6_6", "DlShade",      "g_RtDlShadeCS",         "RtDlShadeCS",         "RtReflectDebug"),
    @("cs_6_6", "DlShade",      "g_RtDlShade4CS",        "RtDlShade4CS",        "RtReflectDebug", "DL_EXACT=4"),
    @("cs_6_6", "DlShade",      "g_RtDlShadeHairCS",     "RtDlShadeHairCS",     "RtReflectDebug", "HAIR_SHADOWS -D DL_EXACT=4"),
    @("cs_6_6", "DlShade",      "g_RtDlShadeHair8CS",    "RtDlShadeHair8CS",    "RtReflectDebug", "HAIR_SHADOWS"),
    @("cs_6_6", "LightCopy",    "g_RtLightCopyCS",       "RtLightCopyCS",       "RtReflectDebug"),
    @("cs_6_6", "LampGrid",     "g_RtLampGridCS",        "RtLampGridCS",        "RtReflectDebug"),
    @("cs_6_6", "ScreenLearnRefl", "g_RtScreenReflCS",   "RtScreenReflCS",      "RtReflectDebug"),
    @("cs_6_6", "CoverCheck",     "g_RtCoverCheckCS",     "RtCoverCheckCS",      "RtReflectDebug"),
    @("cs_6_6", "ScreenLearnGi",   "g_RtScreenGiCS",     "RtScreenGiCS",        "RtReflectDebug"),
    @("cs_6_6", "FogShadow",       "g_RtFogShadowCS",    "RtFogShadowCS",       "RtReflectDebug"),
    @("cs_6_6", "SteamShadow8",    "g_RtSteamShadow8CS",  "RtSteamShadow8CS",  "RtReflectDebug"),
    @("cs_6_6", "SteamShadow16",   "g_RtSteamShadow16CS", "RtSteamShadow16CS", "RtReflectDebug"),
    @("cs_6_6", "RrGuides",     "g_RtRrGuidesCS",        "RtRrGuidesCS",        "RtReflectDebug"),
    @("cs_6_6", "main",         "g_SunShaftsCS",     "SunShaftsCS",     "SunShafts"),
    @("cs_6_0", "main",         "g_SkinMergeCS",     "SkinMergeCS",     "SkinMerge"),
    @("cs_6_0", "Down",         "g_NeonDownCS",    "NeonDownCS",    "NeonBloom"),
    @("cs_6_0", "Bright",       "g_NeonBrightCS",  "NeonBrightCS",  "NeonBloom"),
    @("cs_6_0", "Up",           "g_NeonUpCS",      "NeonUpCS",      "NeonBloom"),
    @("cs_6_0", "Add",          "g_NeonAddCS",     "NeonAddCS",     "NeonBloom"),
    @("cs_6_0", "main",         "g_CompareKeepCS",   "CompareKeepCS",   "CompareKeep"),
    @("cs_6_0", "main",         "g_CompareLampsCS",  "CompareLampsCS",  "CompareLamps"),
    @("cs_6_0", "main",         "g_TerrainMeshCS",     "TerrainMeshCS",     "TerrainMesh"),
    @("cs_6_6", "main",         "g_SoakThumbCS",         "SoakThumbCS",         "SoakThumb")
)
# 0.99.0: several at once, on about a third of the processor's threads (one after another took over a minute)
$dxc = (Resolve-Path $dxc).Path
$atOnce = [Math]::Max(2, [Math]::Floor([Environment]::ProcessorCount / 3))
$failed = 0
$running = @()
function Complete-Finished($list) {
    foreach ($r in $list) {
        if (-not $r.Proc.HasExited) { $r; continue }  # still running: goes back in the list (asked once, so no result is missed)
        if ($r.Proc.ExitCode -ne 0) { Write-Host "FAILED: $($r.Name)"; $script:failed++ }
    }
}
foreach ($j in $jobs) {
    while ($running.Count -ge $atOnce) { Start-Sleep -Milliseconds 30; $running = @(Complete-Finished $running) }
    $define = if ($j.Count -gt 5) { "-D $($j[5]) " } else { "" }  # 0.49.11
    $start = New-Object System.Diagnostics.ProcessStartInfo
    $start.FileName = $dxc
    $start.Arguments = "$define-T $($j[0]) -E $($j[1]) -O3 -Qstrip_debug -Qstrip_reflect -Vn $($j[2]) -Fh src\generated\$($j[3]).h shaders\$($j[4]).hlsl"
    $start.UseShellExecute = $false
    $start.WorkingDirectory = (Get-Location).Path
    $running += [pscustomobject]@{ Name = $j[3]; Proc = [System.Diagnostics.Process]::Start($start) }
}
foreach ($r in $running) { $r.Proc.WaitForExit() }
$running = @(Complete-Finished $running)
Write-Host "shaders: $($jobs.Count - $failed) ok, $failed failed"
exit $failed
