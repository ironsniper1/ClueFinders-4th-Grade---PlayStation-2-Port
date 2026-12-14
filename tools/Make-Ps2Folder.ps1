<#
  Puts together the folder the PS2 build runs from: CF4.ELF plus the disc's RSC\ and scripts\ folders.
  Copy the result, named CF4PS2, to the top of a USB stick, MX4SIO or MMCE SD card, or the HDD's __common
  partition, and start CF4.ELF from a homebrew launcher such as wLaunchELF (see CF4PS2\README.txt).

  Usage: .\Make-Ps2Folder.ps1 -Disc D:\ -Destination E:\CF4PS2        (D: = the game CD, E: = the USB stick / SD card)
         .\Make-Ps2Folder.ps1 -Disc D:\ -Destination ..\ps2folder     (a local folder, e.g. for PCSX2's host:)
  -Disc is the root of the original game disc (or a copy of it): the folder that holds RSC\ and scripts\.
#>
param(
  [Parameter(Mandatory)] [string] $Destination,
  [Parameter(Mandatory)] [string] $Disc
)
$ErrorActionPreference = 'Stop'
$elf = Join-Path $PSScriptRoot '..\build\ps2\CF4.ELF'
if (-not (Test-Path $elf)) { throw "Build it first: make ps2 (in WSL, in the repository root)" }
New-Item -ItemType Directory -Force $Destination | Out-Null
Copy-Item $elf (Join-Path $Destination 'CF4.ELF') -Force
foreach ($d in 'RSC', 'scripts') {
  $src = Join-Path $Disc $d
  if (-not (Test-Path $src)) { throw "$src not found (pass -Disc <disc root>)" }
  robocopy $src (Join-Path $Destination $d) /E /NFL /NDL /NJH /NJS /NP | Out-Null
  if ($LASTEXITCODE -ge 8) { throw "robocopy failed copying $d ($LASTEXITCODE)" }
}
$global:LASTEXITCODE = 0   # robocopy uses 1-7 for success
$mb = (Get-ChildItem $Destination -Recurse -File | Measure-Object Length -Sum).Sum / 1MB
$readme = Join-Path $PSScriptRoot '..\dist\README.txt'
if (Test-Path $readme) { Copy-Item $readme (Join-Path $Destination 'README.txt') -Force }
"{0} ready ({1:N0} MB). Start CF4.ELF from it on the PS2." -f $Destination, $mb
