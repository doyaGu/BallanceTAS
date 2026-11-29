[CmdletBinding()]
param(
    [Parameter(Mandatory)] [string]$GameDir,
    [string]$ObserverModule,
    [string]$CandidateDll,
    [string[]]$RecordPaths,
    [string[]]$RecordInventoryPaths,
    [Parameter(Mandatory)] [string]$ArtifactDir,
    [ValidateRange(10,3600)] [int]$TimeoutSeconds = 300,
    [ValidateRange(0,3)] [int]$WarmupRuns = 0,
    [string]$WarmupRecord,
    [string]$ExplosionProbe,
    [switch]$ReferenceOnly,
    [switch]$InheritPhysicsBaseline,
    [switch]$ContinueOnFailure,
    [switch]$RestoreOnly
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$game = (Resolve-Path -LiteralPath $GameDir).Path.TrimEnd('\')
if (Get-Process -Name Player -ErrorAction SilentlyContinue) { throw 'Close the running Player before verification or restoration.' }
$artifacts = [IO.Path]::GetFullPath($ArtifactDir)
if ($artifacts -ieq $game -or $artifacts.StartsWith($game+'\',[StringComparison]::OrdinalIgnoreCase)) { throw 'Store artifacts outside the game.' }
$journalPath = Join-Path $artifacts 'restore-manifest.json'
$stopPath = Join-Path $artifacts 'STOP'

function Game-Path([string]$Path) {
    $full = [IO.Path]::GetFullPath($Path)
    if (!$full.StartsWith($game+'\',[StringComparison]::OrdinalIgnoreCase)) { throw "Path escaped the installed game: $Path" }
    return $full
}
function Save-Journal {
    $script:journal | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath $journalPath -Encoding utf8
}
function Restore-Game {
    $errors = [Collections.Generic.List[string]]::new()
    foreach ($file in $script:journal.files) {
        try {
            $path = Game-Path $file.path
            if ($file.existed) {
                $backup = [IO.Path]::GetFullPath((Join-Path $artifacts $file.backup))
                if (!$backup.StartsWith($artifacts+'\',[StringComparison]::OrdinalIgnoreCase) -or (Get-FileHash -LiteralPath $backup).Hash -ne $file.sha256) { throw "Invalid backup: $path" }
                if (!(Test-Path -LiteralPath $path) -or (Get-FileHash -LiteralPath $path).Hash -ne $file.sha256) { Copy-Item -LiteralPath $backup -Destination $path -Force }
                if ((Get-FileHash -LiteralPath $path).Hash -ne $file.sha256) { throw "Restore hash differs: $path" }
            } elseif (Test-Path -LiteralPath $path) {
                if (!$file.written_sha256 -or (Get-FileHash -LiteralPath $path).Hash -ne $file.written_sha256) { throw "Preserving unexpectedly changed test file: $path" }
                Remove-Item -LiteralPath $path -Force
            }
        } catch { $errors.Add($_.Exception.Message) }
    }
    $directory = Game-Path $script:journal.project
    if (Test-Path -LiteralPath $directory) {
        if (Get-ChildItem -LiteralPath $directory -Force | Select-Object -First 1) { $errors.Add("Preserved untracked files in test project: $directory") }
        else { Remove-Item -LiteralPath $directory }
    }
    $script:journal.restored = $errors.Count -eq 0
    $script:journal.restore_errors = $errors.ToArray()
    Save-Journal
    if ($errors.Count) { throw ($errors -join '; ') }
    Write-Host 'Installed game restored; original file hashes verified.'
}
if ($RestoreOnly) {
    $script:journal = Get-Content -LiteralPath $journalPath -Raw | ConvertFrom-Json
    if ($script:journal.game -ine $game) { throw 'Journal belongs to another game directory.' }
    Restore-Game
    return
}
if ((Test-Path -LiteralPath $artifacts) -and (Get-ChildItem -LiteralPath $artifacts -Force | Select-Object -First 1)) { throw 'Use an empty artifact directory.' }
$bin = Join-Path $game 'Bin'
$loader = Join-Path $game 'ModLoader'
$blocks = Join-Path $game 'BuildingBlocks'
$tasRoot = Join-Path $loader 'TAS'
$project = Join-Path $tasRoot 'PhysicsParityRun'
$player = (Resolve-Path -LiteralPath (Join-Path $bin 'Player.exe')).Path
$mod = (Resolve-Path -LiteralPath (Join-Path $loader 'Mods\BallanceTAS.bmodp')).Path
$retail = Join-Path $blocks 'physics_RT.dll'
$tasConfig = Join-Path $loader 'Configs\BallanceTAS.cfg'
$playerHash = (Get-FileHash -LiteralPath $player).Hash
$retailHash = (Get-FileHash -LiteralPath $retail).Hash
if ($retailHash -ne 'E72E4AFCFA5C33A7D3D27776137F8C997B3C52D89D8A8A4745F1CA21E45893EC') { throw 'Restore the audited original physics DLL before starting a suite.' }
if (Test-Path -LiteralPath $project) { throw 'Restore the previous verification project first.' }
if ($ExplosionProbe -and ($RecordPaths -or $WarmupRuns -or $WarmupRecord -or $InheritPhysicsBaseline -or $CandidateDll)) { throw 'Run the explosion probe separately from playback.' }
if (!$ExplosionProbe -and !$ReferenceOnly -and !$CandidateDll) { throw 'CandidateDll is required unless ReferenceOnly is selected.' }
if (!$ExplosionProbe -and !$RecordPaths) { $RecordPaths = @(Get-ChildItem -LiteralPath $tasRoot -Filter '*.tas' -File | Select-Object -ExpandProperty FullName) }
$records = @(if (!$ExplosionProbe) { $RecordPaths | ForEach-Object { (Resolve-Path -LiteralPath $_).Path } })
if (!$ExplosionProbe -and !$records.Count) { throw 'No recordings supplied.' }
$inventory = if ($RecordInventoryPaths) { @($RecordInventoryPaths | ForEach-Object { (Resolve-Path -LiteralPath $_).Path }) } else { $records }
if ($WarmupRecord) {
    if (!$WarmupRuns) { throw 'WarmupRecord requires a positive WarmupRuns count.' }
    $WarmupRecord = (Resolve-Path -LiteralPath $WarmupRecord).Path
    if ($inventory -notcontains $WarmupRecord) {
        if ($RecordInventoryPaths) { throw 'The warmup recording is absent from the inventory.' }
        $inventory = @($inventory) + $WarmupRecord
    }
}
foreach ($record in $records) { if ($inventory -notcontains $record) { throw "Recording absent from inventory: $record" } }
if (@($inventory | Group-Object { [IO.Path]::GetFileName($_) } | Where-Object Count -gt 1).Count) { throw 'Duplicate inventory filenames.' }
New-Item -ItemType Directory -Path $artifacts -Force | Out-Null
$observerSource = if ($ObserverModule) { (Resolve-Path -LiteralPath $ObserverModule).Path } else { $mod }
$observerSnapshot = Join-Path $artifacts 'observer.bmodp'
$observerAbi = (Resolve-Path -LiteralPath "$observerSource.abi.json").Path
$observerAbiSnapshot = "$observerSnapshot.abi.json"
Copy-Item -LiteralPath $observerSource -Destination $observerSnapshot
Copy-Item -LiteralPath $observerAbi -Destination $observerAbiSnapshot
$modHash = (Get-FileHash -LiteralPath $observerSnapshot).Hash
if (!$ExplosionProbe -and !$ReferenceOnly -and ![Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes($observerSnapshot)).Contains('PhysicsRT_GetStateApi')) { throw 'The observer lacks the versioned physics state interface.' }
$candidateSnapshot = $null
$candidateHash = $null
if ($CandidateDll) {
    $candidateSnapshot = Join-Path $artifacts 'candidate-physics_RT.dll'
    Copy-Item -LiteralPath (Resolve-Path -LiteralPath $CandidateDll).Path -Destination $candidateSnapshot
    $candidateHash = (Get-FileHash -LiteralPath $candidateSnapshot).Hash
}
$probeSnapshot = $null
if ($ExplosionProbe) {
    $probeSnapshot = Join-Path $artifacts 'ExplosionPolicyProbe.bmodp'
    Copy-Item -LiteralPath (Resolve-Path -LiteralPath $ExplosionProbe).Path -Destination $probeSnapshot
    Copy-Item -LiteralPath (Resolve-Path -LiteralPath "$ExplosionProbe.abi.json").Path -Destination "$probeSnapshot.abi.json"
}
$script:journal = [ordered]@{game=$game;project=$project;restored=$false;restore_errors=@();files=@()}
Save-Journal
function Register-File([string]$Path) {
    $path = Game-Path $Path
    $found = @($script:journal.files | Where-Object path -IEQ $path)
    if ($found.Count) { return $found[0] }
    $exists = Test-Path -LiteralPath $path
    $backup = 'backups\'+$path.Substring($game.Length).TrimStart('\')
    $hash = $null
    if ($exists) {
        $target = Join-Path $artifacts $backup
        New-Item -ItemType Directory -Path (Split-Path -Parent $target) -Force | Out-Null
        Copy-Item -LiteralPath $path -Destination $target
        $hash = (Get-FileHash -LiteralPath $path).Hash
        if ((Get-FileHash -LiteralPath $target).Hash -ne $hash) { throw "Backup differs: $path" }
    }
    $entry = [pscustomobject]@{path=$path;existed=$exists;backup=$backup;sha256=$hash;written_sha256=$null}
    $script:journal.files += $entry
    Save-Journal
    return $entry
}
function Mark-Written([string]$Path) {
    $entry = Register-File $Path
    $entry.written_sha256 = (Get-FileHash -LiteralPath $Path).Hash
    Save-Journal
}
function Copy-Managed([string]$Source,[string]$Destination) {
    $null = Register-File $Destination
    Copy-Item -LiteralPath $Source -Destination $Destination -Force
    Mark-Written $Destination
}
function Set-TasProperty([string]$Text,[string]$Section,[string]$Type,[string]$Key,[string]$Value,[switch]$Create) {
    $match = [regex]::Match($Text,('(?ms)(^'+[regex]::Escape($Section)+'\s*\{)(.*?)(^\})'))
    if (!$match.Success) { throw "Missing config section: $Section" }
    $pattern = '(?m)^([ \t]*'+$Type+' '+[regex]::Escape($Key)+')(?=\s|$)[^\r\n]*'
    if ([regex]::IsMatch($match.Groups[2].Value,$pattern)) {
        $body = [regex]::Replace($match.Groups[2].Value,$pattern,('$1 '+$Value))
    } elseif ($Create) {
        $body = $match.Groups[2].Value+"    $Type $Key $Value`r`n"
    } else { throw "Missing config property: $Section.$Key" }
    return $Text.Substring(0,$match.Index)+$match.Groups[1].Value+$body+$match.Groups[3].Value+$Text.Substring($match.Index+$match.Length)
}
function Lua-String([string]$Value) {
    return '"'+$Value.Replace('\','/').Replace('"','\"').Replace([string][char]13,'\r').Replace([string][char]10,'\n')+'"'
}
function Record-Level([string]$Path) {
    $name = [IO.Path]::GetFileNameWithoutExtension($Path)
    if ($name -notmatch '^(?:SR|HS)_?(\d{1,2})(?=[ _]|$)') { throw "Recording has no level number: $name" }
    $level = [int]$Matches[1]
    if ($level -lt 1 -or $level -gt 13) { throw 'Invalid level.' }
    return $level
}
foreach ($record in $inventory) { $null = Record-Level $record }
function Start-Game([string]$Run) {
    if (Test-Path -LiteralPath $stopPath) { throw 'Verification stopped by STOP file.' }
    if ((Get-FileHash -LiteralPath $player).Hash -ne $playerHash -or (Get-FileHash -LiteralPath $mod).Hash -ne $modHash) { throw 'Installed Player or observer changed.' }
    $arguments = @('--root-path',$game,'--building-block-path',$blocks,'--cmo',(Join-Path $game 'base.cmo'),'--config',(Join-Path $bin 'Player.ini'),'--log',(Join-Path $Run 'Player.log'),'--skip-opening','--always-handle-input','--unlock-framerate','--verbose')
    $quoted = $arguments | ForEach-Object { '"'+([string]$_).Replace('"','\"')+'"' }
    return Start-Process -FilePath $player -WorkingDirectory $bin -ArgumentList $quoted -WindowStyle Normal -PassThru
}
function Wait-Game($Process,[string]$Result = '') {
    $deadline = [DateTime]::UtcNow.AddSeconds($TimeoutSeconds)
    while ([DateTime]::UtcNow -lt $deadline) {
        if (Test-Path -LiteralPath $stopPath) { throw 'Verification stopped by STOP file.' }
        if ($Result -and (Test-Path -LiteralPath $Result)) { return }
        $Process.Refresh()
        if ($Process.HasExited) {
            if (!$Result) { return }
            throw "Player exited before writing its result: $($Process.ExitCode)"
        }
        Start-Sleep -Milliseconds 250
    }
    throw 'Player exceeded the wall-clock timeout.'
}
function Stop-Game($Process,[string]$Run) {
    $Process.Refresh()
    if (!$Process.HasExited) { Stop-Process -Id $Process.Id -Force; $Process.WaitForExit(5000) | Out-Null }
    $log = Join-Path $loader 'ModLoader.log'
    if (Test-Path -LiteralPath $log) { Copy-Item -LiteralPath $log -Destination (Join-Path $Run 'ModLoader.log') }
}
function Save-GeneratedTrace([string]$Path,[string]$Destination) {
    $path = Game-Path ([IO.Path]::GetFullPath((Join-Path $bin $Path)))
    if ([IO.Path]::GetDirectoryName($path) -notin @($tasRoot,$project) -or [IO.Path]::GetFileName($path) -notmatch '^validation_\d+(?:_\d+)?\.txt(?:\.report\.txt)?$') { throw 'Unexpected validation output path.' }
    if (@($existingFiles | ForEach-Object Name) -contains [IO.Path]::GetFileName($path)) { throw 'Validation output overwrote a pre-existing file.' }
    Copy-Item -LiteralPath $path -Destination $Destination
    $script:journal.files += [pscustomobject]@{path=$path;existed=$false;backup=$null;sha256=$null;written_sha256=(Get-FileHash -LiteralPath $path).Hash}
    Save-Journal
    Remove-Item -LiteralPath $path
}
function Run-Record([string]$Record,[int]$Level,[string]$Dll,[string]$Label,[string]$Reference) {
    $run = Join-Path $artifacts $Label
    New-Item -ItemType Directory -Path $run | Out-Null
    Copy-Managed $Dll $retail
    Copy-Managed $databaseSnapshot (Join-Path $game 'Database.tdb')
    $result = Join-Path $run 'result.json'
    $request = 'return {record='+(Lua-String ([IO.Path]::GetFileNameWithoutExtension($mapping[$Record])))+',level='+$Level+',max_ticks=1000000,result='+(Lua-String $result)+',warmup_runs='+$WarmupRuns
    if ($Reference) { $request += ',reference='+(Lua-String $Reference) }
    if ($WarmupRecord) {
        $request += ',warmup_record='+(Lua-String ([IO.Path]::GetFileNameWithoutExtension($mapping[$WarmupRecord])))+',warmup_level='+(Record-Level $WarmupRecord)
    }
    $requestPath = Join-Path $project 'request.lua'
    $null = Register-File $requestPath
    [IO.File]::WriteAllText($requestPath,($request+'}'),[Text.UTF8Encoding]::new($false))
    Mark-Written $requestPath
    $dllHash = (Get-FileHash -LiteralPath $retail).Hash
    $process = Start-Game $run
    Write-Host "Running $Label (Player PID $($process.Id))"
    try { Wait-Game $process $result } finally { Stop-Game $process $run }
    $observed = Get-Content -LiteralPath $result -Raw | ConvertFrom-Json
    $observed | Add-Member -NotePropertyName dll_sha256 -NotePropertyValue $dllHash
    $observed | Add-Member -NotePropertyName record_sha256 -NotePropertyValue (Get-FileHash -LiteralPath $mapping[$Record]).Hash
    $observed | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath $result -Encoding utf8
    if ($observed.dump) { Save-GeneratedTrace $observed.dump (Join-Path $run 'trace.txt') }
    if ($observed.validation_report) { Save-GeneratedTrace $observed.validation_report (Join-Path $run 'validation-report.txt') }
    if ($observed.live_frames -lt 1) { throw "No validation frames captured: $($observed.reason)" }
    Write-Host "$Label finished=$($observed.finished), frames=$($observed.live_frames)"
    return $run
}
function Compare-Runs([string]$Left,[string]$Right,[string]$Report) {
    & python (Join-Path $PSScriptRoot 'compare_runs.py') (Join-Path $Left 'result.json') (Join-Path $Right 'result.json') --output $Report *> ($Report+'.log')
    if ($LASTEXITCODE -ne 0) { throw "Full playback comparison failed: $Report" }
}
$mapping = @{}
$suite = [Collections.Generic.List[object]]::new()
$failed = 0
try {
    foreach ($path in @($retail,$mod,(Join-Path $game 'Database.tdb'),(Join-Path $bin 'Player.ini'),(Join-Path $loader 'ModLoader.log'))) { $null = Register-File $path }
    foreach ($file in Get-ChildItem -LiteralPath (Join-Path $loader 'Configs') -File) { $null = Register-File $file.FullName }
    Copy-Managed $observerSnapshot $mod
    Copy-Managed $observerAbiSnapshot "$mod.abi.json"
    $retailSnapshot = Join-Path $artifacts 'backups\BuildingBlocks\physics_RT.dll'
    $databaseSnapshot = Join-Path $artifacts 'backups\Database.tdb'
    $existingFiles = @(Get-ChildItem -LiteralPath $tasRoot -File)
    $config = Get-Content -LiteralPath $tasConfig -Raw
    $config = Set-TasProperty $config 'TAS' 'B' 'Enable' '1'
    $config = Set-TasProperty $config 'Startup' 'B' 'Enabled' ([string][int](!$ExplosionProbe))
    if ($ExplosionProbe) {
        $probeTarget = Game-Path (Join-Path $loader 'Mods\ExplosionPolicyProbe.bmodp')
        Copy-Managed $probeSnapshot $probeTarget
        Copy-Managed "$probeSnapshot.abi.json" "$probeTarget.abi.json"
        $probeConfig = Join-Path $loader 'Configs\ExplosionPolicyProbe.cfg'
        $null = Register-File $probeConfig
    } else {
        $byHash = @{}
        foreach ($file in $existingFiles | Where-Object Extension -IEQ '.tas' | Sort-Object Name) {
            $hash = (Get-FileHash -LiteralPath $file.FullName).Hash
            if (!$byHash.ContainsKey($hash)) { $byHash[$hash] = $file.FullName }
        }
        foreach ($record in $inventory) {
            $hash = (Get-FileHash -LiteralPath $record).Hash
            if ($byHash.ContainsKey($hash)) { $mapping[$record] = $byHash[$hash]; continue }
            $target = Join-Path $tasRoot ([IO.Path]::GetFileName($record))
            if (Test-Path -LiteralPath $target) { throw "Installed filename has different content: $target" }
            Copy-Managed $record $target
            $mapping[$record] = $target
            $byHash[$hash] = $target
        }
        New-Item -ItemType Directory -Path $project | Out-Null
        foreach ($name in @('main.lua','manifest.lua')) { Copy-Managed (Join-Path $PSScriptRoot ('project\'+$name)) (Join-Path $project $name) }
        foreach ($setting in @(@('Startup','S','Project','PhysicsParityRun'),@('Startup','B','AutoLoad','1'),@('TAS','B','AutoRestart','0'))) { $config = Set-TasProperty $config @setting }
        if ([Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes($mod)).Contains('PreserveLevelHistory')) {
            $config = Set-TasProperty $config 'TAS' 'B' 'PreserveLevelHistory' ([string][int][bool]$InheritPhysicsBaseline) -Create
        } elseif ($InheritPhysicsBaseline) { throw 'The observer lacks PreserveLevelHistory.' }
    }
    [IO.File]::WriteAllText($tasConfig,$config,[Text.UTF8Encoding]::new($false))
    Mark-Written $tasConfig
    $provenance = [ordered]@{
        game=$game; player_sha256=$playerHash; observer_sha256=$modHash
        retail_sha256=$retailHash; candidate_sha256=$candidateHash
        records=$records; installed_record_mapping=$mapping; warmup_runs=$WarmupRuns
        warmup_record=$WarmupRecord
        warmup_record_sha256=$(if ($WarmupRecord) { (Get-FileHash -LiteralPath $WarmupRecord).Hash } else { $null })
        inherit_physics_baseline=[bool]$InheritPhysicsBaseline
        project_sha256=$(if (!$ExplosionProbe) { (Get-FileHash -LiteralPath (Join-Path $project 'main.lua')).Hash } else { $null })
        bml=@(Get-ChildItem -LiteralPath $blocks -Filter 'BML*.dll' -File | ForEach-Object { @{name=$_.Name;sha256=(Get-FileHash -LiteralPath $_.FullName).Hash} })
    }
    $provenance | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $artifacts 'provenance.json') -Encoding utf8
    if ($ExplosionProbe) {
        $priorLog = $env:BALLANCE_EXPLOSION_PROBE_LOG
        try {
            $env:BALLANCE_EXPLOSION_PROBE_LOG = Join-Path $artifacts 'probe.log'
            $process = Start-Game $artifacts
            try { Wait-Game $process } finally { Stop-Game $process $artifacts }
            $log = Get-Content -LiteralPath $env:BALLANCE_EXPLOSION_PROBE_LOG -Raw
            Write-Host $log
            if ($log -notmatch 'RESULT checks=\d+ failures=0') { throw 'Explosion probe failed.' }
        } finally { $env:BALLANCE_EXPLOSION_PROBE_LOG = $priorLog }
    } else {
        foreach ($record in $records) {
            $name = [IO.Path]::GetFileNameWithoutExtension($record)
            $level = Record-Level $record
            $entry = [ordered]@{record=[IO.Path]::GetFileName($record);level=$level;record_sha256=(Get-FileHash -LiteralPath $record).Hash;status='failed';failure_stage=$null;error=$null;finish_frame=$null;trace_frames=$null;candidate=$null}
            $stage = 'retail-a'
            try {
                $reference = Run-Record $record $level $retailSnapshot "$name-retail-a" ''
                $observed = Get-Content -LiteralPath (Join-Path $reference 'result.json') -Raw | ConvertFrom-Json
                $entry.finish_frame = $observed.finish_frame
                $entry.trace_frames = $observed.live_frames
                if (!$observed.ok -or !$observed.finished) { throw "Original recording did not complete: $($observed.reason)" }
                $stage = 'retail-b'
                $repeat = Run-Record $record $level $retailSnapshot "$name-retail-b" (Join-Path $reference 'trace.txt')
                $stage = 'retail-repeat'
                Compare-Runs $reference $repeat (Join-Path $artifacts "$name-retail-repeat.json")
                if (!$ReferenceOnly) {
                    $stage = 'candidate'
                    $candidate = Run-Record $record $level $candidateSnapshot "$name-candidate" (Join-Path $reference 'trace.txt')
                    $observed = Get-Content -LiteralPath (Join-Path $candidate 'result.json') -Raw | ConvertFrom-Json
                    $entry.candidate = @{finished=$observed.finished;frames=$observed.live_frames;identical=$false}
                    $stage = 'parity'
                    Compare-Runs $reference $candidate (Join-Path $artifacts "$name-parity.json")
                    $entry.candidate.identical = $true
                }
                $entry.status = 'passed'
            } catch {
                if (!$ContinueOnFailure -or (Test-Path -LiteralPath $stopPath)) { throw }
                $failed++
                $entry.failure_stage = $stage
                $entry.error = $_.Exception.Message
                Write-Warning "$name failed at ${stage}: $($entry.error)"
            }
            $suite.Add([pscustomobject]$entry)
            [ordered]@{passed_records=$suite.Count-$failed;failed_records=$failed;reference_only=[bool]$ReferenceOnly;records=$suite.ToArray()} | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $artifacts 'summary.json') -Encoding utf8
        }
        if ($failed) { throw "$failed recordings failed; see summary.json." }
    }
} finally {
    foreach ($entry in $script:journal.files | Where-Object { !$_.existed -and !$_.written_sha256 -and (Test-Path -LiteralPath $_.path) }) {
        $entry.written_sha256 = (Get-FileHash -LiteralPath $entry.path).Hash
    }
    Save-Journal
    Restore-Game
}
