param([string]$OutputDirectory='D:\hoan datn\SmartIR_Multi_AC_Review_20261103\host-tests',[switch]$AllCatalog)
$ErrorActionPreference='Stop'
$project=(Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
$library=Join-Path $project 'src\IRremoteESP8266'
New-Item -ItemType Directory -Path $OutputDirectory -Force | Out-Null
$program=Join-Path $OutputDirectory 'protocol_tests.exe'
$flags=@('-std=c++17','-DUNIT_TEST','-D_IR_ENABLE_DEFAULT_=false','-DSEND_RAW=true',
 '-DSEND_COOLIX=true','-DDECODE_COOLIX=true','-DSEND_COOLIX48=true','-DDECODE_COOLIX48=true',
 '-DSEND_DAIKIN=true','-DDECODE_DAIKIN=true','-DSEND_PANASONIC_AC=true','-DDECODE_PANASONIC_AC=true',
 '-DSEND_DAIKIN152=true','-DDECODE_DAIKIN152=true',
 '-DSEND_GREE=true','-DDECODE_GREE=true','-DSEND_TOSHIBA_AC=true','-DDECODE_TOSHIBA_AC=true',
 '-DSEND_LG=true','-DDECODE_LG=true','-DSEND_NEC=true','-DDECODE_NEC=true','-DSEND_SAMSUNG=true','-DDECODE_SAMSUNG=true',
 '-I',$project,'-I',$library,'-I',(Join-Path $PSScriptRoot 'support'))
$sources=@((Join-Path $PSScriptRoot 'protocol_tests.cpp'),(Join-Path $project 'learning_wizard.cpp'),(Join-Path $project 'profile_catalog.cpp'))
if($AllCatalog) {
  $program=Join-Path $OutputDirectory 'protocol_tests_all.exe'
  $flags=@('-std=c++17','-DUNIT_TEST','-DSMARTIR_TEST_CATALOG','-I',$project,'-I',$library,'-I',(Join-Path $PSScriptRoot 'support'))
  $sources+=@(Get-ChildItem -LiteralPath $library -Filter '*.cpp' -File | ForEach-Object FullName)
} else {
  foreach($file in @('IRsend.cpp','IRrecv.cpp','IRac.cpp','IRutils.cpp','IRtimer.cpp','IRtext.cpp','ir_Coolix.cpp','ir_Daikin.cpp','ir_Panasonic.cpp','ir_Gree.cpp','ir_Kelvinator.cpp','ir_Toshiba.cpp','ir_LG.cpp','ir_NEC.cpp','ir_Samsung.cpp')) {$sources+=Join-Path $library $file}
}
python -m ziglang c++ @flags @sources -o $program
if($LASTEXITCODE -ne 0){throw 'Protocol tests failed to compile'}
& $program
if($LASTEXITCODE -ne 0){throw 'Protocol tests failed'}
