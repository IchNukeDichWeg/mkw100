# Does build-logs\build_failure.txt say why a step failed? Runs small programs that fail on purpose; builds nothing.
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\mkw100\test-build-errors.ps1
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
. (Join-Path $PSScriptRoot 'stage-files.ps1')
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$work = Join-Path ([IO.Path]::GetTempPath()) ('mkw100-build-errors-' + $PID)
New-Item -ItemType Directory -Path $work | Out-Null
$script:failed = 0
function Check([string]$What, [bool]$Right) {
    Write-Host ($(if ($Right) { 'ok    ' } else { 'WRONG ' }) + $What)
    if (!$Right) { $script:failed++ }
}
function Failure { [IO.File]::ReadAllText((Join-Path $work 'build_failure.txt')) }
try {
    $python = Find-Python
    if (!$python) { throw "This test needs Python. $PythonHelp" }
    $program = Join-Path $work 'step.py'

    # A step that prints to both outputs, with an empty line, and fails.
    [IO.File]::WriteAllText($program, "import sys, os`nprint('first line', flush=True)`nprint('the real reason', file=sys.stderr)`nprint('', file=sys.stderr)`nprint('second line of it in ' + os.path.expanduser('~') + '\\Downloads', file=sys.stderr)`nsys.exit(3)`n")
    $lines = @(Invoke-Kept $python @('-I', $program))
    Check 'the script goes on after error output, and the exit code is the program''s' ($LASTEXITCODE -eq 3)
    Check 'all four lines are passed on' ($lines.Count -eq 4 -and $lines -contains 'the real reason' -and $lines -contains '')
    Save-BuildFailure $work 'step.py failed' (Get-BuildTitle $repo 'Retro Rewind')
    $text = Failure
    Check 'the failure file has message, version and reason' ($text -match 'BUILD_FAILED: step\.py failed' -and $text -match 'MKW100 \d+\.\d+\.\d+.*, with Retro Rewind' -and $text -match 'the real reason')
    Check 'it does not name the user''s folder' ($text -match '%USERPROFILE%' -and $text -notmatch [regex]::Escape($env:USERPROFILE))

    # A step that works leaves nothing behind for a later failure.
    [IO.File]::WriteAllText($program, "import sys`nprint('only a note', file=sys.stderr)`n")
    $lines = @(Invoke-Kept $python @('-I', $program))
    Save-BuildFailure $work 'something else failed' 'MKW100'
    Check 'the lines of a step that worked are not given as the reason' ($LASTEXITCODE -eq 0 -and $lines[0] -eq 'only a note' -and (Failure) -notmatch 'only a note')

    # A program that is not there must stop the build, not count as a success.
    $stopped = $false
    try { Invoke-Kept (Join-Path $work 'nothing.exe') @('x') | Out-Null } catch { $stopped = $true }
    Check 'a missing program stops the script, and the exit code is not 0' ($stopped -and $LASTEXITCODE -ne 0 -and $KeptOutput.Count -gt 0)

    # git, with a patch that cannot fit.
    $git = Get-Command git.exe -ErrorAction SilentlyContinue
    if ($git) {
        [IO.File]::WriteAllText((Join-Path $work 'bad.patch'), "--- a/nothing.txt`n+++ b/nothing.txt`n@@ -1 +1 @@`n-old`n+new`n")
        Invoke-Kept $git.Source @('-C', $repo, 'apply', '--check', (Join-Path $work 'bad.patch')) | Out-Null
        Check 'git''s own reason is kept' ($LASTEXITCODE -ne 0 -and ($KeptOutput -join "`n") -match 'nothing\.txt')
    }

    # The build script's own way of running the long steps, taken from it as it is.
    $syntax = [Management.Automation.Language.Parser]::ParseFile((Join-Path $repo 'Build-MKW100.ps1'), [ref]$null, [ref]$null)
    $tool = $syntax.Find({ param($node) $node -is [Management.Automation.Language.FunctionDefinitionAst] -and $node.Name -eq 'InvokeTool' }, $true)
    . ([scriptblock]::Create($tool.Extent.Text))
    function Record([string]$Text) { }
    $Repo = $repo; $Logs = $work
    [IO.File]::WriteAllText($program, "print('x.cpp:1:1: error: the first mistake')`nfor i in range(200): print('[%d/200] Building y.cpp' % i)`nprint('z' * 5000)`nraise SystemExit(1)`n")
    $message = ''
    try { InvokeTool $python @('-I', $program) '07_compile' 6>$null } catch { $message = $_.Exception.Message }
    Save-BuildFailure $work $message 'MKW100'
    $text = Failure
    Check 'a compiler error far above the end is in the file' ($message -match '07_compile failed with exit 1' -and $text -match 'the first mistake' -and $text -match '\[199/200\]')
    Check 'very long lines are cut' ((@($text -split "`r?`n") | Measure-Object -Property Length -Maximum).Maximum -le 402)
} finally {
    Remove-Item -LiteralPath $work -Recurse -Force
}
if ($script:failed) { Write-Host "$script:failed WRONG"; exit 1 }
Write-Host 'ALL RIGHT'
