<#
  Minimal static file server for the viewer folder (so aseq-viewer.html can be opened over http://).
  The viewer also works by double-clicking the .html file; this is for browsers/panes that block file://.
  Usage: .\tools\Serve-Viewer.ps1 [-Port 8765]   then open http://localhost:8765/aseq-viewer.html
#>
param([int] $Port = 8765)
$root = (Resolve-Path (Split-Path $PSScriptRoot -Parent)).Path
$types = @{ '.html'='text/html; charset=utf-8'; '.js'='text/javascript; charset=utf-8'; '.png'='image/png'; '.wav'='audio/wav';
            '.css'='text/css'; '.json'='application/json'; '.txt'='text/plain; charset=utf-8'; '.md'='text/plain; charset=utf-8' }
$l = New-Object System.Net.HttpListener
$l.Prefixes.Add("http://localhost:$Port/")
$l.Start()
Write-Host "Serving $root at http://localhost:$Port/aseq-viewer.html  (Ctrl+C to stop)"
try {
  while ($l.IsListening) {
    $ctx = $l.GetContext()
    $rel = [Uri]::UnescapeDataString($ctx.Request.Url.AbsolutePath.TrimStart('/'))
    if ($rel -eq '') { $rel = 'aseq-viewer.html' }
    $path = [IO.Path]::GetFullPath((Join-Path $root $rel))
    $res = $ctx.Response
    if ($path.StartsWith($root, [StringComparison]::OrdinalIgnoreCase) -and (Test-Path $path -PathType Leaf)) {
      $ext = [IO.Path]::GetExtension($path).ToLower()
      $res.ContentType = if ($types.ContainsKey($ext)) { $types[$ext] } else { 'application/octet-stream' }
      $bytes = [IO.File]::ReadAllBytes($path)
      $res.ContentLength64 = $bytes.Length
      try { $res.OutputStream.Write($bytes, 0, $bytes.Length) } catch {}
    } else { $res.StatusCode = 404 }
    try { $res.Close() } catch {}
  }
} finally { $l.Stop() }
