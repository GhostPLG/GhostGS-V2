#pragma once

// Aba de configuracoes do cliente (CoreV2 Settings).
//
// Porte de kkaaaarll/ogfn-custom-settings (12.41) para o Client do GhostGS-V2, com RVAs fixos.
// Hook do registry + colecao CoreV2 + aba propria no menu (AddTab/shim/filtro) + aplicacao por console.
// Sem FOV, crosshair e Simple Edit (decisao do projeto).

namespace CoreV2::SettingsTab
{
    // Instala os hooks (registry de settings e OptionsMenu). Chamar uma vez, na thread do jogo.
    bool Start();

    // Se a colecao CoreV2 ja esta no registry (para log/diagnostico).
    bool IsBuilt();
}
