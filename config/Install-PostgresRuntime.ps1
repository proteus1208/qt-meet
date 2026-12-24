# Deploy the PostgreSQL 17 client runtime for the Windows x64 Qt SQL plugin.
# Run with the qmake executable for the Qt kit used to build this server.
[CmdletBinding()]
param(
    [string]$Destination = 'build\check\bin',
    [string]$PostgresRoot = "$env:ProgramFiles\PostgreSQL\17",
    [string]$Qmake = 'qmake.exe'
)
$ErrorActionPreference = 'Stop'
$plugins = & $Qmake -query QT_INSTALL_PLUGINS
if ($LASTEXITCODE -ne 0) { throw 'Could not query the Qt plugin directory.' }
if (!(Test-Path -LiteralPath (Join-Path $Destination 'QtMeetServer.exe'))) {
    throw 'Choose the directory containing QtMeetServer.exe.'
}
$files = [ordered]@{
    'sqldrivers\qsqlpsql.dll' = Join-Path $plugins 'sqldrivers\qsqlpsql.dll'
    'libpq.dll' = Join-Path $PostgresRoot 'bin\libpq.dll'
    'libintl-9.dll' = Join-Path $PostgresRoot 'bin\libintl-9.dll'
    'libiconv-2.dll' = Join-Path $PostgresRoot 'bin\libiconv-2.dll'
    'licenses\PostgreSQL.txt' = Join-Path $PostgresRoot 'server_license.txt'
    'licenses\PostgreSQL-dependencies.txt' = Join-Path $PostgresRoot 'commandlinetools_3rd_party_licenses.txt'
}
foreach ($source in $files.Values) {
    if (!(Test-Path -LiteralPath $source -PathType Leaf)) { throw "Missing runtime file $source" }
}
foreach ($file in $files.GetEnumerator()) {
    $target = Join-Path $Destination $file.Key
    if ((Test-Path -LiteralPath $target) -and
        ((Get-FileHash -LiteralPath $target).Hash -eq (Get-FileHash -LiteralPath $file.Value).Hash)) { continue }
    $null = New-Item -ItemType Directory -Force -Path (Split-Path -Parent $target)
    Copy-Item -LiteralPath $file.Value -Destination $target
}
Write-Output "PostgreSQL client runtime ready in $Destination"
