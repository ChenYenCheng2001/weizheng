# Install wz (weizheng) for the current user and teach Claude Code to use it. No administrator rights.
#   irm https://raw.githubusercontent.com/ChenYenCheng2001/weizheng/main/install.ps1 | iex
# Changes three things: the install folder, the user PATH, and the file .claude\rules\wz.md in your home folder.
# Environment: WZ_VERSION (default: latest), WZ_PREFIX (default: %LOCALAPPDATA%\weizheng),
#   WZ_NO_PATH=1 and WZ_NO_AGENT=1 skip the last two, WZ_BASE_URL (download folder, for testing).

function Add-ToUserPath([string]$dir, [string]$keyName = 'Environment') {
  $key = [Microsoft.Win32.Registry]::CurrentUser.OpenSubKey($keyName, $true)
  try {
    # Unexpanded, and written back with its own type, so that entries like %USERPROFILE%\bin survive.
    $old = [string]$key.GetValue('Path', '', 'DoNotExpandEnvironmentNames')
    if (($old -split ';') -contains $dir) { return $false }
    $kind = if ($key.GetValueNames() -contains 'Path') { $key.GetValueKind('Path') } else { 'ExpandString' }
    $key.SetValue('Path', $(if ($old) { "$dir;$old" } else { $dir }), $kind)
    return $true
  } finally { $key.Close() }
}

function Install-Wz {
  $ErrorActionPreference = 'Stop'
  $ProgressPreference = 'SilentlyContinue'
  [Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12
  $repo = 'ChenYenCheng2001/weizheng'
  $arch = if ($env:PROCESSOR_ARCHITEW6432) { $env:PROCESSOR_ARCHITEW6432 } else { $env:PROCESSOR_ARCHITECTURE }
  if ($arch -ne 'AMD64') { throw "no Windows build for $arch yet; build from source: https://github.com/$repo" }

  $version = $env:WZ_VERSION
  if (-not $version) { $version = (Invoke-RestMethod "https://api.github.com/repos/$repo/releases/latest").tag_name }
  $version = $version -replace '^v', ''
  $name = "weizheng-$version-windows-x86_64"
  $base = if ($env:WZ_BASE_URL) { $env:WZ_BASE_URL } else { "https://github.com/$repo/releases/download/v$version" }
  $prefix = if ($env:WZ_PREFIX) { $env:WZ_PREFIX } else { Join-Path $env:LOCALAPPDATA 'weizheng' }

  $tmp = Join-Path ([IO.Path]::GetTempPath()) ("wz-install-" + [Guid]::NewGuid())
  New-Item -ItemType Directory $tmp | Out-Null
  try {
    Write-Host "downloading $name.zip ..."
    Invoke-WebRequest -UseBasicParsing "$base/$name.zip" -OutFile "$tmp\wz.zip"
    Invoke-WebRequest -UseBasicParsing "$base/SHA256SUMS" -OutFile "$tmp\SHA256SUMS"
    $line = Get-Content "$tmp\SHA256SUMS" | Where-Object { $_ -match ("\s\*?" + [regex]::Escape("$name.zip") + '$') }
    if (-not $line) { throw "$name.zip is not listed in SHA256SUMS" }
    if ((Get-FileHash "$tmp\wz.zip" -Algorithm SHA256).Hash -ne ($line -split '\s+')[0]) { throw "checksum mismatch for $name.zip" }
    Expand-Archive "$tmp\wz.zip" $tmp
    New-Item -ItemType Directory -Force $prefix | Out-Null
    Copy-Item "$tmp\$name\*" $prefix -Recurse -Force
  } finally { Remove-Item $tmp -Recurse -Force -ErrorAction SilentlyContinue }

  $bin = Join-Path $prefix 'bin'
  Write-Host "installed $(& "$bin\wz.exe" --version) -> $bin"
  if (-not $env:WZ_NO_PATH) {
    if (Add-ToUserPath $bin) {
      # Setting any user variable tells running programs that the environment changed.
      [Environment]::SetEnvironmentVariable('WZ_INSTALL', '1', 'User')
      [Environment]::SetEnvironmentVariable('WZ_INSTALL', $null, 'User')
      Write-Host 'added to your PATH (new terminals)'
    }
    if (($env:Path -split ';') -notcontains $bin) { $env:Path = "$bin;$env:Path" }
  }
  $claude = Join-Path $HOME '.claude'
  if ($env:WZ_NO_AGENT) { }
  elseif (Test-Path $claude) {
    New-Item -ItemType Directory -Force "$claude\rules" | Out-Null
    Copy-Item "$prefix\agent\wz.md" "$claude\rules\wz.md" -Force
    Write-Host "Claude Code will use it in every project: $claude\rules\wz.md"
  }
  else { Write-Host "other agents: add the text of $prefix\agent\wz.md to their instructions" }
  Write-Host 'done. Restart your terminal and agent, then try: wz run -- whoami'
}

Install-Wz
