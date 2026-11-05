# Installed-game verification

Requires Python 3.9+, PowerShell and an existing game installation with BML+.
The runner uses that installation's `Bin/Player.exe`, BML and resources. It
temporarily installs the selected observer and physics DLL, freezes their bytes,
and restores changed files by hash on success or failure. The window is visible
and rendering is unlocked.

Build the mod and fetch the pinned public input set:

```powershell
cmake --build build --config Release --target BallanceTAS
python tools/physics-verification/fetch_inputs.py
```

Set `BALLANCE_GAME_DIR` to the authorized existing installation and
`PHYSICS_RT_DLL` to the source-built candidate. Run the full input set:

```powershell
$records = @(Get-ChildItem build/verification/inputs -Filter *.tas -File |
    Sort-Object Name | Select-Object -ExpandProperty FullName)
& tools/physics-verification/run_installed.ps1 `
    -GameDir $env:BALLANCE_GAME_DIR `
    -ObserverModule build/src/Release/BallanceTAS.bmodp `
    -CandidateDll $env:PHYSICS_RT_DLL `
    -RecordPaths $records `
    -ArtifactDir build/verification/replay `
    -ContinueOnFailure
```

Use an empty artifact directory. Each recording must finish twice with the
original physics DLL and reproduce exactly before a candidate can qualify.
Comparisons require frame-zero capture, contiguous frames, complete input and
binary32 physics values, matching game events and a real `level_finish`.
Unfinished original runs are reported separately and do not qualify a candidate.

`-ReferenceOnly` omits the candidate run. `-WarmupRuns` replays in the same
process before measurement; `-InheritPhysicsBaseline` enables
`TAS.PreserveLevelHistory` for that run. These options select a different initial
state and cannot turn an unfinished original recording into a qualified result.

`-WarmupRecord <path>` selects a different recording for the pre-runs, with its
level derived from its filename. Supply it in `-RecordInventoryPaths` when using
an explicit inventory. Results include the warmup finish frames (`-1` for a
non-finish), so a completed prior run can be distinguished from a failed one.

A `STOP` file in the artifact directory requests termination and restoration.
After an interrupted shell, close its Player before resuming restoration:

```powershell
& tools/physics-verification/run_installed.ps1 `
    -GameDir $env:BALLANCE_GAME_DIR `
    -ArtifactDir build/verification/replay -RestoreOnly
```

The debris probe checks the three loaded explosion graphs, repeated reversible
link changes, preservation of another mod's edits, and ordinary physicalized
fragments. It shares the same deployment and restoration flow:

```powershell
cmake --build build --config Release --target ExplosionPolicyProbe
& tools/physics-verification/run_installed.ps1 `
    -GameDir $env:BALLANCE_GAME_DIR `
    -ObserverModule build/src/Release/BallanceTAS.bmodp `
    -ExplosionProbe build/tests/Release/ExplosionPolicyProbe.bmodp `
    -ArtifactDir build/verification/debris
```

`python tests/test_physics_verification.py` tests the comparer without launching
the game. Keep inputs, backups, logs, traces and generated reports under the
ignored build directory; they are not repository content.
