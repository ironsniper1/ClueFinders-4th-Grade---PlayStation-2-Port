<#
  Writes extracted\aseq\index.js (sequence data for aseq-viewer.html).
  Run after Convert-Aseq.ps1. Palette per resource is read back from each sequence.txt so it matches the PNGs.
#>
param(
  [string] $Root = (Split-Path $PSScriptRoot -Parent)
)
$ErrorActionPreference = 'Stop'
if (-not ('Cf4.AseqIndex' -as [type])) {
  Add-Type -Path (Join-Path $PSScriptRoot 'AseqTool.cs') -ReferencedAssemblies System.Drawing
}
$aseqOut = Join-Path $Root 'extracted\aseq'
$pal = @{}
foreach ($s in Get-ChildItem $aseqOut -Recurse -Filter sequence.txt) {
  $pal["$($s.Directory.Parent.Name)|$($s.Directory.Name)"] = ((Get-Content $s.FullName -TotalCount 1) -replace '^palette: ', '')
}
$fn = [Func[string, int, string]] { param($arc, $id) $p = $pal["$arc|$id"]; if ($p) { $p } else { '' } }
$js = [Cf4.AseqIndex]::Build((Join-Path $Root 'extracted\rsc'), $fn)
[IO.File]::WriteAllText((Join-Path $aseqOut 'index.js'), $js)
"index.js: {0:N1} MB" -f ((Get-Item (Join-Path $aseqOut 'index.js')).Length / 1MB)
