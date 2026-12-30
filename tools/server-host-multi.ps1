<#
  server-host-multi.ps1 - sobe os servidores do CoreV2 com uma porta por servidor,
  para rodar solo (7777), duo (7778) e squad (7779) ao mesmo tempo.

  O tools\server-host.ps1 nao tem parametro de porta: ele lanca todos na 7777. Este
  script le aquele arquivo, injeta "-port=<PortBase + indice - 1>" na lista de argumentos
  de cada servidor e executa uma copia temporaria. O resto (injecao do
  CoreRedirect/Core.dll, -caldera, -fltoken, reinicio automatico) continua sendo o do
  server-host.ps1 original, intocado.

  Uso:
    powershell -ExecutionPolicy Bypass -File tools\server-host-multi.ps1
    powershell -ExecutionPolicy Bypass -File tools\server-host-multi.ps1 -Servers 3 -PortBase 7777

  O backend precisa do mapa porta -> modo no .env:
    GAME_SERVERS=7777:Playlist_DefaultSolo,7778:Playlist_DefaultDuo,7779:Playlist_DefaultSquad
#>
param(
    [int]$Servers = 3,
    [int]$PortBase = 7777,
    [string]$Backend = "http://127.0.0.1:3551",
    [string]$BuildDir = "",
    [string]$DllDir = "",
    [switch]$NoRestart
)

$ErrorActionPreference = "Stop"

$hostScript = Join-Path $PSScriptRoot "server-host.ps1"
if (-not (Test-Path -LiteralPath $hostScript)) {
    throw "Nao encontrado: $hostScript"
}

# ReadAllText detecta o BOM (UTF-8, UTF-16 LE/BE) e usa UTF-8 quando nao ha BOM.
# Get-Content -Encoding UTF8 transformava um arquivo em UTF-16 em lixo e o ponto de
# injecao nunca era achado.
$plant = [System.IO.File]::ReadAllText($hostScript)
$nl = if ($plant.Contains("`r`n")) { "`r`n" } else { "`n" }

# A expressao fica literal na copia: e o server-host.ps1 quem avalia, por servidor.
$portLine = '        "-port=$([int]$env:CORE_BASE_PORT + ([int]$Index - 1))",'

$patched = $null

# 1) a lista de argumentos: injeta como primeiro item
$rxArgs = [regex]'(?m)^[ \t]*\$argList\s*=\s*@\([ \t]*\r?$'
$m = $rxArgs.Match($plant)
if ($m.Success) {
    $cut = $m.Index + $m.Length
    $patched = $plant.Substring(0, $cut) + $nl + $portLine + $plant.Substring($cut)
}

# 2) senao, depois da linha do -MpcRegion=
if (-not $patched) {
    $lines = $plant -split "`r?`n"
    $out = New-Object System.Collections.Generic.List[string]
    $done = $false
    foreach ($line in $lines) {
        $out.Add($line)
        if (-not $done -and $line -like '*-MpcRegion=*') {
            $out.Add($portLine)
            $done = $true
        }
    }
    if ($done) { $patched = ($out -join $nl) }
}

# 3) senao, depois do -CoreMode=
if (-not $patched) {
    $lines = $plant -split "`r?`n"
    $out = New-Object System.Collections.Generic.List[string]
    $done = $false
    foreach ($line in $lines) {
        $out.Add($line)
        if (-not $done -and $line -like '*-CoreMode=*') {
            $out.Add($portLine)
            $done = $true
        }
    }
    if ($done) { $patched = ($out -join $nl) }
}

if (-not $patched) {
    $head = $plant
    if ($head.Length -gt 300) { $head = $head.Substring(0, 300) }
    $shown = ($head -replace "`r", "" -replace "`n", " | ")
    throw ("Nao achei onde injetar -port no server-host.ps1 " +
        "(nem `$argList = @(, nem -MpcRegion=, nem -CoreMode=). " +
        "Comeco do arquivo como foi lido: " + $shown)
}

$temp = Join-Path $env:TEMP ("server-host-ports-{0}.ps1" -f [guid]::NewGuid().ToString("N"))
Set-Content -LiteralPath $temp -Value $patched -Encoding UTF8

$labels = @("solo", "duo", "squad")
Write-Host "Servidores: $Servers | porta base: $PortBase | backend: $Backend"
for ($i = 0; $i -lt $Servers; $i++) {
    $mode = if ($i -lt $labels.Count) { $labels[$i] } else { "servidor $($i + 1)" }
    Write-Host ("  [{0}] porta {1} -> {2}" -f ($i + 1), ($PortBase + $i), $mode)
}
Write-Host "Confira o GAME_SERVERS do .env da backend com esse mesmo mapa."

$env:CORE_BASE_PORT = [string]$PortBase

try {
    $params = @{
        Backend = $Backend
        Servers = $Servers
    }
    if ($BuildDir)   { $params.BuildDir  = $BuildDir }
    if ($DllDir)     { $params.DllDir    = $DllDir }
    if ($NoRestart)  { $params.NoRestart = $true }

    & $temp @params
}
finally {
    Remove-Item -LiteralPath $temp -Force -ErrorAction SilentlyContinue
}
