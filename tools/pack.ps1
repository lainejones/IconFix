# pack.ps1 - pack out/release into out/release/IconFix.lha with the test system's
# own LhA (Copperline, A1200 / KS 3.2.3), then unpack it again and check that the
# program runs and the icons load.  Run after build.sh and tools/mkpkg.py:
#   pwsh -File tools\pack.ps1
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$rel = Join-Path $root 'out\release'
$test = 'C:\Tools\Copperline\test'
$stage = Join-Path $env:TEMP 'iconfix-pack'
Remove-Item -Recurse -Force $stage -ErrorAction SilentlyContinue
New-Item -ItemType Directory $stage | Out-Null
Copy-Item -Recurse (Join-Path $rel 'IconFix') $stage
Copy-Item (Join-Path $rel 'IconFix.info') $stage
Set-Content (Join-Path $stage 'go') @"
CD Test:
lha -r a Test:IconFix.lha IconFix IconFix.info >Test:pack.txt
MakeDir Test:x
CD Test:x
lha x Test:IconFix.lha >Test:unpack.txt
Test:x/IconFix/IconFix Test:x ALL DRYRUN >Test:chk.txt
"@ -NoNewline
Push-Location $stage
try {
    pwsh -File C:\projects\tools\copperline\cltest.ps1 -Files IconFix,IconFix.info,go `
        -Run 'Run >NIL: Execute Test:go' '--' --screenshot-after 40 (Join-Path $stage 'done.png') | Out-Null
} finally { Pop-Location }
$chk = Get-Content (Join-Path $test 'chk.txt') -ErrorAction SilentlyContinue
$chk
if (-not ($chk -match '0 failed') -or -not (Select-String -Path (Join-Path $test 'unpack.txt') -Pattern 'all files OK' -Quiet)) {
    throw 'packing or the unpack check failed; see pack.txt / unpack.txt / chk.txt in ' + $test
}
Copy-Item (Join-Path $test 'IconFix.lha') $rel -Force
Get-Item (Join-Path $rel 'IconFix.lha') | Select-Object Name, Length
