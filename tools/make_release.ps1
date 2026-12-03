# Called by release.bat: puts together the release folder and its .7z (Shagg 2026-11-12; only .7z, 2026-11-15). Never deletes: an earlier
# package goes to _old-files\release-<time>. Stops if anything private, any game file or a debug file would ship.
# The launcher is built by build.bat with the games (tools\launcher). -Version 1.0.0 writes version.txt for the
# launcher's updater.
param([string]$Version = '')
$ErrorActionPreference = 'Stop'
$Proj = Split-Path $PSScriptRoot -Parent
$Out = "$Proj\out\build\release"
$Pkg = "$Proj\out\package"
$Name = 'SkyRoad'   # the project's name (Shagg 2026-11-29)
$Dir = "$Pkg\$Name"
# the archive named for its version and system, as RecompLauncher picks a release's file (Shagg 2026-11-29)
$Archive = if ($Version) { "$Pkg\$Name-v$Version-Windows-x64.7z" } else { "$Pkg\$Name-Windows-x64.7z" }
function Fail($m) { Write-Host "STOP: $m" -ForegroundColor Red; exit 1 }
# the .7z is made with 7-Zip: without it nothing is done
$SevenZipExe = @("$env:ProgramFiles\7-Zip\7z.exe", "${env:ProgramFiles(x86)}\7-Zip\7z.exe") | Where-Object { $_ -and (Test-Path $_) } | Select-Object -First 1
if (-not $SevenZipExe) { $c = Get-Command 7z.exe -ErrorAction SilentlyContinue; if ($c) { $SevenZipExe = $c.Source } }
if (-not $SevenZipExe) { Fail '7-Zip is needed to make the release (.7z): https://www.7-zip.org' }
if ($Version -and $Version -notmatch '^[0-9]+\.[0-9]+\.[0-9]+([.-][A-Za-z0-9]+)*$') { Fail "the version should look like 1.0.0, not $Version" }

# the launcher: built with the games by build.bat (tools\launcher: SDL3 + Dear ImGui in the in-game menu's look,
# Shagg 2026-11-29), shipped under the name players, shortcuts and RecompLauncher know
$Built = "$Out\SkyRoadLauncher.exe"
if (-not (Test-Path $Built)) { Fail "the launcher wasn't built ($Built): run build.bat first" }
$Launcher = "$Out\CrimsonSkiesLauncher.exe"
if (Test-Path $Launcher) {
    $old = "$Proj\_old-files\launcher-$(Get-Date -Format 'yyyy-MM-dd_HH-mm-ss')"
    New-Item -ItemType Directory -Force $old | Out-Null
    Move-Item $Launcher $old
}
Copy-Item $Built $Launcher

# the US disc's exe is built only when the US disc is there (CMakeLists.txt): shipped when it is
foreach ($f in "$Out\CrimsonSkies.exe", "$Launcher", "$Out\realesrgan\live_list.txt", "$Proj\recomplauncher.json",
               "$Proj\LICENSE", "$Proj\THIRD_PARTY.txt", "$Proj\docs\README-game.txt", "$Proj\RELEASE_NOTES.md", "$Proj\licenses\README.txt") {
    if (-not (Test-Path $f)) { Fail "missing $f (build first)" }
}
if (Test-Path $Pkg) {
    $old = "$Proj\_old-files\release-$(Get-Date -Format 'yyyy-MM-dd_HH-mm-ss')"
    New-Item -ItemType Directory -Force $old | Out-Null
    Move-Item $Pkg $old
}
New-Item -ItemType Directory -Force "$Dir\realesrgan", "$Dir\licenses", "$Dir\game-jp", "$Dir\game-us" | Out-Null

# the games, the launcher, and the files they load
Copy-Item "$Out\CrimsonSkies.exe", $Launcher $Dir
# (to-do 2026-12-03) the release says Japanese, US and European discs: without the US game it isn't made
if (-not (Test-Path "$Out\CrimsonSkiesUS.exe")) { Fail 'CrimsonSkiesUS.exe is not built: the release promises US and European discs' }
Copy-Item "$Out\CrimsonSkiesUS.exe" $Dir
if ($Version) { Set-Content "$Dir\version.txt" -Encoding ascii -Value $Version }
# (review 2026-11-27) vcomp140.dll is never shipped (the launcher downloads it with Real-ESRGAN): a developer's own
# copy in out\build\release used to slip in, against what THIRD_PARTY.txt and the README say
$dlls = 'ncnn.dll', 'amd_fidelityfx_loader_dx12.dll', 'amd_fidelityfx_upscaler_dx12.dll',
        'amd_fidelityfx_framegeneration_dx12.dll', 'sl.interposer.dll', 'sl.common.dll', 'sl.dlss.dll', 'sl.dlss_g.dll',
        'sl.pcl.dll', 'sl.reflex.dll', 'nvngx_dlss.dll', 'nvngx_dlssg.dll'
