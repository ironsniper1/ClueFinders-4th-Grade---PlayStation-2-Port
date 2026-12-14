<#
  Builds everything aseq-viewer.html needs from the game disc, into extracted\:
    1. tools\Extract-NeResources.ps1   every resource of the disc's RSC\ and INSTALL\ .RSC archives -> extracted\rsc\
    2. tools\Convert-Aseq.ps1          ASEQ animations to PNG cels + sequence.txt       -> extracted\aseq\
    3. tools\Build-AseqViewerIndex.ps1 the viewer's data file                            -> extracted\aseq\index.js
    4. (with -Movies) tools\Convert-Smk.ps1  the Smacker movies to MP4 (needs ffmpeg)   -> extracted\video\
  Then open aseq-viewer.html (double-click it, or run tools\Serve-Viewer.ps1 and browse to http://localhost:8765/).

  Usage: .\Build-Viewer.ps1 -Disc D:\              (D: = the game CD, or a copy of it holding RSC\ and scripts\)
         .\Build-Viewer.ps1 -Disc D:\ -Movies [-FFmpeg C:\ffmpeg\bin\ffmpeg.exe]
  Everything in extracted\ is the game's own data: keep it to yourself, don't commit or publish it.
#>
param(
  [Parameter(Mandatory)] [string] $Disc,
  [switch] $Movies,
  [string] $FFmpeg
)
$ErrorActionPreference = 'Stop'
$rsc = Join-Path $Disc 'RSC'
if (-not (Test-Path $rsc)) { throw "$rsc not found (pass -Disc <the folder holding RSC\>)" }
$ex = Join-Path $PSScriptRoot 'extracted'
$t = Join-Path $PSScriptRoot 'tools'

$inputs = @($rsc)
$inst = Join-Path $Disc 'INSTALL'                  # the installer / autorun archives (AUTORUN, COMMON, SORTER)
if (Test-Path $inst) { $inputs += $inst }
"1/3 extracting resources from $($inputs -join ', ') ..."
& (Join-Path $t 'Extract-NeResources.ps1') -InputPath $inputs -OutDir (Join-Path $ex 'rsc') | Out-Null
"2/3 converting animations ..."
& (Join-Path $t 'Convert-Aseq.ps1') -RscDir (Join-Path $ex 'rsc') -OutDir (Join-Path $ex 'aseq') | Format-List
"3/3 building the viewer index ..."
& (Join-Path $t 'Build-AseqViewerIndex.ps1') -Root $PSScriptRoot
if ($Movies) {
  "movies: converting the Smacker files to MP4 ..."
  $a = @{ Disc = $Disc }; if ($FFmpeg) { $a.FFmpeg = $FFmpeg }
  & (Join-Path $t 'Convert-Smk.ps1') @a | Format-Table Source, Seconds, Audio, Status -AutoSize
}
"done: open $(Join-Path $PSScriptRoot 'aseq-viewer.html')"
