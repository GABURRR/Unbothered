<#
.SYNOPSIS
    Lance une partie d'Unbothered jouable depuis Internet, avec ce PC comme serveur.

.DESCRIPTION
    1. Demarre le serveur de jeu (pages + salons) sur le port 8090.
    2. Ouvre un tunnel Cloudflare qui rend ce port accessible depuis Internet.
    3. Affiche le lien a transmettre a l'autre joueur et l'ouvre dans le navigateur.

    Le lien est aleatoire et ne fonctionne que pendant que ce script tourne.
    Toute personne qui possede le lien peut ouvrir la page du jeu.

    L'outil Cloudflare (cloudflared) est telecharge une seule fois dans le dossier
    tools/, puis son empreinte SHA-256 est verifiee.
#>
param(
    [int]$Port = 8090,
    # Verification automatisee : n'ouvre pas le navigateur et ne touche pas au presse-papiers.
    [switch]$Test
)

$ErrorActionPreference = 'Stop'

$racine = Split-Path -Parent $MyInvocation.MyCommand.Path
$versionCloudflared = '2026.12.0'
$empreinteCloudflared = 'd0e5ea55d46d0d28e5b55029f5a960b08751594634eb75e43652aeeb0082bcba'
$adresseCloudflared = "https://github.com/cloudflare/cloudflared/releases/download/$versionCloudflared/cloudflared-windows-amd64.exe"

$dossierOutils = Join-Path $racine 'tools'
$cloudflaredLocal = Join-Path $dossierOutils 'cloudflared.exe'
$dossierJournaux = Join-Path $env:TEMP 'unbothered'
$journalServeurSortie = Join-Path $dossierJournaux 'serveur_sortie.log'
$journalServeurErreurs = Join-Path $dossierJournaux 'serveur_erreurs.log'
$journalTunnelSortie = Join-Path $dossierJournaux 'tunnel_sortie.log'
$journalTunnelErreurs = Join-Path $dossierJournaux 'tunnel_erreurs.log'
$fichierArret = Join-Path $dossierJournaux 'arreter' # arret du mode -Test sans terminal

function Afficher-Lien {
    param([string]$Lien)
    Write-Host ''
    Write-Host '  ===========================================================' -ForegroundColor Cyan
    Write-Host '   Lien a envoyer a l autre joueur (aussi dans le presse-papiers) :' -ForegroundColor Cyan
    Write-Host "     $Lien" -ForegroundColor Yellow
    Write-Host '  ===========================================================' -ForegroundColor Cyan
    Write-Host ''
    Write-Host '  Le lien ne fonctionne que tant que cette fenetre reste ouverte.'
    Write-Host ''
}

function Arreter-Tout {
    foreach ($p in $script:processus) {
        if ($p -and -not $p.HasExited) {
            Stop-Process -Id $p.Id -Force -ErrorAction SilentlyContinue
        }
    }
}

