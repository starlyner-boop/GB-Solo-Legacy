# GB Solo Legacy - lance le build depuis PowerShell (utilise Git Bash).
#   .\build.ps1                       Windows, build incrémental
#   .\build.ps1 -Clean                repart de zéro
#   .\build.ps1 -Keep                 garde build/ et toolchain/ (développement)
#   .\build.ps1 -Target android -AcceptAndroidLicenses   APK Android
#   .\build.ps1 -Target both -AcceptAndroidLicenses      Windows + APK Android
# Installeur graphique avec suivi de la compilation : Install.cmd
param([switch]$Clean, [switch]$Keep, [ValidateSet("windows", "android", "both")][string]$Target = "windows",
      [switch]$AcceptAndroidLicenses)
$bash = Join-Path ${env:ProgramFiles} "Git\bin\bash.exe"
if (-not (Test-Path $bash)) { $bash = "bash" }
$script = Join-Path $PSScriptRoot "scripts/install.sh"
$opts = @("--windows")
if ($Target -ne "windows") { $opts += "--android" }
if ($AcceptAndroidLicenses) { $opts += "--accept-android-licenses" }
if ($Clean) { $opts += "--clean" }
if ($Keep) { $opts += "--keep" }
& $bash $script @opts
exit $LASTEXITCODE
