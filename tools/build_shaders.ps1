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
    @("cs_6_6", "LightCopy",    "g_RtLightCopyCS",       "RtLightCopyCS",       "RtReflectDebug"),
    @("cs_6_6", "LampGrid",     "g_RtLampGridCS",        "RtLampGridCS",        "RtReflectDebug"),
    @("cs_6_6", "ScreenLearnRefl", "g_RtScreenReflCS",   "RtScreenReflCS",      "RtReflectDebug"),
    @("cs_6_6", "CoverCheck",     "g_RtCoverCheckCS",     "RtCoverCheckCS",      "RtReflectDebug"),
    @("cs_6_6", "ScreenLearnGi",   "g_RtScreenGiCS",     "RtScreenGiCS",        "RtReflectDebug"),
    @("cs_6_6", "FogShadow",       "g_RtFogShadowCS",    "RtFogShadowCS",       "RtReflectDebug"),
    @("cs_6_6", "SteamShadow8",    "g_RtSteamShadow8CS",  "RtSteamShadow8CS",  "RtReflectDebug"),
    @("cs_6_6", "SteamShadow16",   "g_RtSteamShadow16CS", "RtSteamShadow16CS", "RtReflectDebug"),
    @("cs_6_6", "RrGuides",     "g_RtRrGuidesCS",        "RtRrGuidesCS",        "RtReflectDebug"),
    @("cs_6_0", "main",         "g_TerrainMeshCS",     "TerrainMeshCS",     "TerrainMesh"),
    @("cs_6_6", "main",         "g_SoakThumbCS",         "SoakThumbCS",         "SoakThumb")
)
$failed = 0
foreach ($j in $jobs) {
    $defines = @(); if ($j.Count -gt 5) { $defines = @("-D", $j[5]) }  # 0.49.11
    & $dxc @defines -T $j[0] -E $j[1] -O3 -Qstrip_debug -Qstrip_reflect -Vn $j[2] -Fh "src\generated\$($j[3]).h" "shaders\$($j[4]).hlsl"
    if ($LASTEXITCODE -ne 0) { Write-Host "FAILED: $($j[3])"; $failed++ }
}
Write-Host "shaders: $($jobs.Count - $failed) ok, $failed failed"
exit $failed
