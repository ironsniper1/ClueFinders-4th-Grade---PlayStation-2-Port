<#
  Convert extracted ASEQ resources to PNG cels + a sequence description.
  Palette choice per resource: RRGB with the same id in the same archive; else the highest-id RRGB <= the
  resource id in the same archive; else the highest-id RRGB <= id from any *P archive (scene palette); else common:2.

  Usage: .\Convert-Aseq.ps1 [-RscDir ..\extracted\rsc] [-OutDir ..\extracted\aseq] [-Filter 'cba1*']
#>
param(
  [string] $RscDir = (Join-Path (Split-Path $PSScriptRoot -Parent) 'extracted\rsc'),
  [string] $OutDir = (Join-Path (Split-Path $PSScriptRoot -Parent) 'extracted\aseq'),
  [string] $Filter = '*'
)
$ErrorActionPreference = 'Stop'
$OutDir = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutDir)
if (-not ('Cf4.Aseq' -as [type])) {
  Add-Type -Path (Join-Path $PSScriptRoot 'AseqTool.cs') -ReferencedAssemblies System.Drawing
}

# palette index
$pals = foreach ($f in Get-ChildItem $RscDir -Recurse -File -Filter *.bin | Where-Object { $_.Directory.Name -eq 'RRGB' }) {
  [pscustomobject]@{ Archive = $f.Directory.Parent.Name; Id = [int]$f.BaseName; Path = $f.FullName }
}
$palCache = @{}
function Get-Pal([string]$path) {
  if (-not $palCache.ContainsKey($path)) { $palCache[$path] = [Cf4.Rrgb]::Load([IO.File]::ReadAllBytes($path)) }
  $palCache[$path]
}
$scenePals = $pals | Where-Object { $_.Archive -match '[Pp]$' } | Sort-Object Id
$commonPal = $pals | Where-Object { $_.Archive -eq 'common' } | Select-Object -First 1
function Find-Pal([string]$archive, [int]$id) {
  $own = $pals | Where-Object { $_.Archive -eq $archive -and $_.Id -le $id } | Sort-Object Id | Select-Object -Last 1
  if ($own) { return $own }
  $sc = $scenePals | Where-Object { $_.Id -le $id } | Select-Object -Last 1
  if ($sc -and ($id - $sc.Id) -lt 1000) { return $sc }
  return $commonPal
}

$stats = [ordered]@{ Resources = 0; Cels = 0; CelErrors = 0; ParseErrors = 0 }
$errors = New-Object System.Collections.Generic.List[string]
foreach ($arc in Get-ChildItem $RscDir -Directory -Filter $Filter) {
  $aseqDir = Join-Path $arc.FullName 'ASEQ'
  if (-not (Test-Path $aseqDir)) { continue }
  foreach ($f in Get-ChildItem $aseqDir -File -Filter *.bin) {
    $stats.Resources++
    $id = [int]$f.BaseName
    $dst = Join-Path $OutDir (Join-Path $arc.Name $f.BaseName)
    try {
      $a = [Cf4.Aseq]::Load([IO.File]::ReadAllBytes($f.FullName), $true)
    } catch {
      $stats.ParseErrors++; $errors.Add("$($arc.Name)\$($f.Name): $($_.Exception.InnerException.Message)"); continue
    }
    New-Item -ItemType Directory -Force $dst | Out-Null
    $pe = Find-Pal $arc.Name $id
    $pal = Get-Pal $pe.Path
    for ($i = 0; $i -lt $a.Cels.Count; $i++) {
      $c = $a.Cels[$i]; $stats.Cels++
      if ($c.Error) { $stats.CelErrors++; $errors.Add("$($arc.Name)\$id cel $i : $($c.Error)") }
      # explicit $null test: a 1-byte array holding 0 is falsy in PowerShell (1x1 placeholder cels exist)
      if ($null -ne $c.Pixels) { [Cf4.AseqExport]::SavePng($c, $pal, (Join-Path $dst ('cel{0:D3}.png' -f $i))) }
    }
    $info = "palette: $($pe.Archive)\RRGB\$($pe.Id)`n" + [Cf4.AseqExport]::Describe($a)
    [IO.File]::WriteAllText((Join-Path $dst 'sequence.txt'), $info)
  }
}
[IO.File]::WriteAllLines((Join-Path $OutDir 'errors.txt'), $errors)
[pscustomobject]$stats