try {
    # --- Verifications ---
    if (-not (Test-Path (Join-Path $racine 'build-web\game_client.html'))) {
        throw "La version navigateur du jeu n'est pas compilee. Lancez d'abord :`n  emcmake cmake -B build-web`n  cmake --build build-web"
    }
    $node = Get-Command node -ErrorAction SilentlyContinue
    if (-not $node) {
        throw "Node.js n'est pas installe ou n'est pas dans le PATH. Voir le README."
    }
    if (-not (Test-Path (Join-Path $racine 'server\node_modules\ws'))) {
        throw "La dependance du serveur n'est pas installee. Lancez d'abord :`n  cd server`n  npm install"
    }

    # Le port doit etre libre.
    $sonde = New-Object System.Net.Sockets.TcpListener([System.Net.IPAddress]::Loopback, $Port)
    try { $sonde.Start() } catch { throw "Le port $Port est deja utilise. Un serveur de jeu tourne peut-etre deja." } finally { $sonde.Stop() }

    # --- cloudflared : deja installe, ou a telecharger ---
    $cloudflared = $null
    if (Test-Path $cloudflaredLocal) {
        $cloudflared = $cloudflaredLocal
    } else {
        $existant = Get-Command cloudflared -ErrorAction SilentlyContinue
        if ($existant) {
            $cloudflared = $existant.Source
        } else {
            Write-Host "Telechargement de l outil Cloudflare (une seule fois, environ 55 Mo)..." -ForegroundColor Cyan
            New-Item -ItemType Directory -Force -Path $dossierOutils | Out-Null
            $archive = Join-Path $dossierOutils "cloudflared-$versionCloudflared.exe"
            & curl.exe --fail --location --silent --show-error --output $archive $adresseCloudflared
            if ($LASTEXITCODE -ne 0) { throw "Le telechargement a echoue. Verifiez votre connexion Internet." }
            $empreinte = (Get-FileHash -Algorithm SHA256 -Path $archive).Hash.ToLower()
            if ($empreinte -ne $empreinteCloudflared) {
                Remove-Item $archive -Force
                throw "Le fichier telecharge ne correspond pas a la version attendue (empreinte differente). Rien n'a ete execute."
            }
            Move-Item -Path $archive -Destination $cloudflaredLocal
            $cloudflared = $cloudflaredLocal
            Write-Host "Outil Cloudflare $versionCloudflared installe dans tools\ (empreinte verifiee)."
        }
    }

    # --- Lancement ---
    New-Item -ItemType Directory -Force -Path $dossierJournaux | Out-Null
    if ($Test) { Remove-Item $fichierArret -Force -ErrorAction SilentlyContinue }
    $script:processus = @()

    $serveur = Start-Process -FilePath $node.Source `
        -ArgumentList "`"$(Join-Path $racine 'server\server.js')`"" `
        -WorkingDirectory $racine -WindowStyle Hidden -PassThru `
        -RedirectStandardOutput $journalServeurSortie -RedirectStandardError $journalServeurErreurs
    $script:processus += $serveur
    Start-Sleep -Seconds 2
    if ($serveur.HasExited) {
        $detail = if (Test-Path $journalServeurErreurs) { Get-Content $journalServeurErreurs -Raw } else { '' }
        throw "Le serveur de jeu n'a pas demarre.`n$detail"
    }
    Write-Host "Serveur de jeu lance (port $Port)." -ForegroundColor Green

    Write-Host 'Ouverture du tunnel Cloudflare...' -ForegroundColor Cyan
    $tunnel = Start-Process -FilePath $cloudflared `
        -ArgumentList 'tunnel', '--no-autoupdate', '--url', "http://127.0.0.1:$Port" `
        -WorkingDirectory $racine -WindowStyle Hidden -PassThru `
        -RedirectStandardOutput $journalTunnelSortie -RedirectStandardError $journalTunnelErreurs
    $script:processus += $tunnel

    # Le lien apparait dans les journaux du tunnel, quelques secondes plus tard.
    $lien = $null
    for ($i = 0; $i -lt 60; $i++) {
        Start-Sleep -Seconds 1
        $texte = ''
        foreach ($f in @($journalTunnelSortie, $journalTunnelErreurs)) {
            if (Test-Path $f) { $texte += (Get-Content $f -Raw) + "`n" }
        }
        $trouve = [regex]::Match($texte, 'https://[a-z0-9-]+\.trycloudflare\.com')
        if ($trouve.Success) { $lien = $trouve.Value; break }
        if ($tunnel.HasExited) {
            throw "Le tunnel s'est arrete immediatement.`n$(if (Test-Path $journalTunnelErreurs) { Get-Content $journalTunnelErreurs -Raw })"
        }
    }
    if (-not $lien) {
        throw "Le tunnel n'a pas donne de lien apres une minute. Detail :`n$(if (Test-Path $journalTunnelErreurs) { Get-Content $journalTunnelErreurs -Raw })"
    }

    Afficher-Lien $lien
    if (-not $Test) {
        Set-Clipboard -Value $lien
        Start-Process $lien
    }

    if ($Test) {
        # Sans terminal : on s'arrete quand le fichier "arreter" apparait, ou si le tunnel tombe.
        $fichierArret = Join-Path $dossierJournaux 'arreter'
        while (-not (Test-Path $fichierArret) -and -not $tunnel.HasExited) { Start-Sleep -Seconds 1 }
    } else {
        Write-Host 'Appuyez sur Entree dans cette fenetre pour tout arreter...' -ForegroundColor Cyan
        [void](Read-Host)
    }
}
catch {
    Write-Host ''
    Write-Host "ERREUR : $($_.Exception.Message)" -ForegroundColor Red
    Write-Host ''
    Write-Host 'Appuyez sur Entree pour fermer.' -ForegroundColor Cyan
    [void](Read-Host)
    $codeSortie = 1
}
finally {
    Arreter-Tout
}
if ($codeSortie) { exit $codeSortie }
