# Run from a Qt MinGW environment after building the Release target.
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$app = (Resolve-Path "$root/build/SerialPro.exe").Path
$work = Join-Path $root 'build/standalone'
$stage = Join-Path $work 'payload'
$output = Join-Path $root 'dist/SerialPro.exe'
New-Item -ItemType Directory -Force $stage, "$root/dist" | Out-Null
Copy-Item -LiteralPath $app -Destination $stage -Force
Push-Location $work
try {
    windeployqt --release --no-translations --no-opengl-sw --no-system-d3d-compiler payload/SerialPro.exe
    if ($LASTEXITCODE) { throw 'Qt deployment failed' }

    $resources = @()
    $entries = @()
    $id = 100
    $files = Get-ChildItem -LiteralPath $stage -File -Recurse | Sort-Object FullName
    foreach ($file in $files) {
        $name = $file.FullName.Substring($stage.Length + 1).Replace('\','/')
        if ($name -ne 'SerialPro.exe' -and $file.Extension -ne '.dll') { continue }
        $resources += ('{0} RCDATA "payload/{1}"' -f $id, $name)
        $entries += ('{{{0}, L"{1}"}},' -f $id, $name)
        $id++
    }
    Set-Content -Path payload.rc -Value $resources -Encoding ASCII
    Set-Content -Path payload.inc -Value $entries -Encoding ASCII
    windres -i payload.rc -o payload.o
    if ($LASTEXITCODE) { throw 'Resource compilation failed' }
    g++ -std=c++17 -O2 -s -static -mwindows -I. "$PSScriptRoot/launcher.cpp" payload.o -lole32 -o $output
    if ($LASTEXITCODE) { throw 'Launcher build failed' }
    Get-Item -LiteralPath $output | Select-Object FullName,Length
} finally {
    Pop-Location
}
