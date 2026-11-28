# 重建仓库内的开发知识库（.kb/kb.sqlite）。
#
# 语料 = docs/kb/*.md + docs/*.md + 根目录 *.md + TEST_LIST.md。
# 引擎不复制进仓库，运行时从 DSH 安装目录找（-Engine 可覆盖）。
#
# 用法：
#   pwsh -File tools/kb-build.ps1              # 增量
#   pwsh -File tools/kb-build.ps1 -Force       # 全量重建
#   pwsh -File tools/kb-build.ps1 -DryRun      # 只列出会入库的文件
param(
  [switch]$Force,
  [switch]$DryRun,
  [string]$Engine = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
$kbRoot = Join-Path $repo '.kb'

# --- 找引擎 ---------------------------------------------------------------
if (-not $Engine) {
  # Look for the kb-rag engine: explicit env var first, then the usual install
  # locations of the harness that ships it.
  if ($env:KB_ENGINE) { $Engine = $env:KB_ENGINE }
  else {
    $roots = @()
    if ($env:KB_ENGINE_HOME) { $roots += $env:KB_ENGINE_HOME }
    $roots += (Join-Path $env:LOCALAPPDATA "dsh\profiles")
    $roots += (Join-Path $env:APPDATA "dsh\profiles")
    foreach ($root in $roots) {
      if (-not $root -or -not (Test-Path $root)) { continue }
      $found = Get-ChildItem $root -Recurse -Filter 'kb_engine.py' -ErrorAction SilentlyContinue |
               Select-Object -First 1
      if ($found) { $Engine = $found.FullName; break }
    }
  }
}
if (-not $Engine -or -not (Test-Path $Engine)) {
  throw 'kb_engine.py not found; pass -Engine <path> or set KB_ENGINE'
}
Write-Host "engine: $Engine"

# --- 找 python ------------------------------------------------------------
$python = ''
foreach ($p in @($env:KB_PYTHON, 'python', 'py')) {
  if (-not $p) { continue }
  if ($p -like '*\*') { if (Test-Path $p) { $python = $p; break } }
  else { $cmd = Get-Command $p -ErrorAction SilentlyContinue; if ($cmd) { $python = $cmd.Source; break } }
}
if (-not $python) { throw 'python not found' }
Write-Host "python: $python"

# --- 语料 ----------------------------------------------------------------
$files = @()
$files += Get-ChildItem (Join-Path $repo 'docs\kb') -Filter '*.md' -File -ErrorAction SilentlyContinue
$files += Get-ChildItem (Join-Path $repo 'docs') -Filter '*.md' -File -ErrorAction SilentlyContinue
$files += Get-ChildItem $repo -Filter '*.md' -File -ErrorAction SilentlyContinue
$files = $files | Sort-Object FullName -Unique

if ($files.Count -eq 0) { throw 'no markdown sources found' }
Write-Host "sources: $($files.Count) markdown files"
foreach ($f in $files) { Write-Host ('  ' + $f.FullName.Replace($repo + '\', '')) }
if ($DryRun) { return }

# --- 入库 ----------------------------------------------------------------
# 引擎写死只读 <kb_root>/kb.sqlite，所以直接把 kb_root 指到仓库的 .kb。
New-Item -ItemType Directory -Force -Path $kbRoot | Out-Null
$dbPath = Join-Path $kbRoot 'kb.sqlite'
if ($Force -and (Test-Path $dbPath)) {
  Write-Host 'force: removing existing kb.sqlite'
  Remove-Item $dbPath -Force
}

$req = @{
  kb_root = $kbRoot
  paths   = @($files | ForEach-Object { $_.FullName })
  force   = [bool]$Force
} | ConvertTo-Json -Depth 4 -Compress

$out = $req | & $python $Engine ingest 2>&1
$out | ForEach-Object { Write-Host $_ }

# --- 统计 ----------------------------------------------------------------
$stats = & $python $Engine stats $kbRoot 2>&1
$stats | ForEach-Object { Write-Host $_ }

$size = if (Test-Path $dbPath) { [math]::Round((Get-Item $dbPath).Length / 1MB, 2) } else { 0 }
Write-Host "kb.sqlite: $size MB"
Write-Host 'remember to commit .kb/kb.sqlite together with the markdown changes.'
