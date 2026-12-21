# Publishes HellForge into an installation's app folder: the launcher, command-line tool, Steam ownership probe and
# Sync Inventory's capture proxy as self-contained Windows builds (no .NET installation needed), the native Linux
# launcher, command-line tool and capture proxy, the HellForge engine (its session runner, local backend, mod loader and
# stand-ins, and the network block and ownership scripts: the package scripts/Build-Engine.ps1 builds from this
# repository), the mod SDK, the bundled mods and the profile templates. Everything else in the installation (game, user
# data, profiles, logs) is left alone. The new app is staged in the installation's temp folder and swapped in at the end.
# -PayloadFolder instead writes the same files (app\ and the top-level program) into a folder for scripts/Package-HellForge.ps1.
# The engine is built first (scripts/Build-Engine.ps1, with -SteamApi or -SteamExports passed on); -EnginePackage uses a package built
# already (artifacts/engine-package/hellforge-engine-<version>.zip) instead.
param([string]$InstallRoot,[string]$PayloadFolder,[string]$EnginePackage,[string]$SteamApi,[string]$SteamExports)
$ErrorActionPreference='Stop'
Set-StrictMode -Version Latest
$project=Split-Path -Parent $PSScriptRoot
if([bool]$InstallRoot -eq [bool]$PayloadFolder){throw 'Pass -InstallRoot (update an installation) or -PayloadFolder (stage for packaging).'}
if($InstallRoot){
    $InstallRoot=[IO.Path]::GetFullPath($InstallRoot)
    # An installation from before the rename (HD2 Beyond The Stars) has bts-install.json; it gets the new name.
    $legacyMarker=Join-Path $InstallRoot 'bts-install.json'
    if(-not(Test-Path -LiteralPath (Join-Path $InstallRoot 'hellforge-install.json')) -and (Test-Path -LiteralPath $legacyMarker)){
        Move-Item -LiteralPath $legacyMarker -Destination (Join-Path $InstallRoot 'hellforge-install.json')
    }
    if(-not(Test-Path -LiteralPath (Join-Path $InstallRoot 'hellforge-install.json'))){throw ('Not a HellForge installation: '+$InstallRoot)}
    $running=@(Get-Process HellForge.Launcher,HellForge.LocalBackend,HellForge.Cli,HellForge.Session -ErrorAction SilentlyContinue|Where-Object {$_.Path -and $_.Path.StartsWith($InstallRoot+'\',[StringComparison]::OrdinalIgnoreCase)})
    if($running.Count){throw 'Close the installation''s launcher and sessions first.'}
    $staging=Join-Path $InstallRoot 'temp/app-staging'
}else{
    $PayloadFolder=[IO.Path]::GetFullPath($PayloadFolder)
    $staging=Join-Path $project 'artifacts/package/app-staging'
}
# The engine package, built from this repository unless -EnginePackage names one; every file is checked against its
# engine.json below.
if(-not $EnginePackage){
    # its own PowerShell process: the engine build does not run reliably inside another script's session
    $engineArgs=@('-NoProfile','-ExecutionPolicy','Bypass','-File',(Join-Path $PSScriptRoot 'Build-Engine.ps1'))
    if($SteamApi){$engineArgs+=@('-SteamApi',$SteamApi)}
    if($SteamExports){$engineArgs+=@('-SteamExports',$SteamExports)}
    & powershell @engineArgs
    if($LASTEXITCODE){throw 'Building the engine failed (scripts/Build-Engine.ps1).'}
    $engineVersion=([xml](Get-Content -LiteralPath (Join-Path $project 'Directory.Build.props') -Raw)).Project.PropertyGroup.EngineVersion
    $EnginePackage=Join-Path $project ('artifacts/engine-package/hellforge-engine-'+$engineVersion+'.zip')
}
$EnginePackage=[IO.Path]::GetFullPath($EnginePackage)
if(-not(Test-Path -LiteralPath $EnginePackage)){throw ('The engine package is missing: '+$EnginePackage)}
$engineHash=(Get-FileHash -LiteralPath $EnginePackage).Hash

if(Test-Path -LiteralPath $staging){Remove-Item -LiteralPath $staging -Recurse -Force}
New-Item -ItemType Directory $staging|Out-Null
foreach($app in @(
    @{folder='launcher';project='src/HellForge.Launcher/HellForge.Launcher.csproj'},
    @{folder='cli';project='src/HellForge.Cli/HellForge.Cli.csproj'},
    @{folder='steamprobe';project='src/HellForge.SteamProbe/HellForge.SteamProbe.csproj'})){
    Write-Output ('Publishing '+$app.folder)
    dotnet publish (Join-Path $project $app.project) -c Release -r win-x64 --self-contained true -p:PublishSingleFile=false -p:DebugType=none -p:DebugSymbols=false --nologo -v q -o (Join-Path $staging $app.folder)
    if($LASTEXITCODE){throw ('Publishing '+$app.folder+' failed.')}
}
Write-Output 'Publishing capture'
dotnet publish (Join-Path $project 'src/HellForge.CaptureProxy/HellForge.CaptureProxy.csproj') -c Release -f net10.0-windows -r win-x64 --self-contained true -p:PublishSingleFile=false -p:DebugType=none -p:DebugSymbols=false --nologo -v q -o (Join-Path $staging 'capture')
if($LASTEXITCODE){throw 'Publishing capture failed.'}
Write-Output 'Publishing launcher-linux'
dotnet publish (Join-Path $project 'src/HellForge.Launcher/HellForge.Launcher.csproj') -c Release -r linux-x64 --self-contained true -p:DebugType=none -p:DebugSymbols=false --nologo -v q -o (Join-Path $staging 'launcher-linux')
if($LASTEXITCODE){throw 'Publishing launcher-linux failed.'}
# The Linux app-menu icon: setup copies this into the home's hicolor theme. Fail the publish when the source is absent
# rather than ship an installation whose menu entry has no icon.
$linuxIcon=Join-Path $project 'native/editor/assets/hellforge-icon.png'
if(-not(Test-Path -LiteralPath $linuxIcon)){throw ('The Linux app-menu icon is missing: '+$linuxIcon)}
Copy-Item -LiteralPath $linuxIcon -Destination (Join-Path $staging 'launcher-linux/hellforge-icon.png')
# app/capture-linux: the same capture logic as a native Linux program. It runs unprivileged; the installed
# linux/capture-helper.sh owns /etc/hosts and runs the installed root-owned capture-relay for the 127.0.0.1:443 relay, and
# the supervisor uses Wine's reg.exe only for the game prefix's Root store.
Write-Output 'Publishing capture-linux'
dotnet publish (Join-Path $project 'src/HellForge.CaptureProxy/HellForge.CaptureProxy.csproj') -c Release -f net10.0 -r linux-x64 --self-contained true -p:PublishSingleFile=false -p:DebugType=none -p:DebugSymbols=false --nologo -v q -o (Join-Path $staging 'capture-linux')
if($LASTEXITCODE){throw 'Publishing capture-linux failed.'}
# app/cli-linux: the native Linux build agent hellforge-linux.sh runs before a session to compile source mods, and the
# launcher's Build now runs for one mod. Self-contained, like the launcher.
Write-Output 'Publishing cli-linux'
dotnet publish (Join-Path $project 'src/HellForge.Cli/HellForge.Cli.csproj') -c Release -r linux-x64 --self-contained true -p:PublishSingleFile=false -p:DebugType=none -p:DebugSymbols=false --nologo -v q -o (Join-Path $staging 'cli-linux')
if($LASTEXITCODE){throw 'Publishing cli-linux failed.'}
# app/backend-linux: the local backend's profile commands (account import preview, import, restore) for the native
# launcher. Self-contained like cli-linux; NativeAOT does not cross-compile to Linux, so it is a normal .NET publish.
Write-Output 'Publishing backend-linux'
dotnet publish (Join-Path $project 'src/HellForge.LocalBackend/HellForge.LocalBackend.csproj') -c Release -r linux-x64 --self-contained true -p:PublishAot=false -p:PublishSingleFile=false -p:DebugType=none -p:DebugSymbols=false --nologo -v q -o (Join-Path $staging 'backend-linux')
if($LASTEXITCODE){throw 'Publishing backend-linux failed.'}
# The Steam download's libraries (SteamKit2: LGPL-2.1; protobuf-net: Apache-2.0; QRCoder, ZstdSharp.Port, System.IO.Hashing:
# MIT) ship with their licences and notices beside them, in licences/ (HellForge.SteamDownload.csproj puts them there).
foreach($folder in @('launcher','cli','launcher-linux','cli-linux')){
    foreach($name in @('THIRD-PARTY-NOTICES.txt','SteamKit2-LICENSE.txt','Apache-2.0.txt','protobuf-net-LICENSE.txt','QRCoder-LICENSE.txt','ZstdSharp.Port-LICENSE.txt','zstd-LICENSE.txt','System.IO.Hashing-LICENSE.txt')){
        if(-not(Test-Path -LiteralPath (Join-Path $staging ($folder+'/licences/'+$name)))){throw ('app/'+$folder+' lacks licences/'+$name+'.')}
    }
}

# The engine: session runner, backend, mod loader and stand-ins, and its scripts, as its package has them.
Add-Type -AssemblyName System.IO.Compression.FileSystem
$engineFolder=Join-Path $staging 'engine-unpacked'
[IO.Compression.ZipFile]::ExtractToDirectory($EnginePackage,$engineFolder)
$engine=Get-Content -LiteralPath (Join-Path $engineFolder 'engine.json') -Raw|ConvertFrom-Json
if($engine.build -cne (Get-Content -LiteralPath (Join-Path $project 'src/HellForge.Core/supported-build.json') -Raw|ConvertFrom-Json).buildId){
    throw ('The engine package is for game build '+$engine.build+', not this HellForge''s.')
}
foreach($entry in $engine.files.PSObject.Properties){
    $file=Join-Path $engineFolder $entry.Name
    if(-not(Test-Path -LiteralPath $file) -or (Get-FileHash -LiteralPath $file).Hash -cne $entry.Value){throw ('The engine package is damaged: '+$entry.Name)}
}
foreach($folder in @('session','backend','sdk-shims','scripts')){Move-Item -LiteralPath (Join-Path $engineFolder $folder) -Destination $staging}
Copy-Item -LiteralPath (Join-Path $engineFolder 'engine.json') -Destination $staging
Remove-Item -LiteralPath $engineFolder -Recurse -Force
Copy-Item -LiteralPath $EnginePackage -Destination (Join-Path $staging 'engine-package.zip')
# The mod SDK (docs/modding/first-mod.md): the headers, CMake helpers and tool pins, the mod template, and the docs a modder needs.
# Its tools (Zig, CMake, Ninja) are fetched into <installation>/tools on request (HellForge.Cli mod-tools), outside app/.
$sdkTarget=New-Item -ItemType Directory (Join-Path $staging 'sdk')
Copy-Item -Path (Join-Path $project 'native/mod-sdk/*') -Destination $sdkTarget -Recurse
# The licences: HellForge's beside the app, the SDK's (MIT-0: mods owe nothing) beside the SDK too.
foreach($name in @('LICENSE','LICENSE-EXCEPTION','LICENSE-SDK')){Copy-Item -LiteralPath (Join-Path $project $name) -Destination $staging}
Copy-Item -LiteralPath (Join-Path $project 'LICENSE-SDK') -Destination $sdkTarget
Copy-Item -LiteralPath (Join-Path $project 'templates') -Destination $sdkTarget -Recurse
# app/sdk/template-mod: the template filled in as "My Mod", to copy into <installation>/mods and rename (docs/modding/first-mod.md).
# Its paths are the ones a mod folder in mods/ has: ../../app/sdk and ../../tools.
$filled=@{'{{id}}'='yourname.my-mod';'{{name}}'='My Mod';'{{dll}}'='my_mod';'{{sdk}}'='../../app/sdk';'{{tools}}'='../../tools';'{{install}}'=''}
$template=Join-Path $project 'templates/c-mod'
foreach($file in Get-ChildItem -LiteralPath $template -Recurse -File){
    $relative=$file.FullName.Substring($template.Length+1);$text=[IO.File]::ReadAllText($file.FullName)
    foreach($key in $filled.Keys){$relative=$relative.Replace($key,$filled[$key]);$text=$text.Replace($key,$filled[$key])}
    $destination=Join-Path $sdkTarget ('template-mod/'+$relative)
    New-Item -ItemType Directory (Split-Path -Parent $destination) -Force|Out-Null
    [IO.File]::WriteAllText($destination,$text.Replace("`r`n","`n"))
}
$sdkDocs=New-Item -ItemType Directory (Join-Path $sdkTarget 'docs')
# The modding guides (docs/modding) and the pages they link to, laid out as in the repository so their links work.
Copy-Item -LiteralPath (Join-Path $project 'docs/modding') -Destination $sdkDocs -Recurse
foreach($name in @('sdk-reference.md','mods.md','lua-bridge.md','external-launchers.md')){Copy-Item -LiteralPath (Join-Path $project ('docs/'+$name)) -Destination $sdkDocs}
# Example mods to read and copy into mods/ (docs/modding/first-mod.md): their tracked files only (no local builds), with their
# CMake include pointed at the SDK's own cmake folder. more-voices is left out: it waits for wrapped game functions.
foreach($name in @('stratagem-compendium','stratagem-categories','booster-example','blue-sentry','cube-gun','model-carbine','machine-gun-10k-code','talon-liberator','golden-liberator','animated-liberator','hell-forge','hell-swarm','alpha-scavenger','stats-example','machine-gun-10k','vanilla-plus','vanilla-plus-megapack','warbond-example')){
    foreach($file in @(git -C $project ls-files ('examples/mods/'+$name))){
        $destination=Join-Path $sdkTarget $file # app/sdk/examples/mods/<name>/...
        New-Item -ItemType Directory (Split-Path -Parent $destination) -Force|Out-Null
        Copy-Item -LiteralPath (Join-Path $project $file) -Destination $destination
        if((Split-Path -Leaf $file) -eq 'CMakeLists.txt'){
            $text=[IO.File]::ReadAllText($destination).Replace('include(../../../native/mod-sdk/cmake/','include(../../../cmake/')
            [IO.File]::WriteAllText($destination,$text)
        }
    }
}
if(-not(Test-Path -LiteralPath (Join-Path $sdkTarget 'examples/mods/stratagem-compendium/hellforge-mod.json'))){throw 'The example mods were not copied.'}
# The in-game editor, as a bundled mod (src/HellForge.Core/BundledMods.cs puts it into <installation>/mods before a session
# and makes its catalogue, icons and fonts there). Only these four files and the word lists ship: the icons and fonts
# Build-Editor.ps1 may have extracted into its folder are this PC's game files.
& (Join-Path $PSScriptRoot 'Build-Editor.ps1')|Out-Null
if($LASTEXITCODE){throw 'Building the in-game editor failed.'}
$editorTarget=New-Item -ItemType Directory (Join-Path $staging 'bundled-mods/hellforge-editor')
foreach($name in @('hellforge_editor.dll','hellforge-mod.json','icon.png','imgui-LICENSE.txt')){Copy-Item -LiteralPath (Join-Path $project ('artifacts/editor/hellforge-editor/'+$name)) -Destination $editorTarget}
$editorTranslations=Join-Path $project 'artifacts/editor/hellforge-editor/translations'
if(Test-Path -LiteralPath $editorTranslations){Copy-Item -LiteralPath $editorTranslations -Destination $editorTarget -Recurse}
# Difficulty 11 (Hell Forge) and CowboyBingus's Vanilla Plus Megapack (0BSD, its LICENSE ships with it), bundled built so
# players need no compiler: their tracked files but the sources, tests, build scripts and notes (src/, tests/, scripts/,
# lint/, docs/, dot files: the source ships in app/sdk/examples/mods/<name>), and the DLL their manifest names. Hell
# Forge's icon is made by its data spec from each player's game copy. The Megapack needs no Lua loader.
# The optional Lua menu clients ship separately from its auto-installed native mod.
foreach($name in @('hell-forge','vanilla-plus-megapack')){
    $mod=Join-Path $project ('examples/mods/'+$name)
    & (Join-Path $PSScriptRoot 'Build-Mod.ps1') $mod|Out-Null
    $target=Join-Path $staging ('bundled-mods/'+$name)
    $left='^examples/mods/'+[regex]::Escape($name)+'/(src|tests|scripts|lint|docs)/|/\.[^/]+$'
    foreach($file in @(git -C $project ls-files ('examples/mods/'+$name))|Where-Object {$_ -notmatch $left}){
        $destination=Join-Path $target $file.Substring(('examples/mods/'+$name+'/').Length)
        New-Item -ItemType Directory (Split-Path -Parent $destination) -Force|Out-Null
        Copy-Item -LiteralPath (Join-Path $project $file) -Destination $destination
    }
    $dll=(Get-Content -Raw -LiteralPath (Join-Path $mod 'hellforge-mod.json')|ConvertFrom-Json).code.dll
    if(-not(Test-Path -LiteralPath (Join-Path $mod $dll))){throw ('Building the bundled mod '+$name+' failed.')}
    Copy-Item -LiteralPath (Join-Path $mod $dll) -Destination $target
}
# Outside bundled-mods: players can install this through Mods > Add mods... if they use Bingus Shared Loader.
$python=Get-Command py,python,python3 -CommandType Application -ErrorAction SilentlyContinue|Select-Object -First 1
if(-not $python){throw 'Python 3 is required to package the Megapack Lua clients.'}
$pythonArgs=@('-B')
if($python.Name -match '^py(\.exe)?$'){$pythonArgs=@('-3','-B')}
$companion=Join-Path $project 'examples/mods/vanilla-plus-megapack/scripts/package_lua_companion.py'
$optionalMods=Join-Path $staging 'optional-mods'
& $python.Source @pythonArgs $companion $optionalMods
if($LASTEXITCODE){throw 'Packaging the optional Megapack Lua clients failed.'}
& $python.Source @pythonArgs $companion --check $optionalMods
if($LASTEXITCODE){throw 'The Megapack Lua companion does not match its sources.'}
Copy-Item -LiteralPath (Join-Path $project 'data/profile-templates.json') -Destination $staging
# app/catalogue-pinned.json: the ids the supported build knows of the game's catalogues, which each player's Sync Inventory
# provides (HellForge.Core GameCatalog); app/catalogue-default: 0.4's catalogues, which an installation without a sync
# plays with until its first one.
Copy-Item -LiteralPath (Join-Path $project 'data/catalogue-pinned.json') -Destination $staging
Copy-Item -LiteralPath (Join-Path $project 'data/catalogue-default') -Destination $staging -Recurse
# app/linux: the Linux (Proton) scripts and their guide (docs/linux*.md: one folder, so its pages link each other).
$linuxTarget=New-Item -ItemType Directory (Join-Path $staging 'linux')
Copy-Item -Path (Join-Path $project 'linux/*.sh') -Destination $linuxTarget
Copy-Item -Path (Join-Path $project 'docs/linux*.md') -Destination $linuxTarget
$zig=(& (Join-Path $PSScriptRoot 'Get-BuildTools.ps1')).Zig
# The unprivileged Linux sandbox programs: the phase-1 probe and the phase-2 hf-sandbox, built with the same pinned Zig and
# shipped beside the Linux scripts. The installer makes both executable after extraction
# (LinuxAppInstaller.MakeExecutable). -s strips the debug information, as the other native builds do: it names the build
# PC's folders, which the payload must not.
$sandboxFolder=Join-Path $project 'native/linux-sandbox'
$sandboxCommon=Join-Path $sandboxFolder 'hf-sandbox-common.c'
$sandboxProbe=Join-Path $linuxTarget 'hf-sandbox-probe'
& $zig cc -target x86_64-linux-musl -static -O2 -Wall -Werror -s $sandboxCommon `
    (Join-Path $sandboxFolder 'hf-sandbox-probe-checks.c') (Join-Path $sandboxFolder 'hf-sandbox-probe.c') -o $sandboxProbe
if($LASTEXITCODE -or -not(Test-Path -LiteralPath $sandboxProbe)){throw 'Building the Linux sandbox probe failed.'}
$sandbox=Join-Path $linuxTarget 'hf-sandbox'
& $zig cc -target x86_64-linux-musl -static -O2 -Wall -Werror -s $sandboxCommon `
    (Join-Path $sandboxFolder 'hf-sandbox.c') (Join-Path $sandboxFolder 'hf-sandbox-paths.c') `
    (Join-Path $sandboxFolder 'hf-sandbox-domain.c') (Join-Path $sandboxFolder 'hf-sandbox-view.c') `
    (Join-Path $sandboxFolder 'hf-sandbox-guard.c') (Join-Path $sandboxFolder 'hf-sandbox-selftest.c') -o $sandbox
if($LASTEXITCODE -or -not(Test-Path -LiteralPath $sandbox)){throw 'Building the Linux sandbox failed.'}
# Sync Inventory's 443 relay: one static program built the same way, installed root-owned beside capture-helper.sh by
# allow-capture.sh and executed only from its root-owned folder (/usr/local/lib/hellforge; /opt/hellforge on SteamOS),
# never from the Wine-writable installation.
$captureRelay=Join-Path $linuxTarget 'capture-relay'
& $zig cc -target x86_64-linux-musl -static -O2 -Wall -Werror -s (Join-Path $project 'native/linux-capture/capture-relay.c') -o $captureRelay
if($LASTEXITCODE -or -not(Test-Path -LiteralPath $captureRelay)){throw 'Building the Linux capture relay failed.'}
# "HellForge.exe" at the top of the installation starts app\launcher\HellForge.Launcher.exe (native/launcher-stub).
$stub=Join-Path $staging 'HellForge.exe'
& $zig cc -target x86_64-windows-gnu -O2 -Wall -Werror -Wno-unused-parameter -municode '-Wl,--subsystem,windows' -s (Join-Path $project 'native/launcher-stub/launcher_stub.c') `
    (Join-Path $project 'native/launcher-stub/launcher_stub.rc') -o $stub # the .rc: its icon, HellForge's
if($LASTEXITCODE){throw 'Building the launcher program failed.'}
Get-ChildItem -LiteralPath $staging -File|Where-Object {$_.Extension -in @('.pdb','.lib')}|Remove-Item
# HellForge's own programs and DLLs, signed when a certificate is configured (Sign-Files.ps1; Smart App Control blocks
# unsigned ones). The engine's folders are signed by Build-Engine.ps1 or not at all: engine.json pins their hashes.
& (Join-Path $PSScriptRoot 'Sign-Files.ps1') -Path (@('launcher','cli','steamprobe','capture','bundled-mods','HellForge.exe')|ForEach-Object {Join-Path $staging $_})
$version=([xml](Get-Content -LiteralPath (Join-Path $project 'Directory.Build.props') -Raw)).Project.PropertyGroup.Version
$commit=(git -C $project rev-parse --short HEAD 2>$null)
$dirty=[bool](git -C $project status --porcelain 2>$null)
[ordered]@{builtUtc=[DateTime]::UtcNow.ToString('o');version=$version;commit=$commit;uncommittedChanges=$dirty;engine=$engine.version;enginePackageSha256=$engineHash}|ConvertTo-Json|
    Set-Content -LiteralPath (Join-Path $staging 'app-build.json') -Encoding UTF8

$top=if($InstallRoot){$InstallRoot}else{
    if(Test-Path -LiteralPath $PayloadFolder){Remove-Item -LiteralPath $PayloadFolder -Recurse -Force}
    (New-Item -ItemType Directory $PayloadFolder).FullName
}
$app=Join-Path $top 'app'
# An installation keeps the app this replaces in app-versions (KeptVersions), as HellForge-Setup does; the new CLI does it.
if($InstallRoot -and (Test-Path -LiteralPath $app)){
    $kept=& (Join-Path $staging 'cli/HellForge.Cli.exe') versions-keep --install $InstallRoot --new-app $staging --fresh-mods no
    # app/ holds a kept version's programs while it is played with: replacing it then would lose the installed one's
    if($LASTEXITCODE -and (Test-Path -LiteralPath (Join-Path $InstallRoot 'app-versions/.installed'))){throw ('The installed version could not be put back before the update: '+($kept -join ' '))}
    if($LASTEXITCODE){Write-Warning ('Keeping the installed version failed: '+($kept -join ' '))}else{Write-Output ((($kept -join "`n")|ConvertFrom-Json).message)}
}
if(Test-Path -LiteralPath $app){Remove-Item -LiteralPath $app -Recurse -Force}
Move-Item -LiteralPath $staging -Destination $app
$start=Join-Path $top 'HellForge.exe'
Move-Item -LiteralPath (Join-Path $app 'HellForge.exe') -Destination $start -Force
# The starter's name from before the rename.
$legacyStart=Join-Path $top 'HD2 Beyond The Stars.exe'
if(Test-Path -LiteralPath $legacyStart){Remove-Item -LiteralPath $legacyStart -Force}
$size=(Get-ChildItem -LiteralPath $app -File -Recurse|Measure-Object Length -Sum).Sum
Write-Output ('Published HellForge into {0} ({1:N0} MB). Start {2}' -f $app,($size/1MB),$start)
