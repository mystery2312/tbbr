# build_bletest.ps1 : firmware d'essai BLE (démo demo_ble du SDK AC79) pour la pédale, avec secours HOME en tête.
# Lit apps/demo/demo_ble/board/wl82/Makefile du SDK (options, définitions, chemins, sources, liens) et compile avec la
# chaîne JieLi locale. Sortie : out\sdk.elf, out\app.bin (text + data + ram0_data + cache_ram_data, comme download.bat).
param([string]$Sdk, [string]$Tool, [string]$Pool1 = '0x28000', [string]$Pool2 = '0x18000', [switch]$Debug)   # -Debug : journal du SDK (+52 Ko)
$ErrorActionPreference = 'Stop'
$w = Split-Path -Parent $MyInvocation.MyCommand.Path
# par défaut : variables TBBR_AC79_SDK / JL_PI32, sinon les outils locaux (tools_ext, non versionnés) trouvés en remontant
if (-not $Sdk) { $Sdk = $env:TBBR_AC79_SDK }
if (-not $Tool -and $env:JL_PI32) { $Tool = Join-Path $env:JL_PI32 'bin' }
if (-not $Sdk -or -not $Tool) {
    $d = $w; while ($d -and -not (Test-Path (Join-Path $d 'tools_ext'))) { $d = Split-Path -Parent $d }
    if (-not $d) { throw "SDK AC79 / chaîne JieLi introuvables : -Sdk et -Tool (ou TBBR_AC79_SDK / JL_PI32)" }
    if (-not $Sdk) { $Sdk = Join-Path $d 'tools_ext\ac79_sdk_full' }
    if (-not $Tool) { $Tool = Join-Path $d 'tools_ext\jl_toolchain\extracted\C$\JL\pi32\bin' }
}
$mk = Join-Path $Sdk 'apps\demo\demo_ble\board\wl82'
$text = Get-Content (Join-Path $mk 'Makefile') -Raw -Encoding UTF8
# SDK V1.1.0 : bibliothèque C de la chaîne JieLi (C:/JL/pi32/pi32v2-include, pi32v2-lib/r3) -> chemins de la chaîne locale
$jl = (Split-Path -Parent $Tool) -replace '\\', '/'
$text = $text.Replace('$(SYS_INC_DIR)', "$jl/pi32v2-include").Replace('$(SYS_LIB_DIR)', "$jl/pi32v2-lib/r3")
function Has($name) { return [regex]::IsMatch($text, "(?m)^$name :=") }
function Block($name) {
    $m = [regex]::Match($text, "(?ms)^$name :=\s*\\?\r?\n(.*?)\r?\n\r?\n")
    if (-not $m.Success) { throw "bloc $name introuvable" }
    ($m.Groups[1].Value -split "\r?\n") | ForEach-Object { $_.Trim().TrimEnd('\').Trim() } | Where-Object { $_ -and -not $_.StartsWith('#') }
}
$cflags = Block 'CFLAGS' | ForEach-Object { $_ -split '\s+' } | Where-Object { $_ }
$defs = Block 'DEFINES'
if ($Debug) { $defs = @($defs) + '-DTBBR_FW7_DEBUG' }
$incs = Block 'INCLUDES' | ForEach-Object { $p = $_.Substring(2); if ($p -match '^[A-Za-z]:') { '-I' + $p } else { '-I' + (Join-Path $mk $p) } }
$csrc = Block 'c_SRC_FILES' | ForEach-Object { Join-Path $mk $_ }
$ssrc = Block 'S_SRC_FILES' | ForEach-Object { Join-Path $mk $_ }
$lflags = Block 'LFLAGS' | ForEach-Object { $_ -split '\s+' } | Where-Object { $_ }      # chemins relatifs au dossier du Makefile (Push-Location)
foreach ($extra in 'LIBPATHS', 'LIBS') { if (Has $extra) { $lflags += Block $extra | ForEach-Object { $_ -split '\s+' } | Where-Object { $_ } } }   # SDK V1.1.0
# fichiers adaptés à la pédale
$incs = @('-I' + (Join-Path $w 'override')) + $incs
$csrc = $csrc | ForEach-Object {
    if ($_ -match 'demo_ble\\board\\wl82\\board\.c$') { Join-Path $w 'override\board.c' }
    elseif ($_ -match 'demo_ble\\app_main\.c$') { Join-Path $w 'override\app_main.c' }     # marqueurs d'étape
    elseif ($_ -match 'apps\\common\\system\\init\.c$') { Join-Path $w 'override\init.c' }  # marqueurs + tâche de surveillance
    elseif ($_ -match 'cpu\\wl82\\setup\.c$') { Join-Path $w 'override\setup.c' }           # marqueurs + relais d'exception
    elseif ($_ -match 'demo_ble\\bt_ble\\ble\.c$') { Join-Path $w 'override\ble.c' }        # marqueurs dans l'init Bluetooth
    elseif ($_ -match 'cpu\\wl82\\debug\.c$') { Join-Path $w 'override\cpu_debug.c' }       # exceptions -> écran
    elseif ($_ -match 'apps\\common\\ble\\le_trans_data\.c$') { Join-Path $w 'override\le_trans_data.c' }   # liaison série TBBR (make_le_trans_data.py)
    elseif ($_ -match 'apps\\common\\ble\\multi_demo\\le_multi_trans\.c$') { Join-Path $w 'override\le_multi_trans.c' }   # plusieurs connexions BLE (make_le_multi_trans.py)
    else { $_ }
}
$csrc = @($csrc) + (Join-Path $w 'override\lcdcon.c') + (Join-Path $w 'override\ble_link.c')                                          # console du journal sur l'écran
$cc = Join-Path $Tool 'clang.exe'
$out = Join-Path $w 'out'; New-Item -ItemType Directory -Force $out, "$out\o" | Out-Null
$all = @($cflags) + @($defs) + @($incs)
$all += ('-I' + (Join-Path $Sdk 'apps\common\ble\multi_demo'))   # multi_demo : le_multi_common.h
$wl = Join-Path $Sdk 'cpu\wl82'
Push-Location $mk
try {
    # pré-construction : listes et script de liens (comme la cible pre_build)
    & $cc @all -D__LD__ -E -P (Join-Path $wl 'sdk_used_list.c') -o (Join-Path $wl 'sdk_used_list.used'); if ($LASTEXITCODE) { throw 'sdk_used_list' }
    & $cc @all -D__LD__ -E -P (Join-Path $Sdk 'apps\common\movable\section.c') -o (Join-Path $Sdk 'apps\common\movable\section.txt'); if ($LASTEXITCODE) { throw 'section' }
    & $cc @all -D__LD__ -E -P (Join-Path $wl 'sdk_ld.c') -o (Join-Path $wl 'sdk.ld'); if ($LASTEXITCODE) { throw 'sdk.ld' }
    # secours HOME en tête du code (0x2000120)
    $ld = Get-Content (Join-Path $wl 'sdk.ld') -Raw
    if ($ld -notmatch '\*startup\.S\.o\(\.text\)') { throw 'sdk.ld : *startup.S.o(.text) introuvable' }
    $ld = $ld -replace '\*startup\.S\.o\(\.text\)', 'KEEP(*rescue_S.o(.text.tbbr_rescue)) KEEP(*(.text.tbbr_rescue)) *startup.S.o(.text)'
    $ld = $ld -replace 'ENTRY\(_start\)', 'ENTRY(tbbr_entry)'
    # fw7 : tas arrêté sous le journal de démarrage de TBBR (MM_RB = 0x1C7FC00, conservé au redémarrage à chaud)
    $ld = $ld -replace '(?<![A-Z_])_HEAP_END = [^;]+;', '_HEAP_END = 0x1C7FC00;' -replace 'PROVIDE\(HEAP_END = [^;]+\);', 'PROVIDE(HEAP_END = 0x1C7FC00);'
    if ($ld -notmatch '_HEAP_END = 0x1C7FC00;') { throw 'sdk.ld : HEAP_END' }
    [IO.File]::WriteAllText((Join-Path $wl 'sdk.ld'), $ld)
    $objs = @()
    $i = 0
    foreach ($f in $csrc + $ssrc) {
        $o = Join-Path "$out\o" ('{0:D3}_{1}.o' -f $i++, [IO.Path]::GetFileName($f))
        $ErrorActionPreference = 'Continue'                                                     # avertissements clang sur stderr
        & $cc @all -c $f -o $o 2>&1 | ForEach-Object { "$_" } | Where-Object { $_ -match 'error' } | ForEach-Object { Write-Host "  $f : $_" }
        $rc = $LASTEXITCODE; $ErrorActionPreference = 'Stop'
        if ($rc) { throw "compilation $f" }
        $objs += $o
    }
    # secours : objets ordinaires (pas LTO), pour garder leur section
    & $cc -target pi32v2 -mcpu=r3 -Os -c (Join-Path $w 'rescue.c') -o "$out\o\rescue_c.o"; if ($LASTEXITCODE) { throw 'rescue.c' }
    & $cc -target pi32v2 -mcpu=r3 -c (Join-Path $w 'rescue.S') -o "$out\o\rescue_S.o"; if ($LASTEXITCODE) { throw 'rescue.S' }
    $objs += "$out\o\rescue_c.o", "$out\o\rescue_S.o"
    # fw7 : sources de fw6 (objets ordinaires, pas LTO) compilées pour le système de tâches (-DTBBR_RTOS) ; noms en conflit
    # avec le SDK renommés (wdt_clear, jiffies, cpu1_main). Réserves du moteur : $Pool1 / $Pool2 octets.
    $fw6 = Join-Path (Split-Path -Parent $w) 'fw6'
    # sources de fw6 : mêmes options que fw6 (flottant logiciel). -mcpu=r3 (FPU) essayé le 2026-11-28 : aucun gain sur le
# chemin audio (moteur en virgule fixe Q23), seulement sur le calcul des coefficients.
$cf6 = @('--target=pi32v2', '-mllvm', '-pi32v2-large-program=true', '-O2', '-ffreestanding', '-fno-builtin', '-DTBBR_RTOS',
             "-DTBBR_POOL1_SIZE=$Pool1", "-DTBBR_POOL2_SIZE=$Pool2",
             '-Dwdt_clear=tbbr_wdt_clear', '-Djiffies=tbbr_jiffies', '-Dcpu1_main=tbbr_cpu1_main', "-I$fw6")
    $fpu = @('-Xclang', '-target-feature', '-Xclang', '+fprev1')
    foreach ($m in 'main', 'usb_midi', 'storage', 'engine', 'proto', 'gfx', 'ui', 'core1', 'a2l') {
        & $cc @cf6 -c (Join-Path $fw6 "$m.c") -o "$out\o\fw6_$m.o"; if ($LASTEXITCODE) { throw "fw6 $m.c" }
        $objs += "$out\o\fw6_$m.o"
    }
    foreach ($m in 'nam', 'tuner', 'circuit', 'models', 'amx') {
        & $cc @cf6 @fpu -c (Join-Path $fw6 "$m.c") -o "$out\o\fw6_$m.o"; if ($LASTEXITCODE) { throw "fw6 $m.c" }
        $objs += "$out\o\fw6_$m.o"
    }
    foreach ($m in 'amx_fir', 'nam_asm', 'isa_probe', 'bench') {
        # le sdk.ld range *(.sram) dans .ram0_bss (NOLOAD) : en fw7 le code RAM va dans .volatile_ram_code (copié au démarrage)
    $asm = [IO.File]::ReadAllText((Join-Path $fw6 "$m.S")) -replace '\.section\s+\.sram,', '.section .volatile_ram_code,'
    $tmpS = Join-Path $out "o\fw6_$m.S"; [IO.File]::WriteAllText($tmpS, $asm, (New-Object Text.UTF8Encoding($false)))
    & $cc -target pi32v2 -mcpu=r3 -I $fw6 -c $tmpS -o "$out\o\fw6_${m}_S.o"; if ($LASTEXITCODE) { throw "fw6 $m.S" }
        $objs += "$out\o\fw6_${m}_S.o"
    }
    foreach ($m in 'memmap', 'glue') {
        & $cc @cf6 -c (Join-Path $w "$m.c") -o "$out\o\fw7_$m.o"; if ($LASTEXITCODE) { throw "$m.c" }
        $objs += "$out\o\fw7_$m.o"
    }
    $elf = Join-Path $out 'sdk.elf'
    [IO.File]::WriteAllLines("$out\objs.txt", [string[]]($objs | ForEach-Object { $_ -replace '\\', '/' }))
    $ErrorActionPreference = 'Continue'
    $lnk = & (Join-Path $Tool 'pi32v2-lto-wrapper.exe') -o $elf "@$out\objs.txt" @lflags 2>&1 | ForEach-Object { "$_" }
    $rc = $LASTEXITCODE; $ErrorActionPreference = 'Stop'
    [IO.File]::WriteAllLines("$out\link.log", [string[]]@($lnk | Where-Object { $_ -ne $null }))
    if ($rc) { $lnk | Where-Object { $_ -match 'undefined reference|multiple definition|error' } | Sort-Object -Unique | ForEach-Object { Write-Host "  $_" }; throw 'édition des liens (voir out\link.log)' }
    $oc = Join-Path $Tool 'llvm-objcopy.exe'
    foreach ($sct in 'text', 'data', 'ram0_data', 'cache_ram_data') { & $oc -O binary -j ".$sct" $elf (Join-Path $out "$sct.bin") }
    $bin = [byte[]]@()
    foreach ($sct in 'text', 'data', 'ram0_data', 'cache_ram_data') { $p = Join-Path $out "$sct.bin"; if (Test-Path $p) { $bin += [IO.File]::ReadAllBytes($p) } }
    [IO.File]::WriteAllBytes((Join-Path $out 'app.bin'), $bin)
    "app.bin : $($bin.Length) octets"
} finally { Pop-Location }
