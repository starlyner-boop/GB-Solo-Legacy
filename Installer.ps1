# GB Solo Legacy — installeur graphique (Windows et/ou Android).
# Lancer avec Install.cmd (double-clic). Il exécute scripts/install.sh avec
# Git Bash et affiche la progression de la compilation.
Add-Type -AssemblyName System.Windows.Forms
Add-Type -AssemblyName System.Drawing
[System.Windows.Forms.Application]::EnableVisualStyles()
# Lecture de la sortie du build hors du fil de l'interface
Add-Type -TypeDefinition @"
public static class GbSoloLineSink {
    public static void Attach(System.Diagnostics.Process p, System.Collections.Concurrent.ConcurrentQueue<string> q) {
        p.OutputDataReceived += (s, e) => { if (e.Data != null) q.Enqueue(e.Data); };
    }
}
"@

$root = $PSScriptRoot
# Réglages de l'installeur et cache de compilation (hors du dossier du jeu)
$cfgDir = Join-Path $env:LOCALAPPDATA "GBSoloLegacy"
$cfgFile = Join-Path $cfgDir "installer.ini"
$workDir = Join-Path $cfgDir "cache\workspace"
$cfg = @{ dir = (Join-Path ([Environment]::GetFolderPath("MyDocuments")) "GB Solo Legacy"); cache = "1" }
if (Test-Path $cfgFile) {
    foreach ($l in Get-Content $cfgFile -Encoding UTF8) { if ($l -match '^(\w+)=(.*)$') { $cfg[$Matches[1]] = $Matches[2] } }
}
$script:installDir = $cfg.dir
$bash = Join-Path ${env:ProgramFiles} "Git\bin\bash.exe"
if (-not (Test-Path $bash)) { $bash = (Get-Command bash -ErrorAction SilentlyContinue).Source }

# --- fenêtre -----------------------------------------------------------------
$bg = [System.Drawing.Color]::FromArgb(18, 20, 28)
$panel = [System.Drawing.Color]::FromArgb(28, 31, 42)
$fg = [System.Drawing.Color]::FromArgb(230, 233, 240)
$dim = [System.Drawing.Color]::FromArgb(140, 146, 160)
$accent = [System.Drawing.Color]::FromArgb(90, 150, 240)

$form = New-Object System.Windows.Forms.Form
$form.Text = "GB Solo Legacy - Installer"
$form.Size = New-Object System.Drawing.Size(760, 740)
$form.StartPosition = "CenterScreen"
$form.BackColor = $bg
$form.ForeColor = $fg
$form.Font = New-Object System.Drawing.Font("Segoe UI", 10)
$form.FormBorderStyle = "FixedSingle"
$form.MaximizeBox = $false

function Add-Label($text, $x, $y, $w, $h, $size = 10, $color = $fg, $bold = $false) {
    $l = New-Object System.Windows.Forms.Label
    $l.Text = $text
    $l.Location = New-Object System.Drawing.Point($x, $y)
    $l.Size = New-Object System.Drawing.Size($w, $h)
    $l.ForeColor = $color
    $style = if ($bold) { [System.Drawing.FontStyle]::Bold } else { [System.Drawing.FontStyle]::Regular }
    $l.Font = New-Object System.Drawing.Font("Segoe UI", $size, $style)
    $form.Controls.Add($l)
    return $l
}
function Add-Check($text, $x, $y, $w, $checked) {
    $c = New-Object System.Windows.Forms.CheckBox
    $c.Text = $text
    $c.Location = New-Object System.Drawing.Point($x, $y)
    $c.Size = New-Object System.Drawing.Size($w, 26)
    $c.Checked = $checked
    $c.ForeColor = $fg
    $form.Controls.Add($c)
    return $c
}

Add-Label "GB SOLO LEGACY" 24 16 400 34 18 $fg $true | Out-Null
Add-Label "Builds the games from your own ROMs (Roms folder). Nothing is installed system-wide." 26 52 700 22 9.5 $dim | Out-Null

