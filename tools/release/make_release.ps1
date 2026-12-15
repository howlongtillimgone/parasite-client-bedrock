# Builds a Parasite Client release in dist\: the installer, latest.json (read by the launcher's updater), the debug
# symbols and the checksums. With -Publish it then tags the release and puts it on GitHub.
#
#   .\tools\release\make_release.ps1 -Version 0.2.0              build and check; nothing leaves this PC
#   .\tools\release\make_release.ps1 -Version 0.2.0 -Publish     ...then tag v0.2.0 and create the GitHub release
#
# Before a release: set the version in client\src\Version.hpp (PC_VERSION and its three numbers) and
# launcher\Properties\AssemblyInfo.cs, add a "## <version>" section to docs\reference\changelog.md, and commit.
#
# Signing: when installer\signing.json exists (copy installer\signing.example.json; see docs/dev/releasing.md), the
# launcher, the client DLL, the uninstaller and the installer are signed with Azure Artifact Signing, then checked.
# Without it the release is unsigned (a warning says so). -Unsigned skips signing even when it's set up.
#
# Other switches: -AllowDirty builds from uncommitted changes (local tests only; -Publish refuses), -SkipTests skips
# the launcher self-test (the gate tests in build.ps1 always run).
#
# Build paths: compilers write the folder they build in into the debug info, and that folder usually holds your
# Windows user name. So the script maps a free drive letter to this folder (subst), points TEMP there too, rebuilds
# everything from that drive, and before anything is published checks every file it made (and the PDBs) for the
# real folder and your user name, as text and as UTF-16. The drive letter is removed when it's done.
param(
    [Parameter(Mandatory)][string]$Version,
    [switch]$Publish,
    [switch]$Unsigned,
    [switch]$AllowDirty,
    [switch]$SkipTests,
    [string]$BuiltFrom   # internal: the real folder, when the script runs itself again from the drive letter
)

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path "$PSScriptRoot\..\..").Path
$repo = 'howlongtillimgone/parasite-client-bedrock'
$site = 'https://minecraft.parasitegames.studio/'
$dist = Join-Path $root 'dist'
$tag = "v$Version"
$timestamp = 'http://timestamp.acs.microsoft.com'
$signCfg = Join-Path $root 'installer\signing.json'

function Step([string]$text) { Write-Host "==> $text" -ForegroundColor Cyan }
function Sha256([string]$file) { (Get-FileHash $file -Algorithm SHA256).Hash.ToLowerInvariant() }

# ---------------------------------------------------------------- 0. a neutral drive letter (see "Build paths" above)
if (-not $BuiltFrom) {
    $taken = @([IO.DriveInfo]::GetDrives() | ForEach-Object { $_.Name.Substring(0, 1) }) + @(Get-PSDrive -PSProvider FileSystem | ForEach-Object Name)
    $letter = 'PQRSTUVWXYZ'.ToCharArray() | Where-Object { $taken -notcontains [string]$_ } | Select-Object -Last 1
    if (-not $letter) { throw 'No free drive letter (P: to Z:) to build the release from.' }
    $drive = "${letter}:"
    subst $drive $root
    if ($LASTEXITCODE -ne 0) { throw "Couldn't map $drive to this folder (subst)." }
    $savedTmp, $savedTemp = $env:TMP, $env:TEMP
    try {
        $tmp = "$drive\dist\tmp"
        New-Item -ItemType Directory -Force $tmp | Out-Null
        $env:TMP = $env:TEMP = $tmp
        Step "Building from $drive\ (a drive letter for this folder, until the script ends)"
        & "$drive\tools\release\make_release.ps1" @PSBoundParameters -BuiltFrom $root
    }
    finally {
        $env:TMP, $env:TEMP = $savedTmp, $savedTemp
        subst $drive /d | Out-Null
        Remove-Item (Join-Path $root 'dist\tmp') -Recurse -Force -ErrorAction SilentlyContinue
    }
    Write-Host "The release files are in $(Join-Path $root 'dist')." -ForegroundColor Green
    return
}

