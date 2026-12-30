<#
  server-host-multi.ps1 - sobe os servidores do CoreV2 com uma porta por servidor,
  para rodar solo (7777), duo (7778) e squad (7779) ao mesmo tempo.

  O tools\server-host.ps1 nao tem parametro de porta: ele lanca todos na 7777. Este
  script le aquele arquivo, injeta "-port=<PortBase + indice - 1>" na linha de comando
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

$plant = Get-Content -Raw -LiteralPath $hostScript -Encoding UTF8

$anchor = '"-MpcRegion=$Region",'
if ($plant.IndexOf($anchor) -lt 0) {
    throw "O server-host.ps1 mudou: nao achei a linha $anchor para injetar -port"
}

# A expressao fica literal dentro da copia: e avaliada pelo server-host.ps1, por servidor.
$inject = $anchor + ' "-port=$([int]$env:CORE_BASE_PORT + ([int]$Index - 1))",'
$patched = $plant.Replace($anchor, $inject)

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
