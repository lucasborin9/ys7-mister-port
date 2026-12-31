# PPSSPP as the reference: starts it (portable, in ppsspp\), presses buttons by script, saves pictures, closes it again.
#   powershell -ExecutionPolicy Bypass -File tools\debug\ppsspp.ps1 -Script tools\debug\load.ref -Out <folder>
# Script lines: "<seconds from the start> press <button> [frames]" | "... hold <button> 0|1" | "... stick <x> <y>" | "... shot <name>"
param([string]$Script, [string]$Out, [int]$Port = 8137)
$ErrorActionPreference = 'Stop'; $repo = Split-Path (Split-Path $PSScriptRoot); $pp = Join-Path $repo 'ppsspp'
$iso = (Get-ChildItem (Join-Path $repo 'iso') -Filter *.iso | Select-Object -First 1).FullName
New-Item -ItemType Directory -Force $Out | Out-Null
$sys = Join-Path $pp 'memstick\PSP\SYSTEM'; $sav = Join-Path $pp 'memstick\PSP\SAVEDATA'
if (-not (Test-Path (Join-Path $sys 'ppsspp.ini'))) {
    New-Item -ItemType Directory -Force $sys, $sav | Out-Null
    $ini = "[General]`r`nFirstRun = False`r`nCheckForNewVersion = False`r`nRemoteISOPort = $Port`r`nRemoteDebuggerOnStartup = True`r`nRemoteDebuggerLocal = True`r`n[Graphics]`r`nInternalResolution = 1`r`nFullScreen = False`r`n[Sound]`r`nEnable = False`r`n"
    [IO.File]::WriteAllText((Join-Path $sys 'ppsspp.ini'), $ini)
    Get-ChildItem (Join-Path $repo 'saves') -Directory | ForEach-Object { Copy-Item $_.FullName $sav -Recurse }
}
$p = Start-Process (Join-Path $pp 'PPSSPPWindows64.exe') -ArgumentList "`"$iso`"" -PassThru; $none = [Threading.CancellationToken]::None
try {
    $t0 = Get-Date; $ws = $null
    while (-not $ws) { try { $c = New-Object Net.WebSockets.ClientWebSocket; $c.Options.AddSubProtocol('debugger.ppsspp.org'); $c.ConnectAsync("ws://127.0.0.1:$Port/debugger", $none).Wait(); $ws = $c }
        catch { if (((Get-Date) - $t0).TotalSeconds -gt 20) { throw 'PPSSPP does not answer' }; Start-Sleep -Milliseconds 200 } }
    function Send-Msg($o) { $b = [Text.Encoding]::UTF8.GetBytes((ConvertTo-Json $o -Compress)); $ws.SendAsync((New-Object 'ArraySegment[byte]' (, $b)), 'Text', $true, $none).Wait() }
    $buf = New-Object byte[] 1048576
    function Read-Msg { $m = New-Object IO.MemoryStream; do { $r = $ws.ReceiveAsync((New-Object 'ArraySegment[byte]' (, $buf)), $none); $r.Wait(); $m.Write($buf, 0, $r.Result.Count) } until ($r.Result.EndOfMessage); [Text.Encoding]::UTF8.GetString($m.ToArray()) }
    foreach ($l in Get-Content $Script) {
        if ($l -match '^\s*(#|$)') { continue }; $w = $l.Trim() -split '\s+'; $wait = [double]$w[0] - ((Get-Date) - $t0).TotalSeconds; if ($wait -gt 0) { Start-Sleep -Milliseconds ([int]($wait * 1000)) }
        switch ($w[1]) {
            'press' { $n = 5; if ($w.Count -gt 3) { $n = [int]$w[3] }; Send-Msg @{ event = 'input.buttons.press'; button = $w[2]; duration = $n } }
            'hold' { Send-Msg @{ event = 'input.buttons.send'; buttons = @{ $w[2] = ($w[3] -eq '1') } } }
            'stick' { Send-Msg @{ event = 'input.analog.send'; x = [double]$w[2]; y = [double]$w[3] } }
            'shot' { Send-Msg @{ event = 'cpu.stepping' }; do { $m = Read-Msg } until ($m -match '"event":\s*"cpu.stepping"')   # a picture needs the game paused
                Send-Msg @{ event = 'gpu.buffer.screenshot'; type = 'uri' }; do { $m = Read-Msg } until ($m -match '"event":\s*"(gpu.buffer.screenshot|error)"')
                if ($m -match 'base64,([A-Za-z0-9+/=\\]+)') { [IO.File]::WriteAllBytes((Join-Path $Out ($w[2] + '.png')), [Convert]::FromBase64String($Matches[1].Replace('\', ''))) } else { Write-Output ("no picture: " + $m.Substring(0, [Math]::Min(200, $m.Length))) }; Send-Msg @{ event = 'cpu.resume' } } } }
} finally { if (-not $p.HasExited) { Stop-Process -Id $p.Id } }
Get-ChildItem $Out -Filter *.png | ForEach-Object { "$($_.Name) $($_.Length)" }
