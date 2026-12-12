# Starts a local Bedrock Dedicated Server for testing that Parasite Client stays in SERVER mode on servers.
# The first run downloads the official server matching your game version from minecraft.net.
# Downloading or running the server means agreeing to the Minecraft EULA and Privacy Policy
# (https://minecraft.net/eula, https://go.microsoft.com/fwlink/?LinkId=521839), the same terms as the game.
#
#   .\start-test-server.ps1            start (downloads on first run)
#   .\start-test-server.ps1 -Stop      stop it
# Then in Minecraft: Play > Servers > Add Server, address 127.0.0.1, port 19132.
param([switch]$Stop)

$ErrorActionPreference = 'Stop'
$here = $PSScriptRoot
$serverDir = Join-Path $here 'server'
$exe = Join-Path $serverDir 'bedrock_server.exe'

if ($Stop) {
    Get-Process bedrock_server -ErrorAction SilentlyContinue | Where-Object { $_.Path -eq $exe } | Stop-Process -Confirm:$false
    Write-Host 'Test server stopped.'
    return
}

if (-not (Test-Path $exe)) {
    $links = Invoke-RestMethod 'https://net-secondary.web.minecraft-services.net/api/v1.0/download/links'
    $url = ($links.result.links | Where-Object downloadType -eq 'serverBedrockWindows').downloadUrl
    if (-not $url) { throw 'Could not find the Windows server download link.' }
    $zip = Join-Path $here ([IO.Path]::GetFileName($url))
    Write-Host "Downloading $url"
    Invoke-WebRequest $url -OutFile $zip -UserAgent 'Mozilla/5.0 (Windows NT 10.0; Win64; x64)'
    Expand-Archive $zip -DestinationPath $serverDir -Force
    Remove-Item $zip
    # Test-friendly settings
    $props = Join-Path $serverDir 'server.properties'
    (Get-Content $props) `
        -replace '^server-name=.*', 'server-name=Parasite Test Server' `
        -replace '^level-name=.*', 'level-name=ParasiteTest' `
        -replace '^gamemode=.*', 'gamemode=creative' `
        -replace '^allow-cheats=.*', 'allow-cheats=false' `
        -replace '^allow-list=.*', 'allow-list=false' |
        Set-Content $props
}

if (Get-Process bedrock_server -ErrorAction SilentlyContinue | Where-Object { $_.Path -eq $exe }) {
    Write-Host 'Test server is already running on 127.0.0.1:19132.'
    return
}
$log = Join-Path $here 'server.log'
Start-Process -FilePath $exe -WorkingDirectory $serverDir -WindowStyle Hidden -RedirectStandardOutput $log
Write-Host "Test server starting on 127.0.0.1:19132 (log: $log). Stop it with .\start-test-server.ps1 -Stop"
