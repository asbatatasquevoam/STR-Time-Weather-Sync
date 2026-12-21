# STR Time & Weather Sync

Plugin **SKSE** standalone (`STRTimeWeatherSync.dll`) para **Skyrim Together Reborn** que sincroniza tempo, calendário, clima e transições de clima entre jogadores — garantindo que todos com o mesmo mod de clima e o mesmo preset de **ENB** vejam o mesmo visual em tempo real.

> **Status:** `v0.1.0-alpha.1` (em fase de testes — protocolo `v1`)

---

## O que este mod sincroniza

O sync nativo do Skyrim Together Reborn não replica todos os estados internos de `RE::Sky` e `RE::Calendar` que mods de clima modernos e o **ENB Helper** utilizam. Este plugin lê o estado real da memória do jogo do **Host** e aplica nos **Clients**:

- **Clima ativo (`currentWeather`):** resolvido por `PluginName + LocalFormID` (funciona com `.esm`, `.esp` e `.esl` mesmo que o Load Order entre jogadores não seja idêntico).
- **Transição de clima (`lastWeather` + `currentWeatherPct`):** sincroniza o progresso exato do blend entre climas para que o **ENB Helper SE / Plus** misture os `.ini` do ENB de forma idêntica em todos os PCs.
- **Hora do dia (`GameHour` e `TimeScale`):**
  - Diferenças pequenas (`<= 5 min` in-game): *soft-sync* ajustando o `TimeScale` suavemente, evitando saltos bruscos nas sombras volumétricas (**EVLaS**) e na curva *Time of Day* do ENB.
  - Diferenças grandes (`> 5 min`, ex: loading screen ou fast travel): *hard-sync* direto.
- **Calendário completo (`GameYear`, `GameMonth`, `GameDay`, `GameDaysPassed`):** mantém estações (ex: *Cathedral Weathers*) e fases da lua/céu noturno (ex: *Moons And Stars*) alinhados.
- **Vento (`windSpeed` e `windAngle`)** e **reaplicação automática ao sair de interiores** (`TESCellFullyLoadedEvent`).
- **Filtro por Worldspace:** só aplica clima se o Client estiver no mesmo Worldspace do Host (ex: Tamriel vs. Solstheim).

---

## Requisitos

- **Skyrim Special Edition / Anniversary Edition** (`1.6.1170` ou `1.7.104`)
- **SKSE64** compatível com a versão do jogo
- **Address Library for SKSE Plugins** (All in One)
- **Skyrim Together Reborn**
- Todos os jogadores devem usar o **mesmo mod de clima** (e o **mesmo preset de ENB**, caso usem ENB)
- Rede LAN ou **ZeroTier** entre os jogadores

---

## Instalação e Configuração (MO2 + ZeroTier)

1. Baixe o `.zip` da release (ou do artefato gerado na aba **Actions** do GitHub) e instale normalmente no **Mod Organizer 2**.
2. Edite o arquivo `SKSE\Plugins\STRTimeWeatherSync.ini` dentro do mod instalado:

### No PC do Host (Líder da sessão)
```ini
[Network]
Mode = Host
BindAddress = 0.0.0.0
Port = 10579
```
> O plugin do próprio Host atua como servidor UDP na porta `10579` (sem executável separado). Como `0.0.0.0` escuta em todas as interfaces, o **ZeroTier** funciona automaticamente sem precisar abrir portas no roteador.
>
> Caso o Firewall do Windows bloqueie a entrada UDP, execute `scripts\allow_firewall_udp.ps1` como Administrador no PC do Host.

### Nos PCs dos Clients (Demais jogadores)
```ini
[Network]
Mode = Client
HostIP = 10.147.XX.XX   ; IPv4 do ZeroTier do Host (o mesmo usado no STR)
Port = 10579
```

### Ajuste recomendado no servidor do STR
No arquivo `STServer.ini` do `SkyrimTogetherServer`, deixe ativado:
```ini
bSyncPlayerCalendar=true
```

---

## Referência do `STRTimeWeatherSync.ini`

| Seção | Chave | Padrão | Função |
| :--- | :--- | :--- | :--- |
| `[Network]` | `Mode` | `Disabled` | `Host`, `Client` ou `Disabled`. |
| `[Network]` | `BindAddress` | `0.0.0.0` | Endereço local onde o Host escuta (`0.0.0.0` = todas as interfaces, incluindo ZeroTier). |
| `[Network]` | `HostIP` | `10.147.20.1` | IPv4 do Host no ZeroTier (usado apenas no modo `Client`). |
| `[Network]` | `Port` | `10579` | Porta UDP do sync (padrão ao lado da `10578` do STR). |
| `[Network]` | `SyncIntervalMs` | `500` | Intervalo de envio de snapshots do Host (ms). Mudanças de clima são enviadas imediatamente. |
| `[Sync]` | `SyncWeather` | `true` | Sincroniza o clima ativo (`currentWeather`). |
| `[Sync]` | `SyncWeatherTransition` | `true` | Sincroniza `lastWeather` e `currentWeatherPct` (essencial para ENB Helper). |
| `[Sync]` | `SyncTime` | `true` | Sincroniza `GameHour` e `TimeScale`. |
| `[Sync]` | `SyncCalendar` | `true` | Sincroniza ano, mês, dia e dias passados. |
| `[Sync]` | `SyncWind` | `true` | Sincroniza velocidade e ângulo do vento. |
| `[Sync]` | `RequireSameWorldspace` | `true` | Só aplica o clima se Host e Client estiverem no mesmo Worldspace. |
| `[Sync]` | `ReapplyOnCellLoad` | `true` | Reaplica o último clima do Host ao carregar célula exterior / sair de interiores. |
| `[Time]` | `SoftSyncThresholdMinutes` | `5.0` | Limite (em minutos in-game) para usar ajuste suave de `TimeScale` em vez de snap direto. |
| `[Time]` | `IgnoreDriftMinutes` | `0.35` | Margem de diferença de tempo ignorada. |
| `[Logging]` | `DebugLogging` | `false` | Registra cada pacote enviado/recebido no log para diagnóstico. |

---

## Como verificar se está funcionando

O log do plugin fica em:
```text
Documents\My Games\Skyrim Special Edition\SKSE\STRTimeWeatherSync.log
```

- **No Host:** deve aparecer `UDP Host listening on 0.0.0.0:10579` e, quando um jogador conectar, `Client connected from <IP_ZEROTIER>:<PORTA>`.
- **No Client:** deve aparecer `UDP Client configured to sync with Host <IP_ZEROTIER>:10579`. Com `DebugLogging = true`, o log mostra cada aplicação de clima e ajuste de hora.
- **Aviso de mod faltando:** se aparecer `Could not resolve form '<Plugin>.esp'`, significa que o Client não tem o mesmo mod de clima instalado que o Host.

---

## Limitações conhecidas (`v0.1.0-alpha.1`)

- **Host em interior:** quando o Host entra em um interior (dungeon/casa), o broadcast de clima pausa até ele voltar ao exterior.
- **Filtros locais de mods de clima:** presets salvos no save do jogador (ex: *Cathedral - Meditation*) ainda precisam ser escolhidos igualmente por cada jogador.
- **Raios procedurais:** mods de raio aleatório no cliente (ex: *Storm Lightning / Minty*) continuam locais.
- **Conflito de troca de clima:** se o clima do STR nativo tentar trocar o clima no Client, o plugin corrige no ciclo seguinte (`<= 500 ms`); bloqueio por hook direto em `TESRegion` entra na próxima versão alpha.
