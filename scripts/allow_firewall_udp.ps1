<#
.SYNOPSIS
    Abre a porta UDP do STRTimeWeatherSync no Firewall do Windows para uso em LAN / ZeroTier.
.DESCRIPTION
    Execute como Administrador no PC do Host (e opcionalmente nos Clients).
#>
param(
    [int]$Port = 10579
)

$ruleName = "STR Time & Weather Sync (UDP $Port)"

$existing = Get-NetFirewallRule -DisplayName $ruleName -ErrorAction SilentlyContinue
if ($existing) {
    Write-Host "Regra de firewall '$ruleName' ja existe." -ForegroundColor Yellow
    exit 0
}

try {
    New-NetFirewallRule `
        -DisplayName $ruleName `
        -Direction Inbound `
        -Action Allow `
        -Protocol UDP `
        -LocalPort $Port `
        -Profile Private,Public `
        -Description "Permite trafego UDP do plugin SKSE STRTimeWeatherSync na rede LAN/ZeroTier." | Out-Null

    Write-Host "Regra criada com sucesso: UDP $Port liberada para ZeroTier/LAN!" -ForegroundColor Green
} catch {
    Write-Error "Falha ao criar regra de firewall. Execute este script como Administrador. Erro: $_"
    exit 1
}
