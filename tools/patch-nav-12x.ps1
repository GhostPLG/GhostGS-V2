# tools/patch-nav-12x.ps1
#
# Libera o caminho que cria nav data para os bots Phoenix/Phoebe no 12.41 (CL-12905909).
#
# SpawnMissingPlayerBotNavigationData comeca com o gate:
#
#   static const bool bVariantShape = AthenaNavSystemClass &&
#       AthenaNavSystemClass->FindPropertyByName(FName(L"NavDataSetVariants", FNAME_Find));
#   if (!bVariantShape || !NavSys || !IsA(AthenaNavSystemClass)) return false;
#
# NavDataSetVariants e propriedade do 13.00+, nao existe no 12.41: bVariantShape fica
# false, a funcao retorna false sem logar nada e o AthenaNavSystem fica sem nav data
# ("0 in all"), com os bots caindo em "condition failed: NavData" a cada tick.
#
# Este script tira so o "!bVariantShape ||" dessa funcao e nao mexe em mais nada.
#
# Uso, na raiz do GhostGS-V2:
#   powershell -ExecutionPolicy Bypass -File tools\patch-nav-12x.ps1
#   git diff   (confira a unica linha alterada)
#   git commit -am "fix(nav): libera SpawnMissingPlayerBotNavigationData no 12.41"
#
# Para desfazer:  git checkout -- FortniteGame\Source\FortniteGame\Private\Athena\AI\AthenaNavSystem.cpp

$ErrorActionPreference = "Stop"

$rel = "FortniteGame\Source\FortniteGame\Private\Athena\AI\AthenaNavSystem.cpp"
$f = Join-Path (Get-Location) $rel

if (-not (Test-Path $f)) {
    Write-Host "nao encontrei $rel -- rode na raiz do GhostGS-V2" -ForegroundColor Red
    exit 1
}

$text = Get-Content -Raw $f

$fn = "SpawnMissingPlayerBotNavigationData(UWorld* World)"
$fnStart = $text.IndexOf($fn)
if ($fnStart -lt 0) {
    Write-Host "nao encontrei a funcao $fn neste arquivo" -ForegroundColor Red
    exit 1
}

$old = "!bVariantShape || !NavSys || !reinterpret_cast<UObject*>(NavSys)->IsA(AthenaNavSystemClass)"
$new = "!NavSys || !reinterpret_cast<UObject*>(NavSys)->IsA(AthenaNavSystemClass)"

$at = $text.IndexOf($old, $fnStart)
if ($at -lt 0) {
    Write-Host "nada a fazer: o gate ja nao exige bVariantShape (ou o trecho mudou)" -ForegroundColor Yellow
    exit 0
}

# confirma que o trecho esta dentro da funcao (antes da proxima definicao de funcao)
$next = $text.IndexOf("\nbool UAthenaNavSystem::", $fnStart + $fn.Length)
if ($next -gt 0 -and $at -gt $next) {
    Write-Host "o gate encontrado esta fora de $fn -- abortando" -ForegroundColor Red
    exit 1
}

$text = $text.Remove($at, $old.Length).Insert($at, $new)
Set-Content -Path $f -Value $text -NoNewline -Encoding UTF8

Write-Host "patch aplicado em $rel" -ForegroundColor Green
Write-Host "linha alterada: if (!NavSys || !reinterpret_cast<UObject*>(NavSys)->IsA(AthenaNavSystemClass))"
Write-Host "compile e teste; no server_log deve aparecer:"
Write-Host "  Battle Royale navigation: ... had no navigation data ... SpawnMissingNavigationData made ..."
