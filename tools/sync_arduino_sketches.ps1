$ErrorActionPreference = 'Stop'

$root = Split-Path -Parent $PSScriptRoot

function Copy-FlattenFile {
    param(
        [string]$SrcPath,
        [string]$DstDir
    )
    $fileName = Split-Path -Leaf $SrcPath
    $content = Get-Content -Path $SrcPath -Raw -Encoding UTF8

    # Flatten subdirectory include paths (e.g. "config/build_config.h" -> "build_config.h")
    # so Arduino IDE compiles all headers/sources directly inside the sketch folder.
    $prefixes = @(
        'config/', 'protocol/', 'security/',
        'app/', 'wifi/', 'telegram/', 'lora/', 'storage/', 'diagnostics/',
        'relay/', 'feedback/'
    )
    foreach ($p in $prefixes) {
        $content = $content.Replace("#include `"$p", '#include "')
        $content = $content.Replace("__has_include(`"$p", '__has_include("')
    }

    $dstPath = Join-Path $DstDir $fileName
    Set-Content -Path $dstPath -Value $content -Encoding UTF8 -NoNewline
}

function Sync-Sketch {
    param(
        [string]$SketchName,
        [string[]]$SourceDirs,
        [string[]]$ExcludeFiles,
        [string]$InoContent
    )
    $sketchDir = Join-Path $root "arduino\$SketchName"
    New-Item -ItemType Directory -Force -Path $sketchDir | Out-Null

    # Clean old generated .h/.cpp/.ino files in sketch folder (preserve user secrets.h if edited locally)
    Get-ChildItem -Path $sketchDir -File | Where-Object {
        $_.Extension -in @('.h', '.cpp', '.ino') -and $_.Name -notin @('secrets.h', 'hardware_config.h')
    } | Remove-Item -Force

    foreach ($dir in $SourceDirs) {
        $fullDir = Join-Path $root $dir
        if (Test-Path $fullDir) {
            Get-ChildItem -Path $fullDir -Recurse -File | Where-Object {
                $_.Extension -in @('.h', '.cpp') -and $_.Name -notin $ExcludeFiles
            } | ForEach-Object {
                Copy-FlattenFile -SrcPath $_.FullName -DstDir $sketchDir
            }
        }
    }

    # Copy config templates (and local config/secrets.h if present)
    foreach ($cfg in @('secrets.example.h', 'hardware_config.example.h', 'secrets.h', 'hardware_config.h')) {
        $cfgPath = Join-Path $root "config\$cfg"
        if (Test-Path $cfgPath) {
            Copy-FlattenFile -SrcPath $cfgPath -DstDir $sketchDir
        }
    }

    $inoPath = Join-Path $sketchDir "$SketchName.ino"
    Set-Content -Path $inoPath -Value $InoContent -Encoding UTF8 -NoNewline
    Write-Host "Synced Arduino sketch: $inoPath"
}

$gwIno = @'
/**
 * MSCB Smart Pole Phase 1 — Main Gateway (ESP32-S3-WROOM N16R8)
 *
 * Arduino IDE Board Settings:
 *   Board           : ESP32S3 Dev Module
 *   Flash Size      : 16MB (128Mb)
 *   PSRAM           : OPI PSRAM
 *   Partition Scheme: 16M Flash (3MB APP/9.9MB FATFS)
 *   Flash Mode      : QIO 80MHz
 *   Upload Speed    : 921600
 *
 * Before uploading, copy `secrets.example.h` -> `secrets.h` in this sketch
 * folder (or in `config/secrets.h` and re-run `tools/sync_arduino_sketches.ps1`).
 */

#include "gateway_app.h"

void setup() {
    mscb::gateway::appSetup();
}

void loop() {
    mscb::gateway::appLoop();
}
'@

$poleIno = @'
/**
 * MSCB Smart Pole Phase 1 — Field Pole (ESP32-WROOM-32 DevKit)
 *
 * Arduino IDE Board Settings:
 *   Board           : ESP32 Dev Module
 *   Flash Size      : 4MB (32Mb)
 *   PSRAM           : Disabled
 *   Partition Scheme: Default 4MB with spiffs (1.2MB APP/1.5MB SPIFFS)
 *   Upload Speed    : 921600
 *
 * Production safety lock MSCB_RELAYS_LOCKED_DISABLED=1 is enabled by default
 * in `build_config.h`. Before uploading, copy `secrets.example.h` -> `secrets.h`.
 */

#include "pole_app.h"

void setup() {
    mscb::pole::appSetup();
}

void loop() {
    mscb::pole::appLoop();
}
'@

Sync-Sketch -SketchName 'Gateway_ESP32S3' `
            -SourceDirs @('shared', 'firmware\gateway\src') `
            -ExcludeFiles @('main.cpp') `
            -InoContent $gwIno

Sync-Sketch -SketchName 'FieldPole_ESP32' `
            -SourceDirs @('shared', 'firmware\pole\src') `
            -ExcludeFiles @('main.cpp') `
            -InoContent $poleIno
