<#
  Dumps every resource from 16-bit NE (Win16) resource DLLs such as the
  ClueFinders 4th Grade *.RSC archives.

  Output: <OutDir>\<archive>\<TYPE>\<ID>.<ext>
    - Standard types use their names (BITMAP, ICON, STRING, RCDATA, ...).
    - Custom numeric types are written as T_<hex>.
    - BITMAP resources get a BITMAPFILEHEADER prepended so they open as .bmp.
  A manifest.csv is written per archive.

  Usage: .\Extract-NeResources.ps1 -InputPath ..\..\RSC -OutDir ..\extracted\rsc
#>
param(
  [Parameter(Mandatory)] [string[]] $InputPath,
  [Parameter(Mandatory)] [string]   $OutDir
)

$ErrorActionPreference = 'Stop'
# .NET file APIs resolve relative paths against the process directory, not $PWD
$OutDir = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutDir)

$stdTypes = @{
  1='CURSOR'; 2='BITMAP'; 3='ICON'; 4='MENU'; 5='DIALOG'; 6='STRING'; 7='FONTDIR'
  8='FONT'; 9='ACCELERATOR'; 10='RCDATA'; 11='MESSAGETABLE'; 12='GROUP_CURSOR'
  14='GROUP_ICON'; 15='NAMETABLE'; 16='VERSION'
}

function Read-PascalString([byte[]]$b, [int]$off) {
  $len = $b[$off]
  return [Text.Encoding]::ASCII.GetString($b, $off + 1, $len)
}

function Get-SafeName([string]$s) {
  foreach ($c in [IO.Path]::GetInvalidFileNameChars()) { $s = $s.Replace($c, '_') }
  return $s
}

$files = foreach ($p in $InputPath) {
  if (Test-Path $p -PathType Container) { Get-ChildItem $p -File -Filter *.RSC } else { Get-Item $p }
}

