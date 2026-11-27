# Pokémon Solo — lance le build depuis PowerShell (utilise Git Bash).
#   .\build.ps1          build incrémental
#   .\build.ps1 -Clean   repart de zéro
param([switch]$Clean)
$bash = Join-Path ${env:ProgramFiles} "Git\bin\bash.exe"
if (-not (Test-Path $bash)) { $bash = "bash" }
$script = Join-Path $PSScriptRoot "scripts/build.sh"
if ($Clean) { & $bash $script --clean } else { & $bash $script }
exit $LASTEXITCODE
