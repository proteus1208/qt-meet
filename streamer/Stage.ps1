# Copy an existing Windows build for a test on a second PC. Run in the Qt kit environment.
param(
    [string]$Build = "$PSScriptRoot\..\build\check",
    [string]$Destination = "$Build\StreamingServer"
)
$ErrorActionPreference = 'Stop'
$deploy = (Get-Command windeployqt.exe -ErrorAction Stop).Source
$vendor = "$PSScriptRoot\..\vendor\win64"
$source = Get-Item -LiteralPath "$Build\bin\QtMeetStreamingServer.exe"
if (Test-Path -LiteralPath $Destination) {
    throw "Use a new destination folder to avoid mixing different versions of Qt."
}
$folder = New-Item -ItemType Directory -Path $Destination
$exe = Join-Path $folder.FullName $source.Name
Copy-Item -LiteralPath $source.FullName -Destination $exe
& $deploy --release --no-translations --compiler-runtime --qmldir "$PSScriptRoot\qml" $exe
if ($LASTEXITCODE) { throw "Qt deployment failed ($LASTEXITCODE)" }
$plugins = & (Join-Path (Split-Path $deploy) "qmake.exe") -query QT_INSTALL_PLUGINS
if (Test-Path -LiteralPath "$plugins\tls\qopensslbackend.dll") {
    Copy-Item -LiteralPath "$plugins\tls\qopensslbackend.dll" -Destination "$($folder.FullName)\tls" -Force
}
Copy-Item -Path "$vendor\ffmpeg\bin\*.dll","$vendor\rtc\bin\libssl*.dll","$vendor\rtc\bin\libcrypto*.dll" -Destination $folder.FullName
$licenses = New-Item -ItemType Directory -Path "$($folder.FullName)\licenses"
foreach ($item in 'FFmpeg.txt','LGPL-2.1.txt','OpenSSL.txt','protobuf.txt') {
    Copy-Item -LiteralPath "$vendor\runtime\licenses\$item" -Destination $licenses.FullName
}
Write-Output "Streaming server ready at $exe"
