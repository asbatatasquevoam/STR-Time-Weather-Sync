# Changelog

Todas as mudanças notáveis neste projeto serão documentadas neste arquivo.

O formato segue [Keep a Changelog](https://keepachangelog.com/pt-BR/1.1.0/) e o versionamento segue [Semantic Versioning 2.0.0](https://semver.org/lang/pt-BR/).

## [0.1.0-alpha.1] - 2026-12-21

### Adicionado
- Estrutura inicial do plugin SKSE standalone `STRTimeWeatherSync` usando **CommonLibSSE-NG** (compatível com Skyrim SE/AE `1.6.1170` e `1.7.104` via Address Library).
- Arquitetura **Host/Client via UDP (Winsock2)** projetada para redes LAN virtuais como **ZeroTier** (porta padrão `10579`, ao lado da porta `10578` do Skyrim Together Reborn).
- Protocolo binário versionado (`STRW` v1) com handshake `ClientHello`, heartbeat e broadcast de snapshot completo de clima e tempo.
- Resolvedor de FormID independente de Load Order (`PluginName + LocalFormID`, com suporte a `.esm`, `.esp` e `.esl`/light plugins).
- Sincronização direta via memória em `RE::Sky` e `RE::Calendar`:
  - `currentWeather`, `lastWeather` e `currentWeatherPct` (mantendo o blend exato de climas no **ENB Helper SE/Plus**).
  - `GameHour` com *soft-sync* (ajuste suave de timescale para evitar saltos de sombra no EVLaS) e *hard-sync* para drifts maiores.
  - `GameYear`, `GameMonth`, `GameDay` e `GameDaysPassed` (mantendo estações do **Cathedral Weathers** e fases da lua do **Moons And Stars** sincronizadas).
  - `windSpeed` e `windAngle`.
- Reaplicação automática do estado climático em carregamento de célula (`TESCellFullyLoadedEvent`) e `PostLoadGame`, evitando dessincronia ao sair de interiores.
- Arquivo de configuração `STRTimeWeatherSync.ini`, script de liberação de firewall (`scripts/allow_firewall_udp.ps1`) e empacotador MO2 (`scripts/build.ps1`).
- Pipeline de build automático via GitHub Actions (`.github/workflows/build.yml`).

### Limitações Conhecidas (Alpha)
- Raios procedurais do *Storm Lightning (Minty Lightning 2019)* ainda são locais no cliente.
- Filtros locais de *Cathedral - Meditation* devem ser configurados igualmente por todos os jogadores (sincronização automática de Globals prevista para `0.2.0-alpha`).
- O Host precisa estar em um Worldspace exterior para transmitir o estado do céu; transferência automática de autoridade quando o Host entra em interior está prevista para `0.2.0-alpha`.
