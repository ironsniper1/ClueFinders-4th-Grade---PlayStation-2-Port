<#
  Convert the Smacker (.smk) videos on the disc to MP4 (H.264 + AAC) at native resolution.
  Output mirrors the source folders: extracted\video\<RSC|Demos|...>\<name>.mp4, plus video.csv with stream info.
  Needs ffmpeg and ffprobe (on PATH, or pass -FFmpeg).
  Usage: .\Convert-Smk.ps1 -Disc D:\ [-FFmpeg path\to\ffmpeg.exe] [-Crf 16]
#>
param(
  [Parameter(Mandatory)] [string] $Disc,
  [string] $FFmpeg,
  [int] $Crf = 16,
  [string] $Root = (Split-Path $PSScriptRoot -Parent)
)
$ErrorActionPreference = 'Stop'
if (-not $FFmpeg) {
  $cmd = Get-Command ffmpeg -ErrorAction SilentlyContinue
  $FFmpeg = if ($cmd) { $cmd.Source } else { Get-ChildItem "$env:USERPROFILE\.tools" -Recurse -Filter ffmpeg.exe -ErrorAction SilentlyContinue | Select-Object -First 1 -ExpandProperty FullName }
}
if (-not $FFmpeg -or -not (Test-Path $FFmpeg)) { throw 'ffmpeg not found; pass -FFmpeg' }
$ffprobe = Join-Path (Split-Path $FFmpeg) 'ffprobe.exe'
$cf4 = (Resolve-Path $Disc).Path.TrimEnd('\')
$out = Join-Path $Root 'extracted\video'
$rows = foreach ($f in Get-ChildItem $cf4 -Recurse -File -Include *.smk | Where-Object { $_.FullName -notlike "$Root*" }) {
  $rel = $f.FullName.Substring($cf4.Length + 1)
  $dst = Join-Path $out ([IO.Path]::ChangeExtension($rel, '.mp4'))
  New-Item -ItemType Directory -Force (Split-Path $dst) | Out-Null
  $info = & $ffprobe -v error -show_entries 'stream=codec_type,width,height,r_frame_rate,sample_rate,channels:format=duration' -of json $f.FullName | ConvertFrom-Json
  $v = $info.streams | Where-Object codec_type -eq 'video' | Select-Object -First 1
  $hasAudio = [bool]($info.streams | Where-Object codec_type -eq 'audio')
  $args = @('-hide_banner', '-loglevel', 'error', '-y', '-i', $f.FullName,
            '-map', '0:v:0', '-c:v', 'libx264', '-crf', "$Crf", '-preset', 'slow', '-pix_fmt', 'yuv420p',
            '-vf', 'pad=ceil(iw/2)*2:ceil(ih/2)*2')
  if ($hasAudio) { $args += @('-map', '0:a:0?', '-c:a', 'aac', '-b:a', '160k') }
  $args += @('-movflags', '+faststart', $dst)
  & $FFmpeg @args
  $ok = $LASTEXITCODE -eq 0 -and (Test-Path $dst)
  [pscustomobject]@{
    Source = $rel; Mp4 = $dst.Substring($Root.Length + 1); Width = $v.width; Height = $v.height
    Fps = $v.r_frame_rate; Seconds = [math]::Round([double]$info.format.duration, 1); Audio = $hasAudio
    SizeKB = if ($ok) { [math]::Round((Get-Item $dst).Length / 1KB) } else { 0 }; Status = if ($ok) { 'ok' } else { "ffmpeg exit $LASTEXITCODE" }
  }
}
$rows | Export-Csv (Join-Path $out 'video.csv') -NoTypeInformation
$rows
