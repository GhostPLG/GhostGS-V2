# tools/patch-boot-settings.ps1
#
# Liga a aba de configuracoes (CustomSettings) no Boot.cpp do Client.
#
# Sem isto o codigo compila e entra na DLL, mas ninguem chama SettingsTab::Start(), entao o hook
# do FortGameSettingRegistry nunca e instalado e nada aparece nas Configuracoes do jogo.
#
# O script:
#  1. adiciona #include "CustomSettings/SettingsTab.h";
#  2. chama CoreV2::SettingsTab::Start(); dentro do GameThread::Enqueue, depois do
#     ABuildingSMActor::HookClientVTables(); (na thread do jogo, com o engine ja de pe).
#
# Uso, na raiz do GhostGS-V2:
#   git pull
#   powershell -ExecutionPolicy Bypass -File tools\patch-boot-settings.ps1
#   git diff
#   (recompile o Client)

$ErrorActionPreference = "Stop"

$root = Get-Location
try { $root = (Get-Location).ProviderPath } catch {}
$f = Join-Path $root "Client\Boot.cpp"

if (-not (Test-Path $f)) {
    Write-Host "nao encontrei Client\Boot.cpp -- rode na raiz do GhostGS-V2" -ForegroundColor Red
    exit 1
}

$text = Get-Content -Raw $f
$changed = $false

if ($text -notmatch 'CustomSettings/SettingsTab\.h') {
    $anchor = '#include "UI/FortUITeamInfo.h"'
    if ($text.IndexOf($anchor) -lt 0) {
        Write-Host "nao achei o include $anchor no Boot.cpp" -ForegroundColor Red
        exit 1
    }
    $text = $text.Replace($anchor, $anchor + "`r`n#include `"CustomSettings/SettingsTab.h`"")
    Write-Host "include de SettingsTab.h adicionado" -ForegroundColor Green
    $changed = $true
} else {
    Write-Host "include de SettingsTab.h ja existe" -ForegroundColor Yellow
}

if ($text -notmatch 'SettingsTab::Start\s*\(') {
    $call = '        CoreV2::SettingsTab::Start();'
    $anchor2 = 'ABuildingSMActor::HookClientVTables();'
    if ($text.IndexOf($anchor2) -lt 0) {
        Write-Host "nao achei ABuildingSMActor::HookClientVTables(); no Boot.cpp" -ForegroundColor Red
        exit 1
    }
    $text = $text.Replace($anchor2, $anchor2 + "`r`n" + $call)
    Write-Host "CoreV2::SettingsTab::Start() adicionado no GameThread::Enqueue" -ForegroundColor Green
    $changed = $true
} else {
    Write-Host "SettingsTab::Start() ja e chamado no Boot.cpp" -ForegroundColor Yellow
}

if ($changed) {
    Set-Content -Path $f -Value $text -NoNewline -Encoding UTF8
    Write-Host "Boot.cpp atualizado. Recompile o Client (Release x64) e rode o jogo."
    Write-Host "Depois olhe %LOCALAPPDATA%\CoreV2\client-settings.log (o log do Settings vai la, nao no log do launcher)."
} else {
    Write-Host "nada a fazer no Boot.cpp"
}