Add-Label "Install folder (the game and your saves go here)" 26 84 500 20 9.5 $fg $true | Out-Null
$dirBox = New-Object System.Windows.Forms.TextBox
$dirBox.Location = New-Object System.Drawing.Point(26, 108)
$dirBox.Size = New-Object System.Drawing.Size(560, 24)
$dirBox.BackColor = $panel
$dirBox.ForeColor = $fg
$dirBox.Text = $cfg.dir
$form.Controls.Add($dirBox)
$browse = New-Object System.Windows.Forms.Button
$browse.Text = "Browse..."
$browse.Location = New-Object System.Drawing.Point(598, 106)
$browse.Size = New-Object System.Drawing.Size(120, 28)
$browse.FlatStyle = "Flat"
$browse.Add_Click({
    $d = New-Object System.Windows.Forms.FolderBrowserDialog
    $d.Description = "Choose where to install GB Solo Legacy"
    if (Test-Path $dirBox.Text) { $d.SelectedPath = $dirBox.Text }
    if ($d.ShowDialog() -eq "OK") {
        $dirBox.Text = if ((Split-Path $d.SelectedPath -Leaf) -eq "GB Solo Legacy") { $d.SelectedPath } else { Join-Path $d.SelectedPath "GB Solo Legacy" }
    }
})
$form.Controls.Add($browse)

$cbWin = Add-Check "Windows  (GBSoloLegacy-v<version>.exe in the install folder)" 26 146 460 $true
$cbAnd = Add-Check "Android  (GBSoloLegacy-v<version>.apk in the install folder, arm64 phones)" 26 174 520 $false
$cbLic = Add-Check "I accept the Android SDK license terms (required for Android)" 50 202 520 $false
$cbLic.Enabled = $false
$lnk = New-Object System.Windows.Forms.LinkLabel
$lnk.Text = "Read the terms"
$lnk.Location = New-Object System.Drawing.Point(572, 206)
$lnk.Size = New-Object System.Drawing.Size(150, 20)
$lnk.LinkColor = $accent
$lnk.Add_LinkClicked({ Start-Process "https://developer.android.com/studio/terms" })
$form.Controls.Add($lnk)
$cbKeep = Add-Check "Keep the build cache to speed up the next update" 26 236 440 ($cfg.cache -eq "1")
$clear = New-Object System.Windows.Forms.LinkLabel
$clear.Text = "Clear cache"
$clear.Location = New-Object System.Drawing.Point(572, 240)
$clear.Size = New-Object System.Drawing.Size(150, 20)
$clear.LinkColor = $accent
$clear.Add_LinkClicked({
    if ($script:proc) { return }
    if (-not (Test-Path $workDir)) {
        [System.Windows.Forms.MessageBox]::Show("The build cache is already empty.", "GB Solo Legacy") | Out-Null
        return
    }
    $r = [System.Windows.Forms.MessageBox]::Show("Delete the build cache?`n$workDir`n`nYour game and saves are not affected; the next build will take 10-20 minutes again.", "GB Solo Legacy", "YesNo", "Question")
    if ($r -eq "Yes") { Remove-Item -LiteralPath $workDir -Recurse -Force -ErrorAction SilentlyContinue }
})
$form.Controls.Add($clear)
Add-Label "Keeps the compiler and the compiled files (about 5 GB) in $workDir. The next version then only recompiles what changed: a few minutes instead of 10-20. Unchecked, they are deleted at the end of the build." 50 262 670 52 8.5 $dim | Out-Null
$cbWin.Enabled = $false # le jeu PC est toujours compilé (base de l'APK)

$info = Add-Label "" 26 318 700 40 9 $dim
$cbAnd.Add_CheckedChanged({
    $cbLic.Enabled = $cbAnd.Checked
    $info.Text = if ($cbAnd.Checked) {
        "Android also downloads a portable JDK, Android SDK/NDK and Gradle (~2 GB, once) and needs Rust for the GBA games. Expect 30-60 minutes the first time."
    } else { "Windows build: 10-20 minutes the first time, up to ~5 GB of disk space." }
})
$info.Text = "Windows build: 10-20 minutes the first time, up to ~5 GB of disk space."

$phase = Add-Label "Ready." 26 362 700 24 11 $fg $true
$step = Add-Label "" 26 388 700 22 9.5 $dim

$bar = New-Object System.Windows.Forms.ProgressBar
$bar.Location = New-Object System.Drawing.Point(26, 416)
$bar.Size = New-Object System.Drawing.Size(692, 18)
$bar.Minimum = 0
$bar.Maximum = 1000
$form.Controls.Add($bar)
$pct = Add-Label "" 26 438 340 20 9 $dim
$clock = Add-Label "" 520 438 198 20 9 $dim
$clock.TextAlign = "TopRight"