foreach ($d in $dlls) { if (Test-Path "$Out\$d") { Copy-Item "$Out\$d" $Dir } else { Write-Host "  (not shipped, not built: $d)" } }
# Microsoft's shader compiler (Windows SDK, redistributable): Windows has its own, Proton / Wine's stand-in can't compile
# every shader the renderer makes, so the launcher points Wine at this one (Shagg 2026-11-26: anticipate Proton)
$d3dc = "${env:ProgramFiles(x86)}\Windows Kits\10\Redist\D3D\x64\d3dcompiler_47.dll"
if (Test-Path $d3dc) { Copy-Item $d3dc $Dir } else { Write-Host '  (not shipped: the Windows SDK has no Redist\D3D\x64\d3dcompiler_47.dll)' -ForegroundColor Yellow }
Copy-Item "$Out\realesrgan\live_list.txt" "$Dir\realesrgan"
# the players' guide as README.txt (the GitHub page's README.md is for the project page), and this release's notes
# (Shagg 2026-11-28)
Copy-Item "$Proj\docs\README-game.txt" "$Dir\README.txt"
Copy-Item "$Proj\RELEASE_NOTES.md" "$Dir\RELEASE-NOTES.txt"
Copy-Item "$Proj\LICENSE", "$Proj\THIRD_PARTY.txt" $Dir
# RecompLauncher's description of this release, beside the launcher it starts (recomplauncher.json)
Copy-Item "$Proj\recomplauncher.json" $Dir
# the launcher draws with these too (review 2026-11-29): a release without them stops here
if (-not (Test-Path "$Out\glyphs") -or -not (Get-ChildItem "$Out\fonts\*.ttf" -ErrorAction SilentlyContinue)) { Fail 'the button pictures (glyphs) or the fonts are missing from the build' }
Copy-Item "$Out\glyphs" "$Dir\glyphs" -Recurse   # the controllers' button pictures (Kenney, CC0)
New-Item -ItemType Directory -Force "$Dir\fonts" | Out-Null; Copy-Item "$Out\fonts\*.ttf" "$Dir\fonts"   # the menu's and launcher's (SIL OFL)
Copy-Item "$Proj\licenses\*" "$Dir\licenses"
$put = "Put your own copy of Crimson Skies: High Road to Revenge here: the files from the disc, or the disc image (.iso).`r`n"
Set-Content "$Dir\game-jp\PUT_THE_JAPANESE_DISC_HERE.txt" -Encoding ascii -Value $put
Set-Content "$Dir\game-us\PUT_THE_US_OR_EUROPEAN_DISC_HERE.txt" -Encoding ascii -Value $put

# checks: nothing private, no game data, no debug files
# (.png / .dds: pictures, as the menu's art made from the player's game files, never ship; the button pictures in
# glyphs\ are Kenney's, not the game's)
$bad = Get-ChildItem $Dir -Recurse -File | Where-Object { ($_.Extension -in '.pdb', '.xbe', '.iso', '.bin', '.log', '.toml', '.ini', '.png', '.dds' -and
    -not ($_.Extension -eq '.png' -and $_.FullName.StartsWith("$Dir\glyphs\"))) -or $_.Name -like 'savestudy*' }
if ($bad) { Fail ("should not ship: " + (($bad | ForEach-Object { $_.Name }) -join ', ')) }
# words that must never ship: this PC's user and computer names, and the owner's own words kept in
# private-words.txt beside this project (one per line; that file is never in git). None are written here: this
# file is published
$words = @($env:USERNAME, $env:COMPUTERNAME)
if (Test-Path "$Proj\private-words.txt") { $words += Get-Content "$Proj\private-words.txt" }
$who = (@($words | Where-Object { $_ -and $_.Trim().Length -ge 3 } | ForEach-Object { [regex]::Escape($_.Trim()) })) -join '|'
$paths = 'C:\\Users\\|/Users/|OneDrive'
$pat = (@($who, 'gmail', 'hotmail', $paths) | Where-Object { $_ }) -join '|'
foreach ($f in Get-ChildItem $Dir -Recurse -File) {
    # the licences in licenses\ name their authors' mail addresses (the fonts', SMAA's): there only this project's
    # private words are looked for
    $p = if ($f.DirectoryName -eq "$Dir\licenses") { (@($who, $paths) | Where-Object { $_ }) -join '|' } else { $pat }
    if ($f.Extension -in '.txt', '.md') { $hit = Select-String -Path $f.FullName -Pattern $p -List }
    else {
        # programs hold text as single bytes and as UTF-16 (the launcher's strings, the game's L"..."): both looked at
        # (review); this project's own programs also for a C:\Users\ path (others' DLLs may hold their builders')
        $b = [IO.File]::ReadAllBytes($f.FullName)
        $hit = $false
        foreach ($t in [Text.Encoding]::ASCII.GetString($b), [Text.Encoding]::Unicode.GetString($b)) {
            if (($who -and $t -match $who) -or ($f.Name -like 'CrimsonSkies*.exe' -and $t -match '\\Users\\[A-Za-z]')) { $hit = $true }
        }
    }
    if ($hit) { Fail "private text in $($f.Name)" }
}
# the files at the archive's top, not inside a SkyRoad\ folder (Shagg 2026-11-30: "an extra folder in the middle");
# the launcher's updater takes either
& $SevenZipExe a -t7z -mx=9 -bso0 -bsp0 $Archive "$Dir\*" | Out-Null
if ($LASTEXITCODE -ne 0 -or -not (Test-Path $Archive)) { Fail '7-Zip could not make the .7z' }
# its SHA-256 beside it: the launcher's updater checks the download against it
$h = (Get-FileHash $Archive -Algorithm SHA256).Hash.ToLowerInvariant()
Set-Content "$Archive.sha256" -Encoding ascii -Value "$h  $([IO.Path]::GetFileName($Archive))"
Write-Host ''
Write-Host ("Release ready: {0} ({1} MB)" -f $Archive, [math]::Round((Get-Item $Archive).Length / 1MB, 1)) -ForegroundColor Green
Get-ChildItem $Dir -Recurse -File | ForEach-Object { '  {0,-48} {1,12:N0}' -f $_.FullName.Substring($Dir.Length + 1), $_.Length }
