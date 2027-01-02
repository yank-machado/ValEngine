# Builds, tests and delivers without getting in the way of whoever is using the computer. See docs/TESTING.md.
#   dev.ps1 setup                      gets CUE4Parse ready and builds the extractor
#   dev.ps1 package                    what goes in a release, in build\package: the .zip, the update of who has the game, and their SHA-256
#   dev.ps1 build                      compiles, with low priority
#   dev.ps1 test                       automatic tests
#   dev.ps1 data                       creates or updates build\data, the copy of the played data to work on
#   dev.ps1 run <map> <folder> [fps] [menu 0|1]    test mode, unseen; the VAL_* variables apply
#   dev.ps1 publish                    delivers the build and the changed data; the game takes them the next time it opens.
#                                      Every delivery gets a new version, in the file VERSION
param([Parameter(Mandatory)][ValidateSet('setup', 'package', 'build', 'test', 'data', 'run', 'publish')][string]$Command,
    [string]$Map = 'Skins', [string]$Folder, [int]$Fps = 120, [int]$Menu = 0, [int]$Timeout = 300)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
# VAL_BUILD: another build folder, for two tasks at the same time
$build = Join-Path $root $(if ($env:VAL_BUILD) { $env:VAL_BUILD } else { 'build' })
$exe = "$build\Release\ValEngine.exe"
# the folder the person plays in, when it is not this one: the first line of local\play-folder.txt
$player = $root
if (Test-Path "$root\local\play-folder.txt") { $player = (Get-Content "$root\local\play-folder.txt" -TotalCount 1).Trim() }
if (!(Test-Path $player)) { throw "local\play-folder.txt says a folder that does not exist: $player" }
$data = "$player\data"; $copy = "$build\data"; $list = "$build\data.csv"
$ownedByPlayer = '\.log$|^loadout\.txt$|^extract_queue\.txt$'

function Find-Tool([string]$name) {
    $c = Get-Command $name -ErrorAction SilentlyContinue
    if ($c) { return $c.Source }
    $vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -property installationPath
    "$vs\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\$name.exe"
}

# CUE4Parse at the commit of the repository, with the few changes of third_party\cue4parse.patch
function Initialize-Parser {
    $parser = "$root\third_party\CUE4Parse"; $patch = "$root\third_party\cue4parse.patch"
    if (!(Test-Path "$parser\CUE4Parse")) { git -C $root submodule update --init third_party/CUE4Parse }
    if (!(Test-Path "$parser\CUE4Parse-Natives\ACL\external\acl\external\rtm\includes")) {
        git -C $parser submodule update --init --recursive CUE4Parse-Natives/ACL/external/acl
    }
    $ErrorActionPreference = 'Continue'
    git -C $parser apply --check --reverse --ignore-whitespace $patch 2>$null
    if ($LASTEXITCODE) { git -C $parser apply --ignore-whitespace $patch }
    if ($LASTEXITCODE) { throw 'CUE4Parse could not be changed: third_party\cue4parse.patch does not fit it' }
    # its examples and tests are not needed here
    git -C $parser sparse-checkout set --no-cone '/*' '!/CUE4Parse.Example/' '!/CUE4Parse.Tests/'
    # nothing leaves this computer without tools\check_clean.ps1
    git -C $root config core.hooksPath tools/hooks
    # its native part is built with cmake
    $env:PATH = (Split-Path (Find-Tool cmake)) + ';' + $env:PATH
}

# Nearly all the files are in a few projects, and MSBuild compiles the ones of a project one by one. With this it compiles several, and
# the limit is of the whole build, not of each project.
$several = '/p:UseMultiToolTask=true', '/p:EnforceProcessCountAcrossBuilds=true'

function Assert-Done([string]$what) { if ($LASTEXITCODE) { throw "$what failed" } }

