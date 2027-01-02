#pragma once

// Aba de configuracoes do cliente (CoreV2 Settings).
//
// Porte de kkaaaarll/ogfn-custom-settings (12.41) para o Client do GhostGS-V2, com RVAs fixos.
// Passo 1: hook do UFortGameSettingRegistry::OnInitialize + criacao/registro da colecao.
// Sem FOV, crosshair e Simple Edit (decisao do projeto).

namespace CoreV2::SettingsTab
{
    // Instala o hook do registry de settings. Chamar uma vez, na thread do jogo (Start() do Boot).
    bool Start();

    // Se a colecao CoreV2 ja esta no registry (para log/diagnostico).
    bool IsBuilt();
}
