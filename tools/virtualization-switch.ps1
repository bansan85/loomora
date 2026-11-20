<#
.SYNOPSIS
    Switch this PC between VirtualBox mode and Hyper-V / WSL 2 mode.

.DESCRIPTION
    on     : Hyper-V feature enabled, hypervisor started at boot, memory integrity (HVCI) on.
             Needed for WSL 2, Hyper-V and Windows Sandbox. VirtualBox cannot run VMs in this mode.
    off    : Hyper-V feature disabled, hypervisor not started at boot, memory integrity off.
             Needed for VirtualBox. WSL 2 does not start in this mode.
    status : show the current configuration (no change).

    The WSL and Virtual Machine Platform features are never changed.
    Changes take effect after a reboot.
    The script asks for administrator rights itself (UAC prompt).

.PARAMETER Mode
    on, off or status. Default: status.

.PARAMETER Restart
    Reboot right after the change, without asking.

.EXAMPLE
    .\virtualization-switch.ps1 status
    .\virtualization-switch.ps1 off
    .\virtualization-switch.ps1 on -Restart
#>
[CmdletBinding()]
param(
    [Parameter(Position = 0)]
    [ValidateSet('on', 'off', 'status')]
    [string]$Mode = 'status',

    [switch]$Restart,

    # Internal: set when the script relaunched itself elevated, so the window stays open.
    [switch]$Elevated
)

$ErrorActionPreference = 'Stop'

# --- Elevation -------------------------------------------------------------
$identity = [Security.Principal.WindowsIdentity]::GetCurrent()
$isAdmin = (New-Object Security.Principal.WindowsPrincipal $identity).IsInRole(
    [Security.Principal.WindowsBuiltInRole]::Administrator)

if (-not $isAdmin) {
    $childArgs = @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', $PSCommandPath, $Mode, '-Elevated')
    if ($Restart) { $childArgs += '-Restart' }
    Start-Process -FilePath powershell.exe -ArgumentList $childArgs -Verb RunAs | Out-Null
    exit
}

# --- Settings --------------------------------------------------------------
$hyperVFeature = 'Microsoft-Hyper-V-All'
$deviceGuardKey = 'HKLM:\SYSTEM\CurrentControlSet\Control\DeviceGuard'
$hvciKey = "$deviceGuardKey\Scenarios\HypervisorEnforcedCodeIntegrity"

# --- Helpers ---------------------------------------------------------------
function Get-HyperVState {
    (Get-WindowsOptionalFeature -Online -FeatureName $hyperVFeature).State.ToString()
}

function Get-LaunchType {
    $line = bcdedit.exe '/enum' '{current}' | Select-String -Pattern 'hypervisorlaunchtype'
    if ($line) { ($line.Line -split '\s+')[-1] } else { 'not set (Auto by default)' }
}

function Get-HvciValue {
    $value = (Get-ItemProperty -Path $hvciKey -Name Enabled -ErrorAction SilentlyContinue).Enabled
    if ($value -eq 1) { 'on' } else { 'off' }
}

function Assert-NativeOk {
    param([string]$What)
    # 0 = success, 3010 = success, reboot required.
    if ($LASTEXITCODE -notin 0, 3010) {
        throw "$What failed with exit code $LASTEXITCODE."
    }
}

function Show-Status {
    [pscustomobject]@{
        'Hyper-V feature'         = Get-HyperVState
        'hypervisorlaunchtype'    = Get-LaunchType
        'Memory integrity (HVCI)' = Get-HvciValue
        'Hypervisor running now'  = (Get-CimInstance -ClassName Win32_ComputerSystem).HypervisorPresent
    } | Format-List
}

function Set-VirtualizationMode {
    param([bool]$Enable)

    $featureState = Get-HyperVState

    if ($Enable) {
        if ($featureState -ne 'Enabled') {
            Write-Host 'Enabling Hyper-V feature...'
            dism.exe /online /enable-feature /featurename:$hyperVFeature /all /norestart | Out-Null
            Assert-NativeOk 'Enabling Hyper-V'
        }
        Write-Host 'Setting hypervisorlaunchtype to auto...'
        bcdedit.exe '/set' 'hypervisorlaunchtype' 'auto' | Out-Null
        Assert-NativeOk 'bcdedit'

        Write-Host 'Turning memory integrity on...'
        if (-not (Test-Path $hvciKey)) { New-Item -Path $hvciKey -Force | Out-Null }
        Set-ItemProperty -Path $hvciKey -Name Enabled -Value 1 -Type DWord
        Set-ItemProperty -Path $deviceGuardKey -Name EnableVirtualizationBasedSecurity -Value 1 -Type DWord
    }
    else {
        if ($featureState -ne 'Disabled') {
            Write-Host 'Disabling Hyper-V feature...'
            dism.exe /online /disable-feature /featurename:$hyperVFeature /norestart | Out-Null
            Assert-NativeOk 'Disabling Hyper-V'
        }
        Write-Host 'Setting hypervisorlaunchtype to off...'
        bcdedit.exe '/set' 'hypervisorlaunchtype' 'off' | Out-Null
        Assert-NativeOk 'bcdedit'

        Write-Host 'Turning memory integrity off...'
        if (Test-Path $hvciKey) {
            Set-ItemProperty -Path $hvciKey -Name Enabled -Value 0 -Type DWord
        }
        Set-ItemProperty -Path $deviceGuardKey -Name EnableVirtualizationBasedSecurity -Value 0 -Type DWord
    }
}

# --- Main ------------------------------------------------------------------
$needReboot = $false
try {
    switch ($Mode) {
        'status' {
            Show-Status
        }
        'on' {
            Set-VirtualizationMode -Enable $true
            $needReboot = $true
            Show-Status
        }
        'off' {
            Set-VirtualizationMode -Enable $false
            $needReboot = $true
            Show-Status
        }
    }

    if ($needReboot) {
        Write-Host 'Reboot required for the change to take effect.' -ForegroundColor Yellow
        if (-not $Restart) {
            $Restart = (Read-Host 'Restart now? (y/N)') -match '^(y|yes)$'
        }
        if ($Restart) {
            Restart-Computer -Force
        }
    }
}
catch {
    Write-Host "ERROR: $($_.Exception.Message)" -ForegroundColor Red
}

if ($Elevated) {
    Read-Host 'Press Enter to close' | Out-Null
}
