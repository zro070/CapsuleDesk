param([switch]$Test)
$ErrorActionPreference = 'Stop'
Push-Location $PSScriptRoot
try {
    New-Item -ItemType Directory -Path build -Force | Out-Null
    windres -I src src/app.rc -O coff -o build/app.o
    if ($LASTEXITCODE) { throw 'windres failed' }
    $options = @('-mwindows','-municode','-o','build/CapsuleDesk-1.2.exe')
    $defines = @()
    if ($Test) { $options = @('-o','build/tests.exe'); $defines = @('-DCAPSULE_TEST') }
    g++ -pipe -c -std=c++17 -Os -ffunction-sections -fdata-sections -Wall -Wextra -Wno-missing-field-initializers -DUNICODE -D_UNICODE -DNOMINMAX -D_WIN32_WINNT=0x0A00 @defines src/main.cpp -o build/main.o
    if ($LASTEXITCODE) { throw 'compile failed' }
    $libs = @('-lgdiplus','-lcomctl32','-lole32','-lshell32','-lshlwapi','-luuid','-lgdi32','-luser32')
    if ($env:CAPSULE_DIRECT_LD -eq '1') {
        # w64devkit fallback for environments without a working compiler temp directory.
        $gcc = Split-Path (g++ '-print-file-name=crtbegin.o')
        $lib = Split-Path (g++ '-print-file-name=crt2.o')
        $crt = if ($Test) { 'crt2.o' } else { 'crt2u.o' }
        $sub = if ($Test) { 'console' } else { 'windows' }
        ld -m i386pep --subsystem $sub -Bstatic -s -o $options[-1] "$lib/$crt" "$gcc/crtbegin.o" "-L$gcc" "-L$lib" --gc-sections build/main.o build/app.o @libs '-lstdc++' -lmingw32 -lgcc -lmingwex -lmsvcrt -lkernel32 -lpthread -lgdi32 -lcomdlg32 -ladvapi32 -lshell32 -luser32 -lkernel32 -lmingw32 -lgcc -lmingwex -lmsvcrt -lkernel32 "$gcc/crtend.o"
    } else {
        g++ -static -s '-Wl,--gc-sections' @options build/main.o build/app.o @libs
    }
    if ($LASTEXITCODE) { throw 'g++ failed' }
    if ($Test) {
        & .\build\tests.exe
        if ($LASTEXITCODE) { throw 'Tests failed' }
    } else { Get-Item build/CapsuleDesk-1.2.exe | Select-Object FullName, Length }
} finally { Pop-Location }
