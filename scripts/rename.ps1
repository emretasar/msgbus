<#
.SYNOPSIS
    Turns a fresh copy of CppProjectTemplate into a new project.

.DESCRIPTION
    Replaces the placeholder name "my_project" everywhere (CMake project
    name, targets, namespace, include folder, presets, README) and removes
    any old build folder that was copied along.

.EXAMPLE
    # 1. Copy the CppProjectTemplate folder and rename the copy, e.g. Msgbus
    # 2. From inside the copy, run:
    .\scripts\rename.ps1 -Name msgbus

    If PowerShell refuses to run scripts, use:
    powershell -ExecutionPolicy Bypass -File .\scripts\rename.ps1 -Name msgbus
#>
param(
    [Parameter(Mandatory = $true)]
    [string]$Name
)

$ErrorActionPreference = 'Stop'
$placeholder = 'my_project'
$root = Split-Path -Parent $PSScriptRoot

# -cnotmatch is case-sensitive: the name becomes a C++ namespace and CMake target.
if ($Name -cnotmatch '^[a-z][a-z0-9_]*$') {
    Write-Error "Name must be lowercase letters, digits and _, starting with a letter (e.g. msgbus)."
}
if ($Name -eq $placeholder) {
    Write-Error "Pick a name other than '$placeholder'."
}
if (-not (Test-Path (Join-Path $root "include\$placeholder"))) {
    Write-Error "include\$placeholder not found. Has this copy already been renamed?"
}

# 1. Remove build output copied from the template (it remembers the old path).
foreach ($dir in 'build', 'out', '.vs') {
    $path = Join-Path $root $dir
    if (Test-Path $path) {
        Write-Host "Removing $dir\"
        Remove-Item -Recurse -Force $path
    }
}

# 2. Replace the placeholder inside text files.
$extensions = '.txt', '.cmake', '.json', '.h', '.hpp', '.cpp', '.md'
$title = (Get-Culture).TextInfo.ToTitleCase($Name.Replace('_', ' '))
Get-ChildItem -Path $root -Recurse -File |
    Where-Object { $extensions -contains $_.Extension -and $_.FullName -notmatch '\\\.git\\' } |
    ForEach-Object {
        $text = [IO.File]::ReadAllText($_.FullName)
        $new = $text.Replace($placeholder, $Name).Replace('My Project', $title)
        if ($new -ne $text) {
            [IO.File]::WriteAllText($_.FullName, $new)  # UTF-8 without BOM
            Write-Host "Updated $($_.FullName.Substring($root.Length + 1))"
        }
    }

# 3. Rename the include folder.
Rename-Item -Path (Join-Path $root "include\$placeholder") -NewName $Name
Write-Host "Renamed include\$placeholder -> include\$Name"

Write-Host ""
Write-Host "Done. Next steps:"
Write-Host "  cmake --preset mingw-debug"
Write-Host "  cmake --build --preset mingw-debug"
Write-Host "  ctest --preset mingw-debug"