# Everything a player needs, without anything installed besides VALORANT, and nothing of this computer in it.
function New-Package {
    Initialize-Parser
    $cmake = Find-Tool cmake; $out = "$root\build\package"; $folder = "$out\ValEngine"
    if (Test-Path $folder) { Remove-Item $folder -Recurse -Force }
    & $cmake -S $root -B "$out\cmake" -A x64 '-DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded' | Out-Host; Assert-Done 'cmake'
    & $cmake --build "$out\cmake" --config Release --target ValEngine launcher --parallel -- /v:m /nologo /nr:false $several | Out-Host; Assert-Done 'The build'
    dotnet publish "$root\tools\extractor" -c Release -r win-x64 --self-contained -o "$folder\play\extractor" `
        -p:DebugType=none -p:DebugSymbols=false "-p:PathMap=$root=/ValEngine" --artifacts-path "$out\dotnet" -v:m -nologo | Out-Host
    Assert-Done 'The extractor'
    if (!(Test-Path "$folder\play\extractor\CUE4Parse-Natives.dll")) { throw 'CUE4Parse-Natives.dll was not built' }
    [void](New-Item -ItemType Directory -Force "$folder\local")
    Copy-Item "$out\cmake\Release\ValEngine.exe" "$folder\play"
    Copy-Item "$root\VERSION" "$folder\play\version.txt"
    Copy-Item "$out\cmake\launcher\Release\ValEngine.exe", "$root\.env.example", "$root\README.md", "$root\LICENSE", "$root\THIRD_PARTY.md" $folder
    Copy-Item "$root\third_party\licenses" "$folder\licenses" -Recurse
    Set-Content "$folder\local\put the usmap here.txt" 'The type mappings go in this folder, as valorant.usmap. README.md says more, in "Play".' -Encoding ascii
    # .NET is most of the package, and who already has this one does not download it again
    $deps = Get-Content "$folder\play\extractor\extractor.deps.json" -Raw | ConvertFrom-Json
    $packs = $deps.targets.($deps.runtimeTarget.name).PSObject.Properties | Where-Object Name -like 'runtimepack.*'
    $runtime = @($packs | ForEach-Object { $_.Value.runtime, $_.Value.native } | Where-Object { $_ } | ForEach-Object { $_.PSObject.Properties.Name } | Sort-Object -Unique)
    if (!$runtime) { throw '.NET was not found in the extractor' }
    $sums = ($runtime | ForEach-Object { "$_ $((Get-FileHash "$folder\play\extractor\$_" -Algorithm SHA256).Hash)" }) -join "`n"
    $id = ([BitConverter]::ToString([Security.Cryptography.SHA256]::Create().ComputeHash([Text.Encoding]::UTF8.GetBytes($sums))) -replace '-').Substring(0, 16).ToLower()
    [IO.File]::WriteAllText("$folder\play\extractor\runtime.txt", "$id`n")
    & "$PSScriptRoot\check_clean.ps1" $folder
    $full = (Get-Content "$root\VERSION" -TotalCount 1).Trim(); $version = $full -replace '\.\d+$'
    $zip = "ValEngine-$version-windows-x64.zip"
    Get-ChildItem $out -File | Remove-Item
    & "$env:SystemRoot\System32\tar.exe" -a -c -f "$out\$zip" -C $out ValEngine; Assert-Done 'The .zip'
    # the same without .NET: the button of the game downloads it. Not called .zip, for nobody to take it for the game
    $update = "ValEngine-$version.update"
    $skipped = @($runtime | ForEach-Object { "$folder\play\extractor\$($_.Replace('/', '\'))" })
    $inside = @(Get-ChildItem $folder -Recurse -File -Force | Where-Object { $skipped -notcontains $_.FullName } |
        ForEach-Object { $_.FullName.Substring($out.Length + 1).Replace('\', '/') } | Where-Object { $_ -notlike 'ValEngine/local/*' })
    [IO.File]::WriteAllText("$out\cmake\update.list", ($inside -join "`n") + "`n")
    & "$env:SystemRoot\System32\tar.exe" -c --format zip -f "$out\$update" -C $out -T "$out\cmake\update.list"; Assert-Done 'The update'
    $hash = @{}; foreach ($f in $zip, $update) { $hash[$f] = (Get-FileHash "$out\$f" -Algorithm SHA256).Hash.ToLower() }
    # what the game reads to know that there is a new version (src\update\package.h)
    [IO.File]::WriteAllText("$out\update.txt", "ValEngine-update 1`nversion $full`nruntime $id`n" +
        "programs $update $((Get-Item "$out\$update").Length) $($hash[$update])`nwhole $zip $((Get-Item "$out\$zip").Length) $($hash[$zip])`n")
    [IO.File]::WriteAllText("$out\SHA256SUMS.txt", "$($hash[$zip])  $zip`n$($hash[$update])  $update`n")
    foreach ($f in $zip, $update) { "$out\$f ($([Math]::Round((Get-Item "$out\$f").Length / 1MB, 1)) MB)"; "SHA-256: $($hash[$f])" }
}

# relative path -> size and date of each file, without the chunks, which Copy-Chunks takes
function Get-Files([string]$dir) {
    $r = @{}
    if (!(Test-Path $dir)) { return $r }
    $top = Get-ChildItem $dir | Where-Object Name -ne 'chunks'
    foreach ($f in @($top | Where-Object { !$_.PSIsContainer }) + @($top | Where-Object PSIsContainer | Get-ChildItem -Recurse -File)) {
        $r[$f.FullName.Substring($dir.Length + 1)] = "$($f.Length) $($f.LastWriteTimeUtc.Ticks)"
    }
    $r
}

function Read-List {
    $r = @{}
    if (Test-Path $list) { Import-Csv $list -Encoding UTF8 | ForEach-Object { $r[$_.Path] = $_.Stamp } }
    $r
}

# Big files are always replaced whole by the extractor, so a hard link is enough: it takes no space and the original stays as it is.
# Text files can be rewritten in place and need a real copy.
$rewritten = '\.(txt|skins|log|beatmap|banner|sound|version)$'
function Copy-Light([string]$from, [string]$to) {
    [void][IO.Directory]::CreateDirectory((Split-Path $to))
    if ([IO.File]::Exists($to)) { [IO.File]::Delete($to) }
    if ($from -match $rewritten -or ![Val.Links]::CreateHardLinkW($to, $from, [IntPtr]::Zero)) {
        [IO.File]::Copy($from, $to)
    }
}

# The pieces of the skins are named after what they hold: only the missing ones go.
function Copy-Chunks([string]$from, [string]$to, [string]$except) {
    if (!(Test-Path "$from\chunks")) { return }
    foreach ($f in Get-ChildItem "$from\chunks" -Recurse -File | Where-Object Name -match '^[0-9a-f]{32}$') {
        $p = $f.FullName.Substring($from.Length + 1)
        if ([IO.File]::Exists("$to\$p") -or ($except -and [IO.File]::Exists("$except\$p"))) { continue }
        Copy-Light $f.FullName "$to\$p"
    }
}

# The version a file was read with (data_versions.txt) is written next to it, and goes where it goes. Without one, it is the first.
function Copy-Version([string]$from, [string]$to, [string]$there) {
    if ([IO.File]::Exists("$from.version")) { Copy-Light "$from.version" "$to.version" }
    elseif ([IO.File]::Exists("$there.version")) { [IO.File]::WriteAllText("$to.version", "1`n") }
}

# The number a file was read with. The sounds of the surfaces have a single one, on their list.
function Get-Number([string]$folder, [string]$p) {
    $file = if ($p -like 'surfaces\*') { "$folder\surfaces\list.txt.version" } else { "$folder\$p.version" }
    if ([IO.File]::Exists($file)) { [int][IO.File]::ReadAllText($file) } else { 1 }
}

function Update-Copy {
    # each folder has its own chunks: a link to the folder of the other would let a cleanup here delete the ones there
    if ((Test-Path "$copy\chunks") -and (Get-Item "$copy\chunks").LinkType) { [IO.Directory]::Delete("$copy\chunks") }
    Copy-Chunks $data $copy
    $theirs = Get-Files $data; $mine = Get-Files $copy; $known = Read-List
    $kept = 0; $new = 0
    foreach ($p in $theirs.Keys) {
        if ($p -like '*.version') { continue }
        if ($mine[$p] -eq $theirs[$p]) {
            $known[$p] = $theirs[$p]
            # two copies of the same: back to one on the disk
            if ($p -notmatch $rewritten -and [Val.Links]::Count("$data\$p") -eq 1) { Copy-Light "$data\$p" "$copy\$p" }
            continue
        }
        if ($mine[$p] -and $mine[$p] -ne $known[$p]) { $kept++; continue }  # changed here
        Copy-Light "$data\$p" "$copy\$p"
        Copy-Version "$data\$p" "$copy\$p" "$copy\$p"
        $known[$p] = $theirs[$p]; $new++
    }
    $known.GetEnumerator() | ForEach-Object { [pscustomobject]@{Path = $_.Key; Stamp = $_.Value} } |
        Export-Csv $list -NoTypeInformation -Encoding UTF8
    if (Test-Path "$player\beatmaps") {
        foreach ($f in Get-ChildItem "$player\beatmaps" -Recurse -File) {
            $to = "$build\beatmaps" + $f.FullName.Substring("$player\beatmaps".Length)
            if (![IO.File]::Exists($to)) { Copy-Light $f.FullName $to }
        }
    }
    "build\data: $new files updated, $kept changed here and kept"
}

# What opens the game, and the key and the mappings it reads VALORANT with.
function Update-Launchers {
    $files = @(Get-Item "$build\launcher\Release\ValEngine.exe", "$root\.env" -Force) + @(Get-ChildItem "$root\local\*.usmap")
    foreach ($f in $files) {
        $to = if ($f.Extension -eq '.exe') { "$player\$($f.Name)" } else { $player + $f.FullName.Substring($root.Length) }
        if ((Test-Path $to) -and (Get-FileHash $to).Hash -eq (Get-FileHash $f.FullName).Hash) { continue }
        [void][IO.Directory]::CreateDirectory((Split-Path $to))
        Copy-Item $f.FullName $to -Force
        "updated: $($f.Name)"
    }
}

# VERSION is <big changes>.<new features>.<delivery>.<build>. A delivery raises the third number by itself, and the build is the number of
# minutes since July of 2015, always higher and as long as the one of the game. The first two are raised by hand, with the third back to 00.
function Step-Version {
    $v = (Get-Content "$root\VERSION" -TotalCount 1).Trim() -split '\.'
    $v[2] = '{0:00}' -f ([int]$v[2] + 1)
    $v[3] = [string][Math]::Floor(([DateTime]::UtcNow - [DateTime]'2015-07-01').TotalMinutes)
    $new = $v -join '.'
    [IO.File]::WriteAllText("$root\VERSION", "$new`n")
    $new
}

function Publish-Build {
    $next = "$player\play\next"; $staging = "$player\play\staging"
    # data_versions.txt is inside the extractor too, and affected.ps1 may have changed it since the last time it was built
    dotnet build "$root\tools\extractor" -c Release -v:q -nologo -clp:ErrorsOnly | Out-Host; Assert-Done 'The extractor'
    # one delivery still waiting: this one goes on top of it
    if ((Test-Path $next) -and !(Test-Path $staging)) { Rename-Item $next 'staging' }
    [void](New-Item -ItemType Directory -Force "$staging\app\extractor", "$staging\data")
    Copy-Item $exe "$staging\app\ValEngine.exe" -Force
    $version = Step-Version
    Copy-Item "$root\VERSION" "$staging\app\version.txt" -Force
    $extractor = "$root\tools\extractor\bin\Release\net10.0"
    if (Test-Path $extractor) { Copy-Item "$extractor\*" "$staging\app\extractor" -Recurse -Force }
    if ($player -ne $root) { Update-Launchers }
    $theirs = Get-Files $data; $mine = Get-Files $copy; $known = Read-List
    foreach ($p in $mine.Keys) {
        if ($p -like '*.version' -or $p -match $ownedByPlayer -or $mine[$p] -eq $theirs[$p] -or $mine[$p] -eq $known[$p]) { continue }
        # the game reads an old map again by itself, when it is clicked
        if ($p -match '^[^\\]+\.(map|air|amb)$') { continue }
        # a skin the player deleted, or read again since, stays that way: the game reads the missing ones when they are chosen
        if ($p -like 'skins\*' -and (!$theirs[$p] -or [long]($theirs[$p] -split ' ')[1] -ge [long]($mine[$p] -split ' ')[1])) { continue }
        # the game has already read a newer one there
        if ($theirs[$p] -and (Get-Number $data $p) -gt (Get-Number $copy $p)) { continue }
        Copy-Light "$copy\$p" "$staging\data\$p"
        Copy-Version "$copy\$p" "$staging\data\$p" "$data\$p"
        "data: $p"
    }
    if (Test-Path "$staging\data\skins") { Copy-Chunks $copy "$staging\data" $data }
    Rename-Item $staging 'next'
    "Version $version ready: the game takes it the next time it opens."
}

if (!('Val.Links' -as [type])) {
    Add-Type -TypeDefinition @'
using System; using System.IO; using System.Runtime.InteropServices;
namespace Val {
    public static class Links {
        [DllImport("kernel32.dll", CharSet = CharSet.Unicode)] public static extern bool CreateHardLinkW(string to, string from, IntPtr zero);
        [DllImport("kernel32.dll")] static extern bool GetFileInformationByHandle(IntPtr h, [Out] uint[] info);
        // how many names this file has on the disk; 0 when it cannot be read
        public static uint Count(string file) {
            try {
                using (var f = new FileStream(file, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete)) {
                    var info = new uint[13];
                    return GetFileInformationByHandle(f.SafeFileHandle.DangerousGetHandle(), info) ? info[10] : 0;
                }
            } catch (IOException) { return 0; }
        }
    }
}
'@
}
# what this starts inherits it: the game and the rest of the computer come first
(Get-Process -Id $PID).PriorityClass = 'BelowNormal'

switch ($Command) {
    'setup' {
        Initialize-Parser
        dotnet build "$root\tools\extractor" -c Release -v:m -nologo
        exit $LASTEXITCODE
    }
    'package' { New-Package }
    'build' {
        $cmake = Find-Tool cmake
        if (!(Test-Path "$build\CMakeCache.txt")) { & $cmake -S $root -B $build -A x64 }
        # two processors stay for whoever is using the computer; on GitHub there is nobody
        $cores = if ($env:CI) { [Environment]::ProcessorCount } else { [Math]::Max(1, [Environment]::ProcessorCount - 2) }
        & $cmake --build $build --config Release --parallel $cores -- /v:m /nologo /nr:false $several "/p:MultiProcMaxCount=$cores"
        $failed = $LASTEXITCODE
        if (!$failed) {
            Copy-Item "$root\VERSION" "$build\Release\version.txt" -Force
            Copy-Item "$build\launcher\Release\ValEngine.exe" $root -Force
        }
        exit $failed
    }
    'test' {
        & (Find-Tool ctest) --test-dir $build -C Release --output-on-failure
        exit $LASTEXITCODE
    }
    'data' { Update-Copy }
    'publish' { Publish-Build }
    'run' {
        if (!$Folder) { throw 'Say the folder for the results.' }
        if (!(Test-Path $copy)) { Update-Copy }
        $Folder = (New-Item -ItemType Directory -Force $Folder).FullName
        Remove-Item "$Folder\*.bmp", "$Folder\*.png", "$Folder\measurement.txt" -ErrorAction SilentlyContinue
        $p = Start-Process $exe "--test `"$Folder`" $Fps $Menu `"$copy\$Map.map`"" -PassThru
        if (!$p.WaitForExit($Timeout * 1000)) { $p.Kill(); 'ERROR it took too long and was closed' }
        Add-Type -AssemblyName System.Drawing
        foreach ($f in Get-ChildItem $Folder -Filter *.bmp) {
            $b = [Drawing.Bitmap]::FromFile($f.FullName)
            $b.Save([IO.Path]::ChangeExtension($f.FullName, 'png'), [Drawing.Imaging.ImageFormat]::Png)
            $b.Dispose()
            Remove-Item $f.FullName
        }
        if (Test-Path "$Folder\measurement.txt") { Get-Content "$Folder\measurement.txt" } else { "ERROR no result, exit code $($p.ExitCode)" }
    }
}
