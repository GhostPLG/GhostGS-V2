# tools/add-customsettings-to-vcxproj.ps1
#
# O build via MSBuild ja compila os arquivos do CustomSettings (eles entravam pelo
# Client\Directory.Build.targets), mas o Visual Studio so mostra na Solution Explorer o que
# esta listado no Client.vcxproj.
#
# Este script:
#  1. adiciona os 3 .cpp (com PrecompiledHeader=NotUsing) e os 4 .h ao Client.vcxproj;
#  2. cria o filtro "CustomSettings" no Client.vcxproj.filters (a pasta aparece na arvore do VS);
#  3. remove o Client\Directory.Build.targets, para nao compilar os mesmos .cpp duas vezes.
#
# Uso, na raiz do GhostGS-V2:
#   git pull
#   powershell -ExecutionPolicy Bypass -File tools\add-customsettings-to-vcxproj.ps1
#   git diff --stat
# (depois recarregue a solucao no Visual Studio)

$ErrorActionPreference = "Stop"

$root = Get-Location
try { $root = (Get-Location).ProviderPath } catch {}
$vcxproj = Join-Path $root "Client\Client.vcxproj"
$filters = Join-Path $root "Client\Client.vcxproj.filters"
$targets = Join-Path $root "Client\Directory.Build.targets"

if (-not (Test-Path $vcxproj)) {
    Write-Host "nao encontrei Client\Client.vcxproj -- rode na raiz do GhostGS-V2" -ForegroundColor Red
    exit 1
}

$text = Get-Content -Raw $vcxproj

if ($text -match 'CustomSettings\\CustomSettings\.cpp') {
    Write-Host "o CustomSettings ja esta no Client.vcxproj" -ForegroundColor Yellow
} else {
    $group = @'
  <ItemGroup>
    <ClCompile Include="CustomSettings\CustomSettings.cpp">
      <PrecompiledHeader>NotUsing</PrecompiledHeader>
    </ClCompile>
    <ClCompile Include="CustomSettings\SettingsEngine.cpp">
      <PrecompiledHeader>NotUsing</PrecompiledHeader>
    </ClCompile>
    <ClCompile Include="CustomSettings\SettingsTab.cpp">
      <PrecompiledHeader>NotUsing</PrecompiledHeader>
    </ClCompile>
    <ClInclude Include="CustomSettings\CustomSettings.h" />
    <ClInclude Include="CustomSettings\SettingsEngine.h" />
    <ClInclude Include="CustomSettings\Settings1241.h" />
    <ClInclude Include="CustomSettings\SettingsTab.h" />
  </ItemGroup>
'@

    $at = $text.LastIndexOf('</Project>')
    if ($at -lt 0) {
        Write-Host "nao achei </Project> no Client.vcxproj" -ForegroundColor Red
        exit 1
    }
    $text = $text.Substring(0, $at) + $group + $text.Substring($at)
    Set-Content -Path $vcxproj -Value $text -NoNewline -Encoding UTF8
    Write-Host "CustomSettings adicionado ao Client.vcxproj (3 .cpp + 4 .h)" -ForegroundColor Green
}

if (Test-Path $filters) {
    $ft = Get-Content -Raw $filters
    if ($ft -match 'CustomSettings\\CustomSettings\.cpp') {
        Write-Host "o CustomSettings ja esta no Client.vcxproj.filters" -ForegroundColor Yellow
    } else {
        $fgroup = @'
  <ItemGroup>
    <Filter Include="CustomSettings">
      <UniqueIdentifier>{a3f6c2e1-5b7d-4f18-9c2a-6d4e8b1f0a73}</UniqueIdentifier>
    </Filter>
  </ItemGroup>
  <ItemGroup>
    <ClCompile Include="CustomSettings\CustomSettings.cpp">
      <Filter>CustomSettings</Filter>
      <PrecompiledHeader>NotUsing</PrecompiledHeader>
    </ClCompile>
    <ClCompile Include="CustomSettings\SettingsEngine.cpp">
      <Filter>CustomSettings</Filter>
      <PrecompiledHeader>NotUsing</PrecompiledHeader>
    </ClCompile>
    <ClCompile Include="CustomSettings\SettingsTab.cpp">
      <Filter>CustomSettings</Filter>
      <PrecompiledHeader>NotUsing</PrecompiledHeader>
    </ClCompile>
    <ClInclude Include="CustomSettings\CustomSettings.h">
      <Filter>CustomSettings</Filter>
    </ClInclude>
    <ClInclude Include="CustomSettings\SettingsEngine.h">
      <Filter>CustomSettings</Filter>
    </ClInclude>
    <ClInclude Include="CustomSettings\Settings1241.h">
      <Filter>CustomSettings</Filter>
    </ClInclude>
    <ClInclude Include="CustomSettings\SettingsTab.h">
      <Filter>CustomSettings</Filter>
    </ClInclude>
  </ItemGroup>
'@
        $at = $ft.LastIndexOf('</Project>')
        if ($at -lt 0) {
            Write-Host "nao achei </Project> no Client.vcxproj.filters" -ForegroundColor Red
        } else {
            $ft = $ft.Substring(0, $at) + $fgroup + $ft.Substring($at)
            Set-Content -Path $filters -Value $ft -NoNewline -Encoding UTF8
            Write-Host "filtro CustomSettings criado no Client.vcxproj.filters" -ForegroundColor Green
        }
    }
}

if (Test-Path $targets) {
    Remove-Item $targets -Force
    Write-Host "removido Client\Directory.Build.targets (evita compilar duas vezes)" -ForegroundColor Green
}

Write-Host "pronto. Recarregue a solucao no Visual Studio (File > Close Solution e abrir de novo, ou clique com botao direito na solucao > Reload)."
Write-Host "A pasta CustomSettings deve aparecer no projeto Client."
