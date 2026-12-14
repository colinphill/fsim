# SPDX-License-Identifier: Apache-2.0
# Peak working set and peak commit of two compiles on Windows (owner 12-14,
# Q-WIN-MEM): the HIR tables are reserved from the token count, and capacity
# never written to is not in the working set but is committed on a platform
# without overcommit. Reports only; never fails the job on its numbers.
#   uvvm_util compile: UVVM 2026.10.27 (pinned commit), the library the Linux
#                      measurements use.
#   UVM 1.2 library build: fsim_standard_library_builder --uvm-release uvm-1.2.
param(
    [Parameter(Mandatory = $true)][string]$BuildDir,
    [Parameter(Mandatory = $true)][string]$LogPath
)
$ErrorActionPreference = 'Stop'

$uvvmCommit = '3823d3a45a1489b88dc0e16c790cf37c3de2efd1' # tag 2026.10.27
$root = Join-Path $env:RUNNER_TEMP 'fsim-memory'
New-Item -ItemType Directory -Force -Path $root | Out-Null

function Measure-Peak {
    param([string]$Label, [string]$File, [string[]]$Arguments, [string]$WorkDir)
    New-Item -ItemType Directory -Force -Path $WorkDir | Out-Null
    $process = Start-Process -FilePath $File -ArgumentList $Arguments `
        -WorkingDirectory $WorkDir -PassThru -NoNewWindow `
        -RedirectStandardOutput (Join-Path $WorkDir 'stdout.txt') `
        -RedirectStandardError (Join-Path $WorkDir 'stderr.txt')
    # Holding the handle keeps ExitCode/ExitTime readable after exit
    # (Start-Process -PassThru otherwise loses them on some PowerShell
    # versions).
    $null = $process.Handle
    $clock = [System.Diagnostics.Stopwatch]::StartNew()
    $workingSet = 0L
    $commit = 0L
    # The peaks only grow: the last sample before exit is the run's peak
    # within the sampling interval.
    # A run that hangs is stopped (the step has no timeout of its own: the
    # job timeouts are the workflow's only ones).
    $deadline = [TimeSpan]::FromMinutes(10)
    while (-not $process.HasExited) {
        if ($clock.Elapsed -gt $deadline) {
            $process.Kill()
            Write-Output "${Label}: stopped after $($deadline.TotalMinutes) minutes"
            break
        }
        try {
            $process.Refresh()
            $workingSet = [Math]::Max($workingSet, $process.PeakWorkingSet64)
            $commit = [Math]::Max($commit, $process.PeakPagedMemorySize64)
        } catch {
        }
        Start-Sleep -Milliseconds 20
    }
    $process.WaitForExit()
    $seconds = $clock.Elapsed.TotalSeconds
    $line = '{0}: exit {1}, peak working set {2:N1} MB, peak commit {3:N1} MB, {4:N2} s (MB = 10^6 bytes)' -f `
        $Label, $process.ExitCode, ($workingSet / 1e6), ($commit / 1e6), $seconds
    Write-Output $line
    Add-Content -Path $LogPath -Value $line
    if ($env:GITHUB_STEP_SUMMARY) {
        Add-Content -Path $env:GITHUB_STEP_SUMMARY -Value "- $line"
    }
    if ($process.ExitCode -ne 0) {
        Get-Content (Join-Path $WorkDir 'stderr.txt') -Tail 20 | Write-Output
    }
}

$uvvm = Join-Path $root 'uvvm'
& git init --quiet $uvvm
# A stalled transfer aborts (under 1 KB/s for 60 s) instead of hanging.
& git -C $uvvm -c http.lowSpeedLimit=1000 -c http.lowSpeedTime=60 `
    fetch --quiet --depth 1 https://github.com/UVVM/UVVM $uvvmCommit
if ($LASTEXITCODE -ne 0) { throw 'cannot fetch UVVM' }
& git -C $uvvm checkout --quiet FETCH_HEAD
if ($LASTEXITCODE -ne 0) { throw 'cannot check out UVVM' }

$script = Join-Path $uvvm 'uvvm_util/script'
$files = Get-Content (Join-Path $script 'compile_order.txt') |
    Where-Object { $_.Trim() -ne '' -and -not $_.StartsWith('#') } |
    ForEach-Object { (Resolve-Path (Join-Path $script $_.Trim())).Path }

$fsim = (Resolve-Path (Join-Path $BuildDir 'fsim.exe')).Path
Measure-Peak 'uvvm_util compile' $fsim `
    (@('compile', '-q', '--standard', '2008',
       '--vhdl-compatibility', 'legacy-unprotected-shared-variable',
       '--library', 'uvvm_util') + $files) `
    (Join-Path $root 'uvvm_util')

$builder = (Resolve-Path (Join-Path $BuildDir 'fsim_standard_library_builder.exe')).Path
$kit = (Resolve-Path 'third_party/uvm-1.2/kit').Path
Measure-Peak 'UVM 1.2 library build' $builder `
    @('--uvm-release', 'uvm-1.2', '--source-root', $kit,
      '--output', (Join-Path $root 'uvm-1.2-out')) `
    (Join-Path $root 'uvm-1.2')
