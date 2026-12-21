# Changelog

Todas as mudanças notáveis neste projeto serão documentadas neste arquivo.

O formato segue [Keep a Changelog](https://keepachangelog.com/pt-BR/1.1.0/) e o versionamento segue [Semantic Versioning 2.0.0](https://semver.org/lang/pt-BR/).

## [0.1.3-alpha.1] - 2026-12-21

### Corrigido
- **Dessincronia de nuvens/clima escuro no Client:** alterado `Sky::ForceWeather` para `override = true` (travando `overrideWeather` contra interferência de `TESRegion` e do Weather Sync nativo do Party Leader no Skyrim Together Reborn).
- **Resíduo de clima anterior no blend:** limpeza explícita de `sky->lastWeather = nullptr` quando `currentWeatherPct >= 0.995f`, evitando que camadas de nuvens escuras de tempestades anteriores continuem misturadas no céu e no ENB Helper.

---

## [0.1.2-alpha.1] - 2026-12-21

### Corrigido
- **Erro `REL/Relocation.h(1115): failed to open address library file` no Skyrim SE `1.7.104` (SKSE `2.3.1`):** migrado o build do port legado do `vcpkg-colorglass` para o **`alandtse/CommonLibSSE-NG v22.2.0`**, adicionando suporte nativo ao Address Library `versionlib-1-7-104-0.bin` (mantendo compatibilidade com `1.6.1170` e `1.5.97`).

---

## [0.1.1-alpha.1] - 2026-12-21

### Adicionado
- **Instalador FOMOD interativo para Mod Organizer 2** (`fomod/info.xml` + `fomod/ModuleConfig.xml`): ao instalar o `.zip` no MO2, o assistente pergunta automaticamente o papel do jogador (**Auto Plug & Play**, **Host** ou **Player/Client**) e opções extras (**Script de Firewall UDP 10579** e **Debug Logging**), eliminando a necessidade de editar `.ini` manualmente.
- **Modo `Auto` (Plug & Play):** detecta automaticamente se `SkyrimTogetherServer.exe` está em execução no PC para iniciar como **Host**; caso contrário, inicia como **Client** com auto-descoberta ativada.
- **Auto-descoberta de Host na LAN / ZeroTier (Protocolo `v2`):** novos pacotes `DiscoverHost` e `HostAnnounce` enviados por broadcast direcionado para todas as sub-redes IPv4 ativas do Windows (incluindo a interface virtual do ZeroTier via `iphlpapi`), permitindo que os Players encontrem o Host automaticamente sem digitar IP.
- **Re-descoberta automática:** se o Host ficar offline ou mudar de sessão, os Clients retomam a busca automaticamente e ficam em standby silencioso durante o single-player.
- **Ativação de Debug via flag (`STRTimeWeatherSync_Debug.flag`):** permite habilitar logs detalhados direto pelo FOMOD sem alterar o `.ini`.

### Alterado
- Protocolo binário atualizado de `v1` para `v2` (requer que Host e Clients atualizem juntos para `v0.1.1-alpha.1`).
- Padrão de `Mode` alterado de `Disabled` para `Auto` e `HostIP` para `auto`.

---

## [0.1.0-alpha.1] - 2026-12-21

### Adicionado
- Estrutura inicial do plugin SKSE standalone `STRTimeWeatherSync` usando **CommonLibSSE-NG** (compatível com Skyrim SE/AE `1.6.1170` e `1.7.104` via Address Library).
- Arquitetura **Host/Client via UDP (Winsock2)** para redes LAN virtuais como **ZeroTier** (porta padrão `10579`).
- Resolvedor de FormID independente de Load Order (`PluginName + LocalFormID`, com suporte a `.esm`, `.esp` e `.esl`).
- Sincronização direta via memória em `RE::Sky` e `RE::Calendar`: `currentWeather`, `lastWeather`, `currentWeatherPct` (blend do ENB Helper), `GameHour` com soft/hard-sync, calendário completo, vento e reaplicação automática ao sair de interiores (`TESCellFullyLoadedEvent`).
