# Install the Windows x64 PDFium runtime and its notices next to QtMeetClient.
[CmdletBinding()]
param(
    [string]$Destination = (Join-Path $PSScriptRoot '..\build\check\bin')
)

$ErrorActionPreference = 'Stop'
$build = Join-Path $PSScriptRoot '..\build'
$runtime = Join-Path $build 'pdf-runtime'
$library = Join-Path $runtime 'pypdfium2_raw\pdfium.dll'
$licenses = Join-Path $runtime 'pypdfium2-5.16.0.dist-info\licenses'
if (!(Test-Path -LiteralPath $library)) {
    uv.exe pip install --cache-dir (Join-Path $build 'uv-cache') --target $runtime --no-deps 'pypdfium2==5.16.0'
    if ($LASTEXITCODE) { throw 'Failed to obtain PDFium.' }
}
$expected = '8CE04D95762C702E1CA4AD22DC32CB3FBC196DB80D77DFC9B5682059CB127EAA'
if ((Get-FileHash -LiteralPath $library -Algorithm SHA256).Hash -ne $expected) {
    throw 'The library differs from the tested Windows x64 PDFium build.'
}
$notices = Join-Path $Destination 'licenses\pdfium'
New-Item -ItemType Directory -Path $notices -Force | Out-Null
Copy-Item -Path (Join-Path $licenses '*') -Destination $notices -Recurse -Force
Copy-Item -LiteralPath $library -Destination $Destination -Force
