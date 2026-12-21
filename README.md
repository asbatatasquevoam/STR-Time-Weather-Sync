# Skyrim Together Reborn — Time & Weather Sync (`STRTimeWeatherSync`)

**Versão atual:** `v0.1.0-alpha.1` (Protocolo `v1`)  
**Compatibilidade:** Skyrim Special Edition / Anniversary Edition (`1.6.1170` e `1.7.104` via Address Library + CommonLibSSE-NG)

Plugin **SKSE standalone em C++** projetado para sincronizar **Clima, Transições de Clima (ENB Helper), Hora do Dia (EVLaS / ENB ToD), Calendário/Estações (Cathedral Weathers / Moons And Stars) e Vento** entre jogadores no **Skyrim Together Reborn** usando **ZeroTier** ou LAN local.

---

## Como funciona com o ZeroTier

Como vocês já usam **ZeroTier** para jogar Skyrim Together Reborn:
- **Não é necessário abrir portas no roteador (Port Forwarding / NAT).**
- O plugin do **Host** abre um socket UDP na porta `10579` (logo ao lado da porta `10578` do `SkyrimTogetherServer.exe`) escutando em `0.0.0.0`, o que inclui automaticamente a interface virtual do ZeroTier.
- Os **Clients** apontam `HostIP` para o **mesmo IPv4 do ZeroTier** usado para conectar ao servidor do STR.
- **Zero executável extra:** na versão Alpha, o próprio plugin no jogo do Host atua como servidor UDP autoritativo.

---

## Configuração Rápida (`STRTimeWeatherSync.ini`)

Após instalar o pacote `.zip` no **Mod Organizer 2**:

### 1. No PC do Host (Líder da sessão)
Edite `SKSE\Plugins\STRTimeWeatherSync.ini`:
```ini
[Network]
Mode = Host
BindAddress = 0.0.0.0
Port = 10579
```
Se o Firewall do Windows bloquear o tráfego UDP na rede ZeroTier, execute como Administrador:
```powershell
.\scripts\allow_firewall_udp.ps1
```

### 2. Nos PCs dos Clients (Demais jogadores)
Edite `SKSE\Plugins\STRTimeWeatherSync.ini`:
```ini
[Network]
Mode = Client
HostIP = 10.147.XX.XX   ; <-- Coloque aqui o IPv4 do ZeroTier do Host
Port = 10579
```

### 3. Checklist Recomendado no Modpack (Para Visual 100% Idêntico)
1. Em `STServer.ini` (do Skyrim Together Reborn), configure `bSyncPlayerCalendar=true`.
2. Todos os jogadores devem usar o **mesmo mod de clima** (ex: `Cathedral Weathers.esp` + `Cathedral Weathers - Patch - Rudy ENB.esp`) e o **mesmo preset de ENB** (`enbseries.ini` + pasta `enbseries/`).
3. A ordem dos mods (Load Order) **não precisa ser idêntica** para o clima — o plugin resolve `PluginName + LocalFormID` dinamicamente.
4. No *Cathedral Weathers*, combine o mesmo preset no poder *Cathedral - Meditation* entre todos os jogadores.

---

## Como Compilar a DLL (`.dll`)

### Opção A — Build Automático na Nuvem (GitHub Actions)
Este repositório já inclui [`.github/workflows/build.yml`](.github/workflows/build.yml). Basta subir o projeto para um repositório no GitHub que a Action compila automaticamente com MSVC + CommonLibSSE-NG e gera o arquivo `STRTimeWeatherSync-v0.1.0-alpha.1.zip` pronto para instalar no MO2.

### Opção B — Build Local no Windows
1. No **Visual Studio Installer**, adicione a carga de trabalho **"Desenvolvimento para desktop com C++"** (MSVC x64 + Windows SDK).
2. Instale o [vcpkg](https://github.com/microsoft/vcpkg) e defina a variável de ambiente `VCPKG_ROOT` apontando para a pasta do vcpkg.
3. Abra o *x64 Native Tools Command Prompt for VS* (ou PowerShell com ambiente MSVC carregado) e execute:
   ```powershell
   .\scripts\build.ps1 -Preset release
   ```
4. O pacote pronto para o MO2 será gerado em `dist-packages\STRTimeWeatherSync-v0.1.0-alpha.1-release.zip`.

---

## Política de Versionamento (SemVer)

A versão única do projeto é controlada pelo arquivo [`VERSION`](VERSION) e injetada automaticamente no C++, na metadata da DLL (`plugin.rc`), nos logs e no handshake do protocolo:

- **`0.1.0-alpha.x`**: Prova de conceito funcional (Host/Client UDP ZeroTier, `RE::Sky` + `RE::Calendar` + `ENB Helper` blend).
- **`0.2.0-alpha.x`**: Sincronização de `GlobalVariable`s do *Cathedral Meditation*, transferência automática de autoridade quando o Host entra em interior e bloqueio nativo de `TESRegion` via hook.
- **`0.3.0-beta.x`**: Opção de Micro-Relay dedicado (para servidores dedicados sem jogador Host fixo) e sincronização de eventos de raio (*Storm Lightning*).
- **`1.0.0`**: Release estável validada em sessões multiplayer longas.

Veja todas as alterações em [`CHANGELOG.md`](CHANGELOG.md).
