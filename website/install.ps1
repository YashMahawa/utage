# Installs Utage on Windows:   irm https://utage.vexlor.dev/install.ps1 | iex
# For your user only, without administrator rights. Source: https://github.com/YashMahawa/utage
& {
  $ErrorActionPreference = 'Stop'; $ProgressPreference = 'SilentlyContinue'
  [Net.ServicePointManager]::SecurityProtocol = 'Tls12'
  $from = if ($env:UTAGE_FROM) { $env:UTAGE_FROM } else { 'https://github.com/YashMahawa/utage/releases/latest/download' }
  $arch = if (($env:PROCESSOR_ARCHITECTURE, $env:PROCESSOR_ARCHITEW6432) -contains 'ARM64') { 'arm64' } else { 'x64' }
  $name = "Utage-windows-$arch-setup.exe"; $file = Join-Path ([IO.Path]::GetTempPath()) $name
  Write-Host 'Downloading Utage'
  $sums = Join-Path ([IO.Path]::GetTempPath()) 'utage-sums.txt'
  Invoke-WebRequest "$from/SHA256SUMS.txt" -OutFile $sums -UseBasicParsing
  Invoke-WebRequest "$from/$name" -OutFile $file -UseBasicParsing
  $want = Get-Content $sums | Where-Object { $_ -match "  $([regex]::Escape($name))$" } | ForEach-Object { $_.Substring(0, 64) }
  Remove-Item $sums
  if (-not $want -or (Get-FileHash $file).Hash -ne $want) { Remove-Item $file; throw 'The download is damaged, please try again.' }
  $setup = Start-Process $file '/VERYSILENT /SUPPRESSMSGBOXES /NORESTART /UPDATE=settings' -PassThru
  $setup.WaitForExit() # -Wait would also wait for Utage itself
  if ($setup.ExitCode) { throw "The installer stopped with code $($setup.ExitCode)." }
  Remove-Item $file
  Write-Host 'Installed. Play a song and press Alt+K.'
}
