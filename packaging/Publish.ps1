[CmdletBinding()]
param(
    [string]$QtRoot = 'D:\Background\Qt\6.11.1\mingw_64',
    [string]$MinGW = '',
    [ValidateRange(1,64)] [int]$Jobs = 6,
    [switch]$SkipBuild,
    [switch]$StageOnly,
    [string]$Version = '1.0.20'
)
$ErrorActionPreference = 'Stop'
if ($Version -notmatch '^\d+\.\d+\.\d+$') { throw 'Expected major.minor.patch' }
$root = Split-Path -Parent $PSScriptRoot
$vendor = Join-Path $root 'vendor\win64'
$out = Join-Path $root 'build\release'
$publish = Join-Path $root 'build\publish'
if (!$MinGW) { $MinGW = Join-Path $QtRoot '..\..\Tools\mingw1310_64' }
$previousPath = $env:PATH
$env:PATH = "$QtRoot\bin;$MinGW\bin;$env:SystemRoot\System32;$env:SystemRoot"
function Invoke-MeetBuildTool([string]$Tool,[string[]]$Arguments) {
    $ErrorActionPreference = 'Continue'
    & $Tool @Arguments 2>&1 | ForEach-Object { Write-Output "$_" }
    if ($LASTEXITCODE -ne 0) { throw "$Tool failed with status $LASTEXITCODE" }
}
function Assert-MeetX64Stage([string]$Directory) {
    $count = 0
    foreach ($binary in (Get-ChildItem -LiteralPath $Directory -File -Recurse | Where-Object { $_.Extension -in '.dll','.exe' })) {
        $reader = [IO.BinaryReader]::new($binary.OpenRead())
        try {
            if ($reader.ReadUInt16() -ne 0x5A4D) { throw "Invalid Windows executable $($binary.FullName)" }
            $reader.BaseStream.Position = 0x3C
            $reader.BaseStream.Position = $reader.ReadUInt32()
            if ($reader.ReadUInt32() -ne 0x4550 -or $reader.ReadUInt16() -ne 0x8664) {
                throw "Expected an x64 PE file at $($binary.FullName)"
            }
            $count++
        } finally { $reader.Dispose() }
    }
    Write-Output "Checked $count x64 binaries under $Directory"
}
$null = New-Item -Type Directory -Force -Path $out,$publish
Push-Location $out
try {
    if (!$SkipBuild) {
        Invoke-MeetBuildTool 'qmake.exe' @('-r','-o','Makefile',"$root\QtMeet.pro",'CONFIG+=release','CONFIG+=qtmeet_publish')
        Invoke-MeetBuildTool 'mingw32-make.exe' @('-s',"-j$Jobs")
    }
    $pg = "$out\postgresql-17.11.exe"
    $expected = 'F104C552D8495A6F20738C2A03F643164BC64B9985363329E314DEC24559F0B7'
    $output = [IO.File]::Create($pg)
    try {
        foreach ($part in (Get-ChildItem "$vendor\pgsql\postgresql.0*" | Sort-Object Name)) {
            $inputFile = $part.OpenRead()
            try { $inputFile.CopyTo($output) } finally { $inputFile.Dispose() }
        }
    } finally { $output.Dispose() }
    if ((Get-FileHash $pg).Hash -ne $expected) { throw 'PostgreSQL installer checksum mismatch' }
    $archive = Join-Path $out ("previous-" + [guid]::NewGuid().ToString('N'))
    $roles = @('Server','StreamingServer','Client')
    foreach ($role in $roles) {
        $module = if ($role -eq 'StreamingServer') { 'streamer' } else { $role }
        $name = "QtMeet$role"
        $stage = "$out\stage\$role"
        # Never distribute stale libraries or extra files from a previous deployment.
        if (Test-Path -LiteralPath $stage) {
            $existing = Get-Item -LiteralPath $stage
            if ($existing.FullName -ne $stage -or $existing.LinkType -or
                !(Test-Path -LiteralPath "$stage\qtmeet-$($role.ToLowerInvariant()).installed")) {
                throw "Unrecognized stage at $stage. Choose a clean build directory."
            }
            $null = New-Item -ItemType Directory -Force -Path $archive
            Move-Item -LiteralPath $stage -Destination "$archive\$role"
        }
        $null = New-Item -Type Directory -Force -Path $stage
        Set-Content -Encoding Ascii -LiteralPath "$stage\qtmeet-$($role.ToLowerInvariant()).installed" -Value $Version
        $exe = "$stage\$name.exe"
        Copy-Item -LiteralPath "$out\bin\$name.exe" -Destination $exe
        if (!(Select-String -Path "$out\$module\Makefile" -SimpleMatch 'QM_FORCE_PRODUCTION' -Quiet)) {
            throw "Build $name with CONFIG+=qtmeet_publish before packaging"
        }
        $qmlRoot = if ($role -eq 'StreamingServer') { "$root\streamer\qml" } else { "$root\client\qml" }
        Invoke-MeetBuildTool 'windeployqt.exe' @('--release','--no-translations','--compiler-runtime','--qmldir',$qmlRoot,$exe)
        $tls = "$QtRoot\plugins\tls\qopensslbackend.dll"
        if (Test-Path -LiteralPath $tls) {
            $null = New-Item -ItemType Directory -Force -Path "$stage\tls"
            Copy-Item -LiteralPath $tls -Destination "$stage\tls" -Force
        }
        Copy-Item -Path "$vendor\ffmpeg\bin\*.dll","$vendor\rtc\bin\*.dll" -Destination $stage
        Copy-Item -LiteralPath "$vendor\runtime\licenses" -Destination $stage -Recurse -Force
        Copy-Item -LiteralPath "$root\client\emoji\LICENSE.txt" -Destination "$stage\licenses\Noto-Emoji.txt"
        if ($role -eq 'Server') {
            Copy-Item -LiteralPath "$vendor\runtime\libpq.dll","$vendor\runtime\libintl-9.dll","$vendor\runtime\libiconv-2.dll","$vendor\rtc\bin\openssl.exe","$PSScriptRoot\qtmeet.cnf" -Destination $stage
            if (!(Test-Path "$stage\sqldrivers\qsqlpsql.dll")) { throw 'Missing QPSQL driver' }
        } elseif ($role -eq 'Client') {
            Copy-Item -LiteralPath "$vendor\runtime\pdfium.dll" -Destination $stage
        }
        Set-Content -Encoding Ascii -LiteralPath "$stage\qt.conf" -Value "[Paths]`nPrefix=.`nPlugins=.`nQmlImports=qml"
        if (Get-ChildItem $stage -Recurse -File -Include '*.key','*.db','*.sqlite','*Tests.exe') {
            throw 'Stage contains a private key, database or test executable'
        }
        Assert-MeetX64Stage $stage
    }
    if (!$StageOnly) {
        $installers = foreach ($role in $roles) {
            $options = @('/Q',"/DVersion=$Version","/O$publish")
            if ($role -eq 'Server') { $options += '/DServerBuild=1' }
            if ($role -eq 'StreamingServer') { $options += '/DStreamingBuild=1' }
            Invoke-MeetBuildTool "$vendor\inno\ISCC.exe" ($options + "$PSScriptRoot\QtMeet.iss") | Out-Host
            Get-Item -LiteralPath "$publish\QtMeet$role-Setup-$Version.exe"
        }
        $installers |
            Sort-Object Name | Get-FileHash -Algorithm SHA256 |
            ForEach-Object { "$($_.Hash.ToLowerInvariant())  $([IO.Path]::GetFileName($_.Path))" } |
            Set-Content -Encoding Ascii -LiteralPath "$publish\SHA256SUMS.txt"
    }
} finally {
    Pop-Location
    $env:PATH = $previousPath
}
