# STR Time & Weather Sync

Plugin **SKSE** standalone (`STRTimeWeatherSync.dll`) para **Skyrim Together Reborn** que sincroniza tempo, calendário, clima e transições de clima entre jogadores — garantindo que todos com o mesmo mod de clima e o mesmo preset de **ENB** vejam o mesmo visual em tempo real, de forma **Plug & Play via ZeroTier / LAN**.

> **Status:** `v0.1.2-alpha.1` (Pre-release com instalador FOMOD — protocolo `v2`)

---

## O que este mod sincroniza

- **Clima ativo (`currentWeather`):** resolvido por `PluginName + LocalFormID` (funciona com `.esm`, `.esp` e `.esl` mesmo com Load Order diferente entre jogadores).
- **Transição de clima (`lastWeather` + `currentWeatherPct`):** replica o progresso exato do blend entre climas para o **ENB Helper SE / Plus** misturar os `.ini` do ENB de forma idêntica em todos os PCs.
- **Hora do dia (`GameHour` e `TimeScale`):**
  - Drift pequeno (`<= 5 min` in-game): *soft-sync* ajustando o `TimeScale` suavemente, evitando saltos nas sombras volumétricas (**EVLaS**) e na curva *Time of Day* do ENB.
  - Drift grande (`> 5 min`, ex: loading screen ou fast travel): *hard-sync* direto.
- **Calendário completo (`GameYear`, `GameMonth`, `GameDay`, `GameDaysPassed`):** mantém estações (ex: *Cathedral Weathers*) e fases da lua (ex: *Moons And Stars*) sincronizadas.
- **Vento (`windSpeed` e `windAngle`)** e **reaplicação automática ao sair de interiores** (`TESCellFullyLoadedEvent`).
- **Filtro por Worldspace:** só aplica clima se Host e Client estiverem no mesmo Worldspace (ex: Tamriel vs. Solstheim).

---

## Requisitos

- **Skyrim Special Edition / Anniversary Edition** (`1.6.1170` ou `1.7.104`)
- **SKSE64** compatível com a versão do jogo
- **Address Library for SKSE Plugins** (All in One)
- **Skyrim Together Reborn**
- Mesmo mod de clima (e mesmo preset de ENB, se usado) em todos os jogadores
- Rede LAN ou **ZeroTier** entre os jogadores

---

## Instalação Plug & Play (MO2 + FOMOD)

1. Baixe `STRTimeWeatherSync-v0.1.2-alpha.1.zip` na página de [Releases](https://github.com/asbatatasquevoam/STR-Time-Weather-Sync/releases).
2. Instale o `.zip` no **Mod Organizer 2** — o assistente **FOMOD** abrirá automaticamente perguntando:
   - **Tela 1 — Papel na Sessão:**
     - **Auto — Plug & Play via ZeroTier (Recomendado):** se `SkyrimTogetherServer.exe` estiver aberto no PC, inicia como **Host**; caso contrário, inicia como **Player (Client)** e descobre o IP do Host automaticamente no ZeroTier via UDP broadcast (`10579`). No single-player fica em standby sem alterar o jogo.
     - **Host:** força o PC a sempre operar como Host.
     - **Player / Client:** força o PC a sempre operar como Client com auto-descoberta no ZeroTier (sem digitar IP).
   - **Tela 2 — Opções Adicionais:**
     - **Script de Firewall (`Tools\allow_firewall_udp.ps1`):** recomendado no PC do Host caso o Firewall do Windows bloqueie a porta UDP `10579`.
     - **Debug Logging:** ativa logs detalhados sem precisar editar o `.ini`.
3. Ative o mod no MO2 e jogue. **Não é necessário editar o `.ini` manualmente.**

### Ajuste recomendado no servidor do STR
Em `STServer.ini` do `SkyrimTogetherServer`, mantenha:
```ini
bSyncPlayerCalendar=true
```

---

## Referência do `STRTimeWeatherSync.ini` (Avançado / Opcional)

Se quiser customizar manualmente em `SKSE\Plugins\STRTimeWeatherSync.ini`:

| Seção | Chave | Padrão | Função |
| :--- | :--- | :--- | :--- |
| `[Network]` | `Mode` | `Auto` | `Auto`, `Host`, `Client` ou `Disabled`. |
| `[Network]` | `HostIP` | `auto` | `auto` usa auto-descoberta no ZeroTier; ou informe um IPv4 fixo (ex: `10.147.20.1`). |
| `[Network]` | `AutoDiscoverHost` | `true` | Ativa broadcast UDP nas sub-redes ativas (incluindo ZeroTier) para localizar o Host. |
| `[Network]` | `Port` | `10579` | Porta UDP do sync (ao lado da `10578` do STR). |
| `[Network]` | `SyncIntervalMs` | `500` | Intervalo de envio de snapshots do Host (ms). Trocas de clima são enviadas na hora. |
| `[Sync]` | `SyncWeather` | `true` | Sincroniza o clima ativo (`currentWeather`). |
| `[Sync]` | `SyncWeatherTransition` | `true` | Sincroniza `lastWeather` e `currentWeatherPct` (essencial para ENB Helper). |
| `[Sync]` | `SyncTime` | `true` | Sincroniza `GameHour` e `TimeScale`. |
| `[Sync]` | `SyncCalendar` | `true` | Sincroniza ano, mês, dia e dias passados. |
| `[Sync]` | `SyncWind` | `true` | Sincroniza velocidade e ângulo do vento. |
| `[Sync]` | `RequireSameWorldspace` | `true` | Só aplica o clima se Host e Client estiverem no mesmo Worldspace. |
| `[Sync]` | `ReapplyOnCellLoad` | `true` | Reaplica o último clima do Host ao carregar célula exterior / sair de interiores. |
| `[Time]` | `SoftSyncThresholdMinutes` | `5.0` | Limite (minutos in-game) para usar ajuste suave de `TimeScale` antes do snap direto. |
| `[Logging]` | `DebugLogging` | `false` | Registra cada pacote e aplicação no log (também ativável via FOMOD). |

---

## Como verificar se está funcionando

Log do plugin:
```text
Documents\My Games\Skyrim Special Edition\SKSE\STRTimeWeatherSync.log
```

- **No Host:** `UDP Host listening on 0.0.0.0:10579` e, quando um jogador entrar, `Client connected from <IP_ZEROTIER>:<PORTA>`.
- **No Client:** `Auto-discovered Host at <IP_ZEROTIER>:10579 (ZeroTier/LAN)!`.
- **Se o Client não encontrar o Host:** execute `Tools\allow_firewall_udp.ps1` como Administrador no PC do Host para liberar a porta UDP `10579`.

---

## Limitações conhecidas (`v0.1.1-alpha.1`)

- **Host em interior:** quando o Host entra em um interior (dungeon/casa), o broadcast de clima pausa até ele voltar ao exterior.
- **Filtros locais de mods de clima:** opções salvas no save do jogador (ex: *Cathedral - Meditation*) ainda precisam ser escolhidas igualmente por cada jogador.
- **Raios procedurais:** mods de raio aleatório no cliente (ex: *Storm Lightning / Minty*) continuam locais.
