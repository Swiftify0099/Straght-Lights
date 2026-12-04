$ErrorActionPreference = 'Stop'
New-Item -ItemType Directory -Force -Path 'tests/build' | Out-Null

$sources = @(
    'shared/protocol/packet_codec.cpp',
    'shared/security/key_derivation.cpp',
    'shared/security/replay_protection.cpp',
    'shared/security/secure_channel.cpp',
    'firmware/gateway/src/storage/gateway_storage.cpp',
    'firmware/gateway/src/diagnostics/gateway_diagnostics.cpp',
    'firmware/gateway/src/wifi/wifi_manager.cpp',
    'firmware/gateway/src/lora/gateway_lora_manager.cpp',
    'firmware/gateway/src/telegram/telegram_ui.cpp',
    'firmware/gateway/src/telegram/telegram_bot.cpp',
    'firmware/pole/src/relay/relay_driver.cpp',
    'firmware/pole/src/feedback/feedback_interface.cpp',
    'firmware/pole/src/lora/pole_command_processor.cpp',
    'tests/native/win_cng_crypto.cpp',
    'tests/protocol/test_protocol.cpp',
    'tests/security/test_lora_security.cpp',
    'tests/native/test_wifi.cpp',
    'tests/native/test_telegram.cpp',
    'tests/integration/test_relay_and_e2e.cpp',
    'tests/native/test_main.cpp'
)

$includes = @(
    '-Ishared',
    '-Iconfig',
    '-Ifirmware/gateway/src',
    '-Ifirmware/pole/src',
    '-Itests/native'
)

Write-Host "Compiling Phase 1 automated test suite..."
& g++ -std=c++14 -Wall -Wextra -Wno-unused-parameter @includes @sources -o tests/build/mscb_phase1_tests.exe
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Write-Host "Running Phase 1 automated test suite..."
& .\tests\build\mscb_phase1_tests.exe
exit $LASTEXITCODE
