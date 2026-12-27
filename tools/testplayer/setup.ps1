# Installs dist\Utage-windows-x64-setup.exe with the public script, lets the app update itself from a local
# release, and removes it. Without the signing key (forks) the update part is skipped.
$ErrorActionPreference = 'Stop'
$rel = New-Item -ItemType Directory -Force "$env:RUNNER_TEMP\rel"; $name = 'Utage-windows-x64-setup.exe'
Copy-Item "dist\$name" $rel
$sum = (Get-FileHash "$rel\$name").Hash.ToLower()
[IO.File]::WriteAllText("$rel\SHA256SUMS.txt", "Utage 9.9.9`n$sum  $name`n")
'{"tag_name":"v9.9.9"}' | Set-Content "$rel\latest.json"
$web = Start-Process python "-m http.server 8917 --bind 127.0.0.1 -d `"$rel`"" -PassThru -WindowStyle Hidden
$env:UTAGE_FROM = $env:UTAGE_UPDATE_FROM = 'http://127.0.0.1:8917'
$exe = "$env:LOCALAPPDATA\Programs\Utage\Utage.exe"
function Running { @(Get-CimInstance Win32_Process -Filter "Name='Utage.exe'" | Where-Object ExecutablePath -eq $exe) }
function Until($what, $test) { for ($i = 0; $i -lt 40; $i++) { if (& $test) { Write-Host "ok: $what (${i}s)"; return }; Start-Sleep 1 }; Get-Process | Where-Object Name -like '*tage*' | Format-Table Id, Name, WorkingSet64, MainWindowTitle | Out-String | Write-Host; Says; Start-Process $exe '--status' -Wait -RedirectStandardOutput status.txt; Get-Content status.txt | Write-Host; Get-ChildItem "$env:LOCALAPPDATA\Utage\Cache\art" -ErrorAction SilentlyContinue | Out-String | Write-Host; Test-Path "$env:SystemRoot\System32\mfreadwrite.dll" | Write-Host; throw "not within 40 s: $what" }
function Says { # the text in Utage's own windows, such as a message box
  Add-Type -AssemblyName UIAutomationClient, UIAutomationTypes
  Running | ForEach-Object {
    $c = New-Object Windows.Automation.PropertyCondition([Windows.Automation.AutomationElement]::ProcessIdProperty, [int]$_.ProcessId)
    [Windows.Automation.AutomationElement]::RootElement.FindAll('Descendants', $c) | ForEach-Object { Write-Host "window text: $($_.Current.Name)" }
  }
}
try {
  Start-Sleep 2
  Invoke-Expression (Get-Content -Raw website\install.ps1)
  Until 'installed and started' { Running }
  if (-not (Test-Path "$([Environment]::GetFolderPath('Programs'))\Utage.lnk")) { throw 'no Start menu entry' }
  # These machines have no graphics driver: without this one, Utage says so in a message and waits for a click.
  Start-Sleep 3; Says; Stop-Process -Id (Running).ProcessId -Force; Until 'closed' { -not (Running) }
  Copy-Item run\opengl32.dll (Split-Path $exe); Start-Process $exe '--background'; Until 'started again' { Running }
  $song = Start-Process "build\Release\utage-testplayer.exe" -PassThru -WindowStyle Hidden
  Start-Process $exe '--show' -Wait
  Until 'animated cover plays' { Start-Process $exe '--status' -Wait -RedirectStandardOutput status.txt; (Get-Content -Raw status.txt) -match '"moving":true' }
  Start-Process $exe '--hide' -Wait; Stop-Process $song
  if ($env:KEY) {
    [IO.File]::WriteAllText("$env:RUNNER_TEMP\k.pem", ($env:KEY -replace "`r", '').Trim() + "`n")
    & "$env:ProgramFiles\Git\usr\bin\openssl.exe" pkeyutl -sign -rawin -inkey "$env:RUNNER_TEMP\k.pem" -in "$rel\SHA256SUMS.txt" -out "$rel\SHA256SUMS.txt.sig"
    Remove-Item "$env:RUNNER_TEMP\k.pem"
    $old = (Running)[0].ProcessId
    Start-Process $exe '--update' -Wait
    Until 'updated and started again' { $r = Running; $r -and $r[0].ProcessId -ne $old }
  }
  Start-Process "$env:LOCALAPPDATA\Programs\Utage\unins000.exe" '/VERYSILENT /SUPPRESSMSGBOXES' -Wait
  Until 'removed' { -not (Test-Path $exe) }
} finally { Stop-Process $web }
