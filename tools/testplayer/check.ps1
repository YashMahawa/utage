# Runs Utage against the test player on a real desktop, checks what it sees and takes pictures.
$ErrorActionPreference = 'Stop'
if (-not $env:CI) { throw "This replaces Utage's settings, so it only runs on a build machine" }
New-Item -ItemType Directory -Force shots | Out-Null
.\build\Release\romanisation-test.exe; if ($LASTEXITCODE) { throw 'romanisation' }
Copy-Item -Recurse out run
gh release download 26.3.3 -R mmozeiko/build-mesa -p mesa-llvmpipe-x64-26.3.3.7z -D $env:RUNNER_TEMP
7z e "$env:RUNNER_TEMP\mesa-llvmpipe-x64-26.3.3.7z" opengl32.dll -orun -y | Out-Null
Set-DisplayResolution -Width 1920 -Height 1080 -Force -ErrorAction SilentlyContinue
$u = "$PWD\run\Utage.exe"
function status { cmd /c "`"$u`" --status > status.json"; Get-Content status.json -Raw | ConvertFrom-Json }
Add-Type -AssemblyName System.Windows.Forms, System.Drawing
function shot($n) {
  $b = [System.Windows.Forms.Screen]::PrimaryScreen.Bounds
  $i = New-Object System.Drawing.Bitmap $b.Width, $b.Height; $g = [System.Drawing.Graphics]::FromImage($i)
  $g.CopyFromScreen(0, 0, 0, 0, $i.Size); $i.Save("$PWD\shots\$n.png"); $g.Dispose(); $i.Dispose()
}
function alive($n) {
  if (-not $app.HasExited) { return }
  "after $n it had ended with code 0x{0:X8}" -f $app.ExitCode
  Start-Sleep 3
  $e = Get-WinEvent -FilterHashtable @{LogName='Application'; Id=1000} -MaxEvents 1 -ErrorAction SilentlyContinue; $e.Message
  if ($e.Message -match 'offset: 0x([0-9a-f]+)') {
    $sym = Get-ChildItem "$env:ProgramFiles\Microsoft Visual Studio","$env:ProgramFiles\LLVM" -Recurse -Filter llvm-symbolizer.exe -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($sym) { & $sym.FullName --obj=build\Release\Utage.exe --relative-address "0x$($Matches[1])" }
  }
  throw "Utage ended by itself"
}
function mem($n) { alive $n; "$n`: {0:n1} MB private" -f ((Get-Process Utage | Select-Object -First 1).PrivateMemorySize64 / 1MB) }
New-Item -ItemType Directory -Force "$env:APPDATA\Utage" | Out-Null; '{"keep_ready":5}' | Set-Content "$env:APPDATA\Utage\settings.json"
Start-Process .\build\Release\utage-testplayer.exe -ArgumentList "$PWD\packaging\icon\png\512.png", "$PWD\player.log"
$app = Start-Process $u '--background' -PassThru; $null = $app.Handle; Start-Sleep 5
mem 'waiting'
$p = Get-Process Utage; $c = $p.TotalProcessorTime.TotalMilliseconds; Start-Sleep 5; $p.Refresh(); "processor while waiting: {0:n1} ms in 5 s" -f ($p.TotalProcessorTime.TotalMilliseconds - $c)
shot 'desktop'
Start-Process $u '--show'; Start-Sleep -Milliseconds 900; shot 'opening'; Start-Sleep 6; shot 'player'
$s = status; $s | ConvertTo-Json -Compress
if ($s.title -ne 'Blinding Lights' -or -not $s.playing -or -not $s.showing) { throw 'Utage did not follow the player' }
if (-not $s.cover) { throw 'no cover' }
Start-Process $u '--play-pause'; Start-Sleep 1; Start-Process $u '--next'; Start-Sleep 1
$heard = (Get-Content player.log) -join ', '; "player heard: $heard"
if ($heard -notmatch 'pause' -or $heard -notmatch 'next') { throw 'commands did not arrive' }
Start-Process $u '--hide'; Start-Sleep 2; shot 'closed'; mem 'just closed'; Start-Sleep 6; mem 'released'
Start-Process $u '--settings'; Start-Sleep 4; shot 'settings'; mem 'settings open'
Start-Process $u '--quit'; Start-Sleep 3
if (Get-Process Utage -ErrorAction SilentlyContinue) { throw 'did not quit' }
