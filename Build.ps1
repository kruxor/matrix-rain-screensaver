$ErrorActionPreference = 'Stop'
Push-Location -LiteralPath $PSScriptRoot
try {
    & windres.exe MatrixRain.rc -O coff -o MatrixRain.res.o
    if ($LASTEXITCODE -ne 0) { throw 'Resource compilation failed.' }
    & g++.exe MatrixRain.cpp MatrixRain.res.o -o 'Matrix Rain.scr' -std=c++17 -O2 -Wall -Wextra -municode -mwindows -static -static-libgcc -static-libstdc++ -lopengl32 -lgdi32 -luser32 -lcomctl32 -lshell32 -lwinmm
    if ($LASTEXITCODE -ne 0) { throw 'Build failed.' }
    Copy-Item -LiteralPath 'Matrix Rain.scr' -Destination 'Matrix Rain.exe' -Force
    Write-Host 'Built Matrix Rain.scr'
} finally {
    Pop-Location
}
