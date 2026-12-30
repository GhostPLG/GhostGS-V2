<#
  server-host-multi.ps1 - sobe os servidores do CoreV2, um por modo:
  1 = solo (playlistId=2, porta 7777), 2 = duo (playlistId=10, porta 7778),
  3 = squad (playlistId=9, porta 7779).

  O tools\server-host.ps1 nao tem porta nem playlist: ele lanca tudo na 7777 e no
  playlistId padrao (2 = solo). Este script le aquele arquivo, injeta na lista de
  argumentos de cada servidor:
    -CoreMap=/Game/Athena/Maps/Athena_Terrain?playlistId=<2|10|9>?Port=<porta>
    -port=<PortBase + indice - 1>
  e executa uma copia temporaria. O resto (injecao do CoreRedirect/Core.dll,
  -caldera, -fltoken, reinicio automatico) continua o do server-host.ps1 original.

  A porta vai na URL do mapa porque o CoreV2 nao trata o switch -port= (nao existe
  no Configuration.cpp dele): todos os servidores subiam em 7777 e dois deles
  falhavam no bind, reiniciando em loop. A URL do mundo e o caminho que a UE le
  para ouvror (Map?listen?Port=7779).

  Uso:
    powershell -ExecutionPolicy Bypass -File tools\server-host-multi.ps1
    powershell -ExecutionPolicy Bypass -File tools\server-host-multi.ps1 -Servers 3 -PortBase 7777

  O backend precisa do mapa porta -> modo no .env:
    GAME_SERVERS=7777:Playlist_DefaultSolo,7778:Playlist_DefaultDuo,7779:Playlist_DefaultSquad
  Ele tambem le attributes.PLAYLISTID_i da sessao, mas GAME_SERVERS e o que garante
  que cada modo vai para a porta certa (inclusive no fallback do matchmaker).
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

$plant = [System.IO.File]::ReadAllText($hostScript)
$nl = if ($plant.Contains("`r`n")) { "`r`n" } else { "`n" }

# Ids de playlist do 7.40: 2 solo, 10 duo, 9 squad (o CoreV2 le o playlistId da URL do
# -CoreMap; a sessao que ele cria sai com attributes.PLAYLISTID_i desse valor).
$playlistIds = @(2, 10, 9)
$modeNames = @("solo", "duo", "squad")

$portLine = '        "-port=$([int]$env:CORE_BASE_PORT + ([int]$Index - 1))",'
$mapLine = '        "-CoreMap=/Game/Athena/Maps/Athena_Terrain?playlistId=$(@(2,10,9)[(([int]$Index - 1) % 3)])?Port=$([int]$env:CORE_BASE_PORT + ([int]$Index - 1))",'

$inject = $portLine + $nl + $mapLine
$patched = $null

# 1) a lista de argumentos: injeta como primeiros itens
$rxArgs = [regex]'(?m)^[ \t]*\$argList\s*=\s*@\([ \t]*\r?$'
$m = $rxArgs.Match($plant)
if ($m.Success) {
    $cut = $m.Index + $m.Length
    $patched = $plant.Substring(0, $cut) + $nl + $inject + $plant.Substring($cut)
}

# 2) senao, depois da linha do -MpcRegion=
if (-not $patched) {
    $lines = $plant -split "`r?`n"
    $out = New-Object System.Collections.Generic.List[string]
    $done = $false
    foreach ($line in $lines) {
        $out.Add($line)
        if (-not $done -and $line -like '*-MpcRegion=*') {
            $out.Add($portLine); $out.Add($mapLine)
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
            $out.Add($portLine); $out.Add($mapLine)
            $done = $true
        }
    }
    if ($done) { $patched = ($out -join $nl) }
}

if (-not $patched) {
    $head = $plant
    if ($head.Length -gt 300) { $head = $head.Substring(0, 300) }
    $shown = ($head -replace "`r", "" -replace "`n", " | ")
    throw ("Nao achei onde injetar -port/-CoreMap no server-host.ps1 " +
        "(nem `$argList = @(, nem -MpcRegion=, nem -CoreMode=). " +
        "Comeco do arquivo como foi lido: " + $shown)
}

$temp = Join-Path $env:TEMP ("server-host-ports-{0}.ps1" -f [guid]::NewGuid().ToString("N"))
Set-Content -LiteralPath $temp -Value $patched -Encoding UTF8

Write-Host "Servidores: $Servers | porta base: $PortBase | backend: $Backend"
for ($i = 0; $i -lt $Servers; $i++) {
    $mode = if ($i -lt $modeNames.Count) { $modeNames[$i] } else { "servidor $($i + 1)" }
    $pid2 = $playlistIds[$i % $playlistIds.Count]
    Write-Host ("  [{0}] porta {1} -> {2} (playlistId {3})" -f ($i + 1), ($PortBase + $i), $mode, $pid2)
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