# ---------------------------------------------------------------- 1. checks
Step "Checking version $Version"
if ($Version -notmatch '^\d+\.\d+\.\d+$') { throw "-Version needs three numbers, like 0.2.0" }
$hpp = Get-Content "$root\client\src\Version.hpp" -Raw
$parts = $Version.Split('.')
if ([regex]::Match($hpp, '#define PC_VERSION "([^"]+)"').Groups[1].Value -ne $Version) { throw "client\src\Version.hpp: PC_VERSION isn't $Version" }
$i = 0
foreach ($n in 'MAJOR', 'MINOR', 'PATCH') {
    if ([regex]::Match($hpp, "#define PC_VERSION_$n (\d+)").Groups[1].Value -ne $parts[$i]) { throw "client\src\Version.hpp: PC_VERSION_$n isn't $($parts[$i])" }
    $i++
}
$asm = [regex]::Match((Get-Content "$root\launcher\Properties\AssemblyInfo.cs" -Raw), 'AssemblyVersion\("([^"]+)"\)').Groups[1].Value
if ($asm -ne "$Version.0") { throw "launcher\Properties\AssemblyInfo.cs: AssemblyVersion is $asm, not $Version.0" }
$changelog = Get-Content "$root\docs\reference\changelog.md" -Raw
$section = [regex]::Match($changelog, "(?ms)^## $([regex]::Escape($Version))\b[^\r\n]*\r?\n(.*?)(?=^## |\z)")
if (-not $section.Success) { throw "docs\reference\changelog.md has no '## $Version' section" }
$tested = [regex]::Match($hpp, 'PC_TESTED_GAME_VERSION "([^"]+)"').Groups[1].Value

$dirty = git -C $root status --porcelain
if ($dirty -and ($Publish -or -not $AllowDirty)) { throw "There are uncommitted changes. Commit them first (or use -AllowDirty for a local test build)." }
if ($Publish) {
    if (git -C $root tag --list $tag) { throw "The tag $tag already exists." }
    gh release view $tag --repo $repo 2>$null | Out-Null
    if ($LASTEXITCODE -eq 0) { throw "GitHub already has a release $tag." }
}

