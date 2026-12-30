# GhostGS-V2

Fortnite gameserver baseado no **CoreV2**, de [PongooDev](https://github.com/PongooDev/CoreV2).

## Créditos

- [PongooDev/CoreV2](https://github.com/PongooDev/CoreV2) — base deste projeto (GPL-3.0)
- [PongooDev/Core-Backend](https://github.com/PongooDev/Core-Backend) — backend HTTP usado pelo gameserver
- [PongooDev/Core](https://github.com/PongooDev/Core) — CoreV1

Este repositório não é um fork: os arquivos foram copiados do CoreV2 e passam a ser mantidos aqui.

## Compilação

Requisitos: Windows 10/11, Visual Studio 2022 com workload _Desenvolvimento com C++_, MSVC v143 x64 e Windows 10 SDK.

```
git clone --recursive https://github.com/GhostPLG/GhostGS-V2
```

Abra `Core.sln`, selecione **Release | x64** e compile. Saem em `x64\Release`:

- `Core.dll` — servidor
- `CoreClient.dll` — cliente
- `CoreRedirect.dll` — redireciona o tráfego HTTP do jogo para o Core-Backend

## Uso

Args do servidor: `-CoreMode=BattleRoyale` e `-CoreBackend=http://127.0.0.1:3551`.

## Licença

GPL-3.0 (a mesma do CoreV2).