$log = New-Object System.Windows.Forms.TextBox
$log.Multiline = $true
$log.ScrollBars = "Vertical"
$log.ReadOnly = $true
$log.Location = New-Object System.Drawing.Point(26, 464)
$log.Size = New-Object System.Drawing.Size(692, 170)
$log.BackColor = $panel
$log.ForeColor = $fg
$log.BorderStyle = "None"
$log.Font = New-Object System.Drawing.Font("Consolas", 9)
$form.Controls.Add($log)

$btn = New-Object System.Windows.Forms.Button
$btn.Text = "Install"
$btn.Location = New-Object System.Drawing.Point(598, 648)
$btn.Size = New-Object System.Drawing.Size(120, 34)
$btn.FlatStyle = "Flat"
$btn.BackColor = $accent
$btn.ForeColor = [System.Drawing.Color]::White
$form.Controls.Add($btn)
$open = New-Object System.Windows.Forms.Button
$open.Text = "Open folder"
$open.Location = New-Object System.Drawing.Point(466, 648)
$open.Size = New-Object System.Drawing.Size(120, 34)
$open.FlatStyle = "Flat"
$open.Visible = $false
$open.Add_Click({ Start-Process $script:installDir })
$form.Controls.Add($open)

# --- progression ---------------------------------------------------------------
# Part de chaque phase dans la barre (Windows seul : 0-100 %).
$script:ranges = @{}
$script:phaseName = ""
$script:proc = $null
$script:queue = [System.Collections.Concurrent.ConcurrentQueue[string]]::new()
$script:start = $null
$script:winSteps = 7
# poids des étapes du build PC (la compilation C et les jeux GBA sont longues)
$script:stepWeight = @(0, 2, 3, 2, 18, 50, 22, 3)

function Set-Progress([double]$f) {
    $r = $script:ranges[$script:phaseName]
    if (-not $r) { return }
    $v = $r[0] + ($r[1] - $r[0]) * [Math]::Min(1.0, [Math]::Max(0.0, $f))
    $bar.Value = [int]([Math]::Min(1000, $v * 10))
    $pct.Text = "{0:0}%" -f $v
}
function Step-Fraction([int]$n, [double]$inner) {
    $done = 0; $total = 0
    for ($i = 1; $i -le $script:winSteps; $i++) { $total += $script:stepWeight[$i]; if ($i -lt $n) { $done += $script:stepWeight[$i] } }
    return ($done + $script:stepWeight[$n] * $inner) / $total
}
$script:curStep = 0

function Handle-Line([string]$line) {
    if ($line -match '^\[\[phase (.+)\]\]') {
        $script:phaseName = $Matches[1]
        $phase.Text = switch ($script:phaseName) {
            "windows" { "Building the Windows version" }
            "android-setup" { "Preparing the Android tools" }
            "android" { "Building the Android APK" }
        }
        Set-Progress 0
        return
    }
    if ($line -match '^\[\[done\]\]') { Set-Progress 1; return }
    $log.AppendText($line + "`r`n")
    if ($script:phaseName -eq "windows" -and $line -match '^\[(\d)/(\d)\] (.*)') {
        $script:curStep = [int]$Matches[1]
        $step.Text = "Step $($Matches[1]) of $($Matches[2]): $($Matches[3])"
        Set-Progress (Step-Fraction $script:curStep 0)
    } elseif ($script:phaseName -eq "windows" -and $line -match 'progression : +(\d+)%') {
        Set-Progress (Step-Fraction $script:curStep ([int]$Matches[1] / 100.0))
    } elseif ($script:phaseName -eq "windows" -and $script:curStep -eq 4 -and $line -match '^\s+(\w+)\s+\.\.\.') {
        $step.Text = "Step 4 of 7: translating $($Matches[1]) to C"
    } elseif ($script:phaseName -eq "windows" -and $script:curStep -eq 6 -and $line -match '^\s+(\w+)\s+\.\.\.') {
        $step.Text = "Step 6 of 7: translating $($Matches[1]) (GBA)"
    } elseif ($script:phaseName -like "android*" -and $line -match '^\[A\d\] (.*)') {
        $step.Text = $Matches[1]
    } elseif ($script:phaseName -eq "android" -and $line -match 'traduction ARM64 de (\w+)') {
        $step.Text = "Translating $($Matches[1]) for ARM64"; Set-Progress 0.3
    } elseif ($script:phaseName -eq "android" -and $line -match '^Shaders RetroArch') {
        Set-Progress 0.5
    } elseif ($script:phaseName -eq "android" -and $line -match '> Task :app:(\w+)') {
        $step.Text = "Gradle: $($Matches[1])"; Set-Progress 0.7
    }
}

