# Starts a local Bedrock Dedicated Server for testing that Parasite Client stays in SERVER mode on servers.
# The first run downloads the newest official server from minecraft.net, or the version you ask for with -Version.
# A server only lets in a game of the same version: if Minecraft says the server (or the game) is outdated, stop the
# server and run this again with -Version and the server version that matches your game. The script warns when the
# newest server isn't the game version this client was tested with.
# Downloading or running the server means agreeing to the Minecraft EULA and Privacy Policy
# (https://minecraft.net/eula, https://go.microsoft.com/fwlink/?LinkId=521839), the same terms as the game.
#
#   .\start-test-server.ps1                      start (downloads the newest server on the first run)
#   .\start-test-server.ps1 -Version 1.26.70.3   start that version (downloads it if it isn't the one installed)
#   .\start-test-server.ps1 -Stop                stop it
# Then in Minecraft: Play > Servers > Add Server, address 127.0.0.1, port 19132.
param([switch]$Stop, [string]$Version)

$ErrorActionPreference = 'Stop'
$here = $PSScriptRoot
$serverDir = Join-Path $here 'server'
$exe = Join-Path $serverDir 'bedrock_server.exe'
$versionFile = Join-Path $serverDir 'parasite-server-version.txt'   # which version this script installed

function Get-Running { Get-Process bedrock_server -ErrorAction SilentlyContinue | Where-Object { $_.Path -eq $exe } }

if ($Stop) {
    Get-Running | Stop-Process -Confirm:$false
    Write-Host 'Test server stopped.'
    return
}

if ($Version -and $Version -notmatch '^\d+(\.\d+){3}$') { throw "-Version needs four numbers, like 1.26.70.3 (got '$Version')." }

# The game version this client's data was checked against (client\src\Version.hpp).
$tested = ''
$versionHpp = Join-Path $here '..\..\client\src\Version.hpp'
if (Test-Path $versionHpp) {
    $m = Select-String -Path $versionHpp -Pattern 'PC_TESTED_GAME_VERSION "([^"]+)"' | Select-Object -First 1
    if ($m) { $tested = $m.Matches[0].Groups[1].Value }
}
$installed = if (Test-Path $versionFile) { (Get-Content $versionFile -Raw).Trim() } else { '' }

if (-not (Test-Path $exe) -or ($Version -and $Version -ne $installed)) {
    if (Get-Running) { throw 'The test server is running: stop it first with .\start-test-server.ps1 -Stop' }
    $links = Invoke-RestMethod 'https://net-secondary.web.minecraft-services.net/api/v1.0/download/links'
    $url = ($links.result.links | Where-Object downloadType -eq 'serverBedrockWindows').downloadUrl
    if (-not $url) { throw 'Could not find the Windows server download link.' }
    $newest = [regex]::Match($url, 'bedrock-server-([0-9.]+)\.zip$').Groups[1].Value
    if ($Version) {
        if (-not $newest) { throw "The download link doesn't look as expected ($url), so -Version can't be used." }
        $url = $url -replace 'bedrock-server-[0-9.]+\.zip$', "bedrock-server-$Version.zip"
        $serverVersion = $Version
    } else {
        $serverVersion = $newest
        if ($tested -and $newest -and $newest -ne $tested) {
            Write-Warning ("The newest server is $newest, but this client was tested with Minecraft $tested. " +
                "If your game isn't $newest, Minecraft won't join it: run .\start-test-server.ps1 -Stop, then start it again with -Version and your game's server version.")
        }
    }
    $zip = Join-Path $here ([IO.Path]::GetFileName($url))
    Write-Host "Downloading $url"
    try { Invoke-WebRequest $url -OutFile $zip -UserAgent 'Mozilla/5.0 (Windows NT 10.0; Win64; x64)' }
    catch { Remove-Item $zip -ErrorAction SilentlyContinue; throw "Could not download server $serverVersion ($($_.Exception.Message)). Check the version number." }
    Expand-Archive $zip -DestinationPath $serverDir -Force   # worlds\ isn't in the zip, so test worlds stay
    Remove-Item $zip
    Set-Content $versionFile $serverVersion
    $installed = $serverVersion
    # Test-friendly settings
    $props = Join-Path $serverDir 'server.properties'
    (Get-Content $props) `
        -replace '^server-name=.*', 'server-name=Parasite Test Server' `
        -replace '^level-name=.*', 'level-name=ParasiteTest' `
        -replace '^gamemode=.*', 'gamemode=creative' `
        -replace '^allow-cheats=.*', 'allow-cheats=false' `
        -replace '^allow-list=.*', 'allow-list=false' |
        Set-Content $props
    Write-Host "Server $serverVersion installed."
}

if (Get-Running) {
    Write-Host 'Test server is already running on 127.0.0.1:19132.'
    return
}
$log = Join-Path $here 'server.log'
Start-Process -FilePath $exe -WorkingDirectory $serverDir -WindowStyle Hidden -RedirectStandardOutput $log
$shown = if ($installed) { " $installed" } else { '' }
Write-Host "Test server$shown starting on 127.0.0.1:19132 (log: $log). Stop it with .\start-test-server.ps1 -Stop"
