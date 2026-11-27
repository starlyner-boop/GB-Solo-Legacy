# GB Solo Legacy — lance le build depuis PowerShell (utilise Git Bash).
#   .\build.ps1          build incrémental
#   .\build.ps1 -Clean   repart de zéro
#   .\build.ps1 -Keep    garde build/ et toolchain/ (développement)
param([switch]$Clean, [switch]$Keep)
$bash = Join-Path ${env:ProgramFiles} "Git\bin\bash.exe"
if (-not (Test-Path $bash)) { $bash = "bash" }
$script = Join-Path $PSScriptRoot "scripts/build.sh"
$opts = @()
if ($Clean) { $opts += "--clean" }
if ($Keep) { $opts += "--keep" }
& $bash $script @opts
exit $LASTEXITCODE