$summary = @()
$usedNames = @{}   # case-insensitive by default
foreach ($f in $files) {
  $b = [IO.File]::ReadAllBytes($f.FullName)
  if ($b.Length -lt 0x40 -or $b[0] -ne 0x4D -or $b[1] -ne 0x5A) { Write-Warning "$($f.Name): not MZ, skipped"; continue }
  $ne = [BitConverter]::ToInt32($b, 0x3C)
  if ($ne -le 0 -or $ne + 0x40 -gt $b.Length -or $b[$ne] -ne 0x4E -or $b[$ne+1] -ne 0x45) {
    Write-Warning "$($f.Name): not an NE image, skipped"; continue
  }
  $rt = $ne + [BitConverter]::ToUInt16($b, $ne + 0x24)
  $shift = [BitConverter]::ToUInt16($b, $rt)
  $pos = $rt + 2
  # Windows paths are case-insensitive: RSC\common.RSC and INSTALL\COMMON.RSC would share a folder
  $arcName = Get-SafeName $f.BaseName
  if ($usedNames.ContainsKey($arcName) -and $usedNames[$arcName] -ne $f.FullName) { $arcName = "$arcName@$($f.Directory.Name)" }
  $usedNames[$arcName] = $f.FullName
  $arcDir = Join-Path $OutDir $arcName
  $rows = New-Object System.Collections.Generic.List[object]

  while ($true) {
    $typeId = [BitConverter]::ToUInt16($b, $pos)
    if ($typeId -eq 0) { break }
    $count = [BitConverter]::ToUInt16($b, $pos + 2)
    $pos += 8
    if ($typeId -band 0x8000) {
      $t = $typeId -band 0x7FFF
      $typeName = if ($stdTypes.ContainsKey([int]$t)) { $stdTypes[[int]$t] } else { 'T_{0:X4}' -f $t }
    } else {
      $typeName = Get-SafeName (Read-PascalString $b ($rt + $typeId))
    }
    $typeDir = Join-Path $arcDir $typeName
    [void][IO.Directory]::CreateDirectory($typeDir)

    for ($i = 0; $i -lt $count; $i++) {
      $off   = [int][BitConverter]::ToUInt16($b, $pos)     -shl $shift
      $len   = [int][BitConverter]::ToUInt16($b, $pos + 2) -shl $shift
      $flags = [BitConverter]::ToUInt16($b, $pos + 4)
      $rid   = [BitConverter]::ToUInt16($b, $pos + 6)
      $pos  += 12
      $idName = if ($rid -band 0x8000) { '{0}' -f ($rid -band 0x7FFF) } else { Get-SafeName (Read-PascalString $b ($rt + $rid)) }

      if ($off + $len -gt $b.Length) { $len = [Math]::Max(0, $b.Length - $off) }
      $data = New-Object byte[] $len
      [Array]::Copy($b, $off, $data, 0, $len)

      $ext = 'bin'
      if ($typeName -eq 'BITMAP' -and $len -ge 40) {
        # Prepend BITMAPFILEHEADER
        $hdrSize = [BitConverter]::ToInt32($data, 0)
        $bpp = [BitConverter]::ToUInt16($data, 14)
        $clrUsed = [BitConverter]::ToInt32($data, 32)
        $pal = if ($bpp -le 8) { ($(if ($clrUsed) { $clrUsed } else { 1 -shl $bpp })) * 4 } else { 0 }
        $fh = New-Object byte[] 14
        $fh[0] = 0x42; $fh[1] = 0x4D
        [BitConverter]::GetBytes([int](14 + $len)).CopyTo($fh, 2)
        [BitConverter]::GetBytes([int](14 + $hdrSize + $pal)).CopyTo($fh, 10)
        $data = $fh + $data
        $ext = 'bmp'
      } elseif ($len -ge 4) {
        $magic = [Text.Encoding]::ASCII.GetString($data, 0, 4)
        switch -Regex ($magic) {
          '^RIFF' { $ext = 'wav' }
          '^SMK'  { $ext = 'smk' }
          '^BM'   { $ext = 'bmp' }
          '^FORM' { $ext = 'aif' }
        }
      }
      $outFile = Join-Path $typeDir "$idName.$ext"
      [IO.File]::WriteAllBytes($outFile, $data)
      $rows.Add([pscustomobject]@{ Type=$typeName; Id=$idName; Offset=('0x{0:X}' -f $off); Length=$len; Flags=('0x{0:X4}' -f $flags); File=$outFile.Substring($arcDir.Length + 1) })
    }
  }
  # A NAMETABLE (type 15) maps numeric type ordinals to names, e.g. 0xFF01 -> ASEQ.
  # Entry: u16 size, u16 typeOrd, u16 idOrd, char typeName[] NUL, char idName[] NUL
  $nt = Join-Path $arcDir 'NAMETABLE\1.bin'
  if (Test-Path $nt) {
    $n = [IO.File]::ReadAllBytes($nt); $p = 0; $map = @{}
    while ($p + 6 -le $n.Length) {
      $sz = [BitConverter]::ToUInt16($n, $p); if ($sz -lt 7) { break }
      $tOrd = [BitConverter]::ToUInt16($n, $p + 2)
      $e = $p + 6; $s = $e; while ($s -lt $n.Length -and $n[$s] -ne 0) { $s++ }
      $tName = [Text.Encoding]::ASCII.GetString($n, $e, $s - $e)
      if ($tName -and -not $map.ContainsKey($tOrd)) { $map[$tOrd] = Get-SafeName $tName }
      $p += $sz
    }
    foreach ($k in $map.Keys) {
      $old = 'T_{0:X4}' -f ($k -band 0x7FFF)
      $src = Join-Path $arcDir $old
      if (Test-Path $src) {
        $new = $map[$k]; $dst = Join-Path $arcDir $new
        if (Test-Path $dst) { $new = "$new`_$old"; $dst = Join-Path $arcDir $new }
        Rename-Item $src $new
        foreach ($r in $rows) { if ($r.Type -eq $old) { $r.Type = $new; $r.File = $r.File -replace "^$old\\", "$new\" } }
      }
    }
  }
  $rows | Export-Csv (Join-Path $arcDir 'manifest.csv') -NoTypeInformation
  $summary += [pscustomobject]@{ Archive=$f.Name; Resources=$rows.Count; Types=(($rows | Group-Object Type | ForEach-Object { "$($_.Name):$($_.Count)" }) -join ' ') }
}
$summary