# ---------------------------------------------------------------- 2. build and test
Step 'Building (Release, from scratch) and running the gate tests'
& (Join-Path $root 'build.ps1') -Rebuild
if (-not $SkipTests) {
    Step 'Running the launcher self-test'
    $st = Join-Path $dist 'selftest'
    Remove-Item $st -Recurse -Force -ErrorAction SilentlyContinue
    $p = Start-Process -FilePath "$root\bin\Release\ParasiteLauncher.exe" -ArgumentList '--selftest', "`"$st`"" -PassThru -Wait
    $summary = Get-Content "$st\selftest.txt" -Tail 1
    if ($p.ExitCode -ne 0) { Get-Content "$st\selftest.txt" | Select-String '^FAIL' | Out-Host; throw "Launcher self-test failed: $summary" }
    Write-Host "    $summary"
}

# ---------------------------------------------------------------- 3. stage the files to install
Step 'Staging the files'
$stage = Join-Path $dist 'stage'
Remove-Item $stage -Recurse -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Force "$stage\licenses" | Out-Null
Copy-Item "$root\bin\Release\ParasiteLauncher.exe", "$root\bin\Release\ParasiteClient.dll" $stage
Copy-Item "$root\bin\Release\licenses\*" "$stage\licenses"
Copy-Item "$root\LICENSE", "$root\ASSETS-LICENSE.md", "$root\THIRD-PARTY.md" $stage

# ---------------------------------------------------------------- 4. signing (Azure Artifact Signing)
$sign = $null
if ($Unsigned) { Write-Warning 'Unsigned: -Unsigned was given.' }
elseif (-not (Test-Path $signCfg)) { Write-Warning 'Unsigned: installer\signing.json is not set up (see docs/dev/releasing.md).' }
else {
    Step 'Signing the launcher and the client'
    $roots = @("${env:ProgramFiles(x86)}\Microsoft", "$env:ProgramFiles\Microsoft", "$env:LOCALAPPDATA\Microsoft") | Where-Object { Test-Path $_ }
    $dlib = $roots | ForEach-Object { Get-ChildItem $_ -Directory -ErrorAction SilentlyContinue | Where-Object Name -match 'Signing' } |
        ForEach-Object { Get-ChildItem $_.FullName -Recurse -Filter Azure.CodeSigning.Dlib.dll -ErrorAction SilentlyContinue } |
        Where-Object { $_.FullName -match '\\x64\\' -or $_.Directory.Name -notmatch 'x86|arm' } | Select-Object -First 1 -ExpandProperty FullName
    if (-not $dlib) { throw "installer\signing.json is set up, but Microsoft's Artifact Signing Client Tools aren't installed. Or use -Unsigned." }
    $signtool = @(Get-ChildItem (Split-Path $dlib) -Recurse -Filter signtool.exe -ErrorAction SilentlyContinue | Select-Object -ExpandProperty FullName) +
        @(Get-ChildItem "${env:ProgramFiles(x86)}\Windows Kits\10\bin" -Recurse -Filter signtool.exe -ErrorAction SilentlyContinue | Where-Object FullName -match '\\x64\\' | Sort-Object FullName -Descending | Select-Object -ExpandProperty FullName) |
        Select-Object -First 1
    if (-not $signtool) { throw 'No SignTool found (it comes with the Windows SDK and the Artifact Signing Client Tools).' }
    $az = (Get-Command az.cmd -ErrorAction SilentlyContinue).Source
    if (-not $az) { $az = @("$env:ProgramFiles\Microsoft SDKs\Azure\CLI2\wbin\az.cmd", "${env:ProgramFiles(x86)}\Microsoft SDKs\Azure\CLI2\wbin\az.cmd") | Where-Object { Test-Path $_ } | Select-Object -First 1 }
    if (-not $az) { throw 'Signing needs the Azure CLI (az) to sign in to Azure.' }
    & $az account show -o none 2>$null
    if ($LASTEXITCODE -ne 0) { throw 'Not signed in to Azure: run "az login" once, then try again.' }
    & $signtool sign /fd SHA256 /tr $timestamp /td SHA256 /dlib $dlib /dmdf $signCfg "$stage\ParasiteLauncher.exe" "$stage\ParasiteClient.dll" | Out-Host
    if ($LASTEXITCODE -ne 0) { throw "Signing failed (exit $LASTEXITCODE): see SignTool's messages above." }
    $sign = @{ tool = $signtool; dlib = $dlib }
}

# ---------------------------------------------------------------- 5. the installer
Step 'Building the installer'
if (-not (Test-Path "$root\installer\art\wizard_100.bmp")) { python "$root\tools\release\make_installer_art.py" }
$iscc = @("$env:LOCALAPPDATA\Programs\Inno Setup 7\ISCC.exe", "$env:ProgramFiles\Inno Setup 7\ISCC.exe", "${env:ProgramFiles(x86)}\Inno Setup 7\ISCC.exe") | Where-Object { Test-Path $_ } | Select-Object -First 1
if (-not $iscc) { throw 'Inno Setup 7 (ISCC.exe) not found: install it from jrsoftware.org.' }
$setup = Join-Path $dist 'ParasiteClient-Setup.exe'
Remove-Item $setup -ErrorAction SilentlyContinue
$isccArgs = @('/Q', "/DAppVersion=$Version", "/DStageDir=$stage", "/O$dist")
if ($sign) {
    $isccArgs += '/DSign'
    $isccArgs += ('/Sartifact=$q' + $sign.tool + '$q sign /fd SHA256 /tr ' + $timestamp + ' /td SHA256 /dlib $q' + $sign.dlib + '$q /dmdf $q' + $signCfg + '$q $f')
}
& $iscc @isccArgs "$root\installer\ParasiteClient.iss"
if ($LASTEXITCODE -ne 0 -or -not (Test-Path $setup)) { throw "Inno Setup failed (exit $LASTEXITCODE)." }

if ($sign) {
    Step 'Checking the signatures'
    foreach ($f in "$stage\ParasiteLauncher.exe", "$stage\ParasiteClient.dll", $setup) {
        $s = Get-AuthenticodeSignature $f
        if ($s.Status -ne 'Valid') { throw "$(Split-Path $f -Leaf) isn't validly signed ($($s.Status): $($s.StatusMessage))." }
        Write-Host "    $(Split-Path $f -Leaf): signed by $($s.SignerCertificate.GetNameInfo('SimpleName', $false))"
    }
}

# ---------------------------------------------------------------- 6. symbols, latest.json, checksums, notes
Step 'Writing latest.json, symbols and checksums'
$symbols = Join-Path $dist "ParasiteClient-$Version-symbols.zip"
Remove-Item $symbols -ErrorAction SilentlyContinue
Compress-Archive -Path "$root\bin\Release\ParasiteClient.pdb", "$root\bin\Release\ParasiteLauncher.pdb" -DestinationPath $symbols
$setupInfo = Get-Item $setup
$latest = [ordered]@{
    version    = $Version
    tag        = $tag
    published  = (Get-Date).ToUniversalTime().ToString('yyyy-MM-ddTHH:mm:ssZ')
    testedGame = $tested
    signed     = [bool]$sign
    notes      = "https://github.com/$repo/releases/tag/$tag"
    installer  = [ordered]@{
        url    = "https://github.com/$repo/releases/download/$tag/ParasiteClient-Setup.exe"
        size   = $setupInfo.Length
        sha256 = Sha256 $setup
    }
}
$latestFile = Join-Path $dist 'latest.json'
[IO.File]::WriteAllText($latestFile, ($latest | ConvertTo-Json -Depth 4), [Text.UTF8Encoding]::new($false))
$sums = Join-Path $dist 'SHA256SUMS.txt'
$lines = foreach ($f in $setup, $latestFile, $symbols) { "$(Sha256 $f)  $(Split-Path $f -Leaf)" }
[IO.File]::WriteAllLines($sums, $lines, [Text.UTF8Encoding]::new($false))

# Release notes: the changelog section, with the docs site's links and key names made to work on GitHub.
$body = $section.Groups[1].Value.Trim()
$body = [regex]::Replace($body, '\]\((?:\.\./)+([^)#]+?)\.md(#[^)]*)?\)', { param($m) "](" + $site + $m.Groups[1].Value + '/' + $m.Groups[2].Value + ')' })
$body = [regex]::Replace($body, '\+\+([a-z0-9-]+)\+\+', { param($m) '<kbd>' + ((Get-Culture).TextInfo.ToTitleCase($m.Groups[1].Value.Replace('-', ' '))) + '</kbd>' })
$body = [regex]::Replace($body, '<span class="pc-mode [a-z]+">([^<]+)</span>', '**$1**')
$body = [regex]::Replace($body, '\r?\n {2,}(?=\S)', ' ')   # GitHub shows wrapped lines as line breaks: join list items back up
$signLine = if ($sign) { 'The installer, launcher and client are code-signed.' } else {
    'This release isn''t code-signed yet, so Windows SmartScreen may say "Windows protected your PC": click **More info**, then **Run anyway**. ' +
    'Check the download against `SHA256SUMS.txt` if you like. [Why?](' + $site + 'getting-started/install/#windows-protected-your-pc)' }
$notes = @"
**[Download ParasiteClient-Setup.exe](https://github.com/$repo/releases/download/$tag/ParasiteClient-Setup.exe)** · Windows 10 1809 or newer, 64-bit · tested with Minecraft: Bedrock Edition $tested · [install guide]($($site)getting-started/install/)

Have Parasite Client 0.2.0 or newer installed? The launcher offers new versions on its Home page: click **Update now**.

$signLine

Overpowered features only work in your own worlds; on servers and Realms they stay off.

$body
"@
$notesFile = Join-Path $dist 'notes.md'
[IO.File]::WriteAllText($notesFile, $notes, [Text.UTF8Encoding]::new($false))

# ---------------------------------------------------------------- 7. no build paths or user name in the files
Step 'Checking the files for the build folder and your user name'
$needles = [Collections.Generic.List[string]]::new()
foreach ($n in $BuiltFrom, $env:USERPROFILE, $env:USERNAME) { if ($n -and $n.TrimEnd('\').Length -ge 3) { $needles.Add($n.TrimEnd('\')) } }
if ($env:USERPROFILE -and $BuiltFrom.StartsWith($env:USERPROFILE.TrimEnd('\') + '\', [StringComparison]::OrdinalIgnoreCase)) {
    # the folders between your profile and this one (not the common ones like Desktop, and not this folder's own name)
    $rel = $BuiltFrom.Substring($env:USERPROFILE.TrimEnd('\').Length + 1).TrimEnd('\')
    $needles.Add($rel)
    $segs = $rel.Split('\')
    foreach ($seg in $segs | Select-Object -First ($segs.Count - 1)) {
        if ($seg.Length -ge 3 -and $seg -notmatch '^(Desktop|Documents|Downloads|OneDrive.*|source|repos|src|code|dev|git|GitHub|projects)$') { $needles.Add($seg) }
    }
}
$latin1 = [Text.Encoding]::GetEncoding(28591)
$checked = @(Get-ChildItem $stage -Recurse -File) + @(Get-Item $setup, $latestFile, $notesFile, $sums, (Join-Path $root 'bin\Release\ParasiteClient.pdb'), (Join-Path $root 'bin\Release\ParasiteLauncher.pdb'))
$found = foreach ($f in $checked) {
    $text = $latin1.GetString([IO.File]::ReadAllBytes($f.FullName))
    foreach ($n in $needles) {
        $wide = -join ($n.ToCharArray() | ForEach-Object { "$_" + [char]0 })
        if ($text.IndexOf($n, [StringComparison]::OrdinalIgnoreCase) -ge 0) { "$($f.Name) contains '$n'" }
        elseif ($text.IndexOf($wide, [StringComparison]::OrdinalIgnoreCase) -ge 0) { "$($f.Name) contains '$n' (UTF-16)" }
    }
}
if ($found) { $found | ForEach-Object { Write-Host "    $_" -ForegroundColor Red }; throw 'The release files contain the build folder or your user name: not publishing.' }
Write-Host "    None of the $($checked.Count) files (the installed files, the PDBs, the installer and the notes) contain them."

Write-Host ''
Write-Host "Release $Version is built" -ForegroundColor Green
Get-ChildItem $setup, $latestFile, $symbols, $sums | ForEach-Object { '    {0,-38} {1,10:N0} bytes' -f $_.Name, $_.Length } | Out-Host
Write-Host "    SHA-256 of the installer: $($latest.installer.sha256)"
if (-not $sign) { Write-Warning 'This release is unsigned.' }

# ---------------------------------------------------------------- 8. publish
if (-not $Publish) { Write-Host 'Not published (add -Publish to tag it and create the GitHub release).'; return }
Step "Tagging $tag and pushing it"
git -C $root tag -a $tag -m "Parasite Client $Version"
if ($LASTEXITCODE -ne 0) { throw 'git tag failed.' }
git -C $root push origin $tag
if ($LASTEXITCODE -ne 0) { throw 'git push of the tag failed.' }
Step 'Creating the GitHub release'
gh release create $tag $setup $latestFile $symbols $sums --repo $repo --title "Parasite Client $Version" --notes-file $notesFile --verify-tag
if ($LASTEXITCODE -ne 0) { throw 'gh release create failed.' }

Step 'Checking the published files'
$tmp = Join-Path ([IO.Path]::GetTempPath()) ("pc-release-check-" + [guid]::NewGuid().ToString('N').Substring(0, 8))
New-Item -ItemType Directory $tmp | Out-Null
try {
    Invoke-WebRequest "https://github.com/$repo/releases/latest/download/latest.json" -OutFile "$tmp\latest.json" -UseBasicParsing
    $live = Get-Content "$tmp\latest.json" -Raw | ConvertFrom-Json
    if ($live.version -ne $Version) { throw "releases/latest/download/latest.json says $($live.version), not $Version (GitHub may need a minute)." }
    Invoke-WebRequest $live.installer.url -OutFile "$tmp\setup.exe" -UseBasicParsing
    if ((Sha256 "$tmp\setup.exe") -ne $latest.installer.sha256) { throw 'The published installer doesn''t match its SHA-256.' }
    Write-Host "    latest.json says $($live.version); the installer downloads and matches its SHA-256." -ForegroundColor Green
}
finally { Remove-Item $tmp -Recurse -Force -ErrorAction SilentlyContinue }
Write-Host "Published: https://github.com/$repo/releases/tag/$tag" -ForegroundColor Green
