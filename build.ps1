# Builds winhttp.dll with MinGW-w64 (MSYS2 UCRT64: https://www.msys2.org, package mingw-w64-ucrt-x86_64-gcc)
$env:PATH = "C:\msys64\ucrt64\bin;$env:PATH"
Push-Location "$PSScriptRoot\src"
try {
    gcc -O2 -Wall -s -shared -static -nodefaultlibs -o ..\winhttp.dll fix.c winhttp.def -lmingw32 -lgcc -lgcc_eh -lmingwex -lucrtbase -lkernel32
    if ($LASTEXITCODE) { throw 'did not build' }
} finally { Pop-Location }
