param([string]$OutputDirectory='D:\hoan datn\SmartIR_Multi_AC_Review_20261103\host-tests')
$ErrorActionPreference='Stop'
$project=(Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
New-Item -ItemType Directory -Path $OutputDirectory -Force | Out-Null
$program=Join-Path $OutputDirectory 'core_tests.exe'
python -m ziglang c++ -std=c++17 -DUNIT_TEST -I $project -I (Join-Path $project 'src\IRremoteESP8266') -I (Join-Path $PSScriptRoot 'support') (Join-Path $PSScriptRoot 'core_tests.cpp') (Join-Path $project 'learning_wizard.cpp') (Join-Path $project 'command_planner.cpp') (Join-Path $project 'profile_store.cpp') (Join-Path $project 'profile_catalog.cpp') (Join-Path $project 'discovery.cpp') (Join-Path $project 'doorway_counter.cpp') (Join-Path $project 'sr05_counter.cpp') (Join-Path $project 'occupancy_control.cpp') -o $program
if($LASTEXITCODE -ne 0){throw 'Core tests failed to compile'}
& $program
if($LASTEXITCODE -ne 0){throw 'Core tests failed'}