$timer = New-Object System.Windows.Forms.Timer
$timer.Interval = 150
$timer.Add_Tick({
    $line = $null
    $n = 0
    while ($n -lt 200 -and $script:queue.TryDequeue([ref]$line)) { Handle-Line $line; $n++ }
    if ($script:start) {
        $e = (Get-Date) - $script:start
        $clock.Text = "Elapsed {0:00}:{1:00}" -f [int][Math]::Floor($e.TotalMinutes), $e.Seconds
    }
    if ($script:proc -and $script:proc.HasExited -and $script:queue.IsEmpty) {
        $code = $script:proc.ExitCode
        $script:proc = $null
        $script:start = $null
        $timer.Stop()
        $btn.Enabled = $true
        $btn.Text = "Install"
        if ($code -eq 0) {
            $phase.Text = "Done!"
            $phase.ForeColor = [System.Drawing.Color]::FromArgb(140, 210, 160)
            $bar.Value = 1000
            $pct.Text = "100%"
            $open.Visible = $true
        } else {
            $phase.Text = "The build failed (code $code) - see the log above."
            $phase.ForeColor = [System.Drawing.Color]::FromArgb(242, 120, 110)
        }
    }
})

$btn.Add_Click({
    if ($script:proc) { # annuler
        $r = [System.Windows.Forms.MessageBox]::Show("Stop the build?", "GB Solo Legacy", "YesNo", "Question")
        if ($r -eq "Yes") { & taskkill /T /F /PID $script:proc.Id | Out-Null }
        return
    }
    if (-not $bash -or -not (Test-Path $bash)) {
        [System.Windows.Forms.MessageBox]::Show("Git for Windows is required (https://git-scm.com/download/win).", "GB Solo Legacy") | Out-Null
        return
    }
    $roms = @(Get-ChildItem (Join-Path $root "Roms") -File -ErrorAction SilentlyContinue | Where-Object { $_.Extension -match '^\.(gb|gbc|gba)$' })
    if ($roms.Count -eq 0) {
        [System.Windows.Forms.MessageBox]::Show("Put your ROMs (.gb, .gbc, .gba) in the Roms folder next to Install.cmd first.", "GB Solo Legacy") | Out-Null
        return
    }
    if ($cbAnd.Checked -and -not $cbLic.Checked) {
        [System.Windows.Forms.MessageBox]::Show("Building for Android requires accepting the Android SDK license terms.", "GB Solo Legacy") | Out-Null
        return
    }
    $hasGba = @($roms | Where-Object { $_.Extension -eq '.gba' }).Count -gt 0
    if ($hasGba -and -not (Get-Command cargo -ErrorAction SilentlyContinue) -and -not (Test-Path "$env:USERPROFILE\.cargo\bin\cargo.exe")) {
        $r = [System.Windows.Forms.MessageBox]::Show("Rust (https://rustup.rs) is not installed: the GBA games will be skipped. Continue anyway?", "GB Solo Legacy", "YesNo", "Warning")
        if ($r -ne "Yes") { return }
    }
    $dir = $dirBox.Text.Trim()
    if (-not $dir -or -not [System.IO.Path]::IsPathRooted($dir)) {
        [System.Windows.Forms.MessageBox]::Show("Choose an install folder (full path).", "GB Solo Legacy") | Out-Null
        return
    }
    if ($dir.Contains("'") -or $dir.Contains('"')) {
        [System.Windows.Forms.MessageBox]::Show("The install folder path cannot contain quotes.", "GB Solo Legacy") | Out-Null
        return
    }
    try { New-Item -ItemType Directory -Force -Path (Join-Path $dir "saves") -ErrorAction Stop | Out-Null } catch {
        [System.Windows.Forms.MessageBox]::Show("Cannot create the install folder:`n$dir", "GB Solo Legacy") | Out-Null
        return
    }
    $script:installDir = $dir
    New-Item -ItemType Directory -Force -Path $cfgDir | Out-Null
    Set-Content -Path $cfgFile -Encoding UTF8 -Value @("dir=$dir", "cache=$(if ($cbKeep.Checked) { '1' } else { '0' })")
    # Sauvegardes d'une installation précédente (dist\ du dossier des sources) : copiées, jamais déplacées
    $oldSaves = Join-Path $root "dist\GBSoloLegacy\saves"
    $newSaves = Join-Path $dir "saves"
    if ((Test-Path $oldSaves) -and -not (Get-ChildItem $newSaves -Filter *.sav -ErrorAction SilentlyContinue) -and
        ((Resolve-Path $oldSaves).Path -ne (Resolve-Path $newSaves).Path)) {
        Copy-Item -Path (Join-Path $oldSaves "*") -Destination $newSaves -Recurse -ErrorAction SilentlyContinue
    }
    $unix = { param($p) "'" + ($p -replace '\\', '/') + "'" }
    $opts = @("--windows")
    if ($cbAnd.Checked) { $opts += "--android"; $opts += "--accept-android-licenses" }
    $opts += "--dist"; $opts += (& $unix $dir)
    $script:ranges = if ($cbAnd.Checked) {
        @{ "windows" = @(0, 60); "android-setup" = @(60, 75); "android" = @(75, 100) }
    } else { @{ "windows" = @(0, 100) } }

    $log.Clear()
    $open.Visible = $false
    $phase.ForeColor = $fg
    $bar.Value = 0
    $psi = New-Object System.Diagnostics.ProcessStartInfo
    $psi.FileName = $bash
    if ($cbKeep.Checked) {
        # cache : les sources sont recopiées (fichiers modifiés seulement) dans un
        # espace de compilation fixe, compilé sans nettoyage à la fin
        $stage = & $unix (Join-Path $root "scripts/stage.sh")
        $install = & $unix (Join-Path $workDir "scripts/install.sh")
        $cmd = "echo 'Preparing the build cache...'; bash $stage $(& $unix $root) $(& $unix $workDir) && bash $install $($opts -join ' ') --keep"
    } else {
        $cmd = "bash $(& $unix (Join-Path $root 'scripts/install.sh')) $($opts -join ' ')"
    }
    $psi.Arguments = "-c `"($cmd) < /dev/null 2>&1`""
    $psi.WorkingDirectory = $root
    $psi.UseShellExecute = $false
    $psi.RedirectStandardOutput = $true
    $psi.RedirectStandardInput = $true # sans entrée valide, sha1sum (MSYS) échoue
    $psi.CreateNoWindow = $true
    $psi.StandardOutputEncoding = [System.Text.Encoding]::UTF8
    $p = New-Object System.Diagnostics.Process
    $p.StartInfo = $psi
    [GbSoloLineSink]::Attach($p, $script:queue)
    $p.Start() | Out-Null
    $p.StandardInput.Close()
    $p.BeginOutputReadLine()
    $script:proc = $p
    $script:start = Get-Date
    $script:curStep = 0
    $btn.Text = "Cancel"
    $phase.Text = "Starting..."
    $timer.Start()
})

$form.Add_FormClosing({
    if ($script:proc -and -not $script:proc.HasExited) {
        $r = [System.Windows.Forms.MessageBox]::Show("A build is running. Stop it and quit?", "GB Solo Legacy", "YesNo", "Warning")
        if ($r -ne "Yes") { $_.Cancel = $true; return }
        & taskkill /T /F /PID $script:proc.Id | Out-Null
    }
})

# Test automatisé : GBSOLO_INSTALLER_SHOT=fichier.png (journal fictif, capture, fermeture)
if ($env:GBSOLO_INSTALLER_SHOT) {
    $form.Add_Shown({
        $cbAnd.Checked = $true
        $script:ranges = @{ "windows" = @(0, 60); "android-setup" = @(60, 75); "android" = @(75, 100) }
        foreach ($l in @("[[phase windows]]", "[1/7] Outils de compilation", "   déjà présents", "[4/7] Traduction des jeux en C",
                         "   red      ... ok (52 s)", "[5/7] Compilation du C en programme natif", "   progression : 42%")) { Handle-Line $l }
        $clock.Text = "Elapsed 07:31"
        $form.Refresh()
        $bmp = New-Object System.Drawing.Bitmap $form.Width, $form.Height
        $form.DrawToBitmap($bmp, (New-Object System.Drawing.Rectangle 0, 0, $form.Width, $form.Height))
        $bmp.Save($env:GBSOLO_INSTALLER_SHOT, [System.Drawing.Imaging.ImageFormat]::Png)
        $form.Close()
    })
}
[void]$form.ShowDialog()
