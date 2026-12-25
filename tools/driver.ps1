# SPDX-License-Identifier: MIT
# Installs or removes the driver. Run as administrator, next to EstradeGamepad.inf:
#   powershell -ExecutionPolicy Bypass -File driver.ps1 install     (or: remove, state)
#
# Windows wants a signature on every driver. Rather than shipping a key that everyone would have to trust, this script
# makes one ON THIS PC, signs the package with it, then destroys the private key: nothing else can ever be signed with it.
param([ValidateSet('install', 'remove', 'state')][string]$Action = 'state', [string]$Folder = $PSScriptRoot)
$ErrorActionPreference = 'Stop'
$HardwareId = 'ROOT\ESTRADEGAMEPAD'
$Subject = 'CN=Estrade Virtual Gamepad (this PC only)'

Add-Type -TypeDefinition @'
using System;
using System.ComponentModel;
using System.Runtime.InteropServices;
using System.Text;
public static class EstradeDevice {
    [StructLayout(LayoutKind.Sequential)] struct Info { public int Size; public Guid Class; public int Inst; public IntPtr Reserved; }
    [DllImport("setupapi.dll", SetLastError = true)] static extern IntPtr SetupDiCreateDeviceInfoList(ref Guid cls, IntPtr parent);
    [DllImport("setupapi.dll", SetLastError = true, CharSet = CharSet.Unicode)] static extern bool SetupDiCreateDeviceInfoW(IntPtr set, string name, ref Guid cls, string text, IntPtr parent, int flags, ref Info info);
    [DllImport("setupapi.dll", SetLastError = true)] static extern bool SetupDiSetDeviceRegistryPropertyW(IntPtr set, ref Info info, int property, byte[] data, int size);
    [DllImport("setupapi.dll", SetLastError = true)] static extern bool SetupDiCallClassInstaller(int function, IntPtr set, ref Info info);
    [DllImport("setupapi.dll")] static extern bool SetupDiDestroyDeviceInfoList(IntPtr set);
    [DllImport("newdev.dll", SetLastError = true, CharSet = CharSet.Unicode)] static extern bool UpdateDriverForPlugAndPlayDevicesW(IntPtr parent, string id, string inf, int flags, out bool reboot);
    // Declares a device that no hardware stands behind
    public static void Create(string id, string cls, string name) {
        Guid g = new Guid(cls);
        IntPtr set = SetupDiCreateDeviceInfoList(ref g, IntPtr.Zero);
        if (set == new IntPtr(-1)) throw new Win32Exception();
        try {
            Info i = new Info(); i.Size = Marshal.SizeOf(typeof(Info));
            byte[] ids = Encoding.Unicode.GetBytes(id + "\0\0");
            if (!SetupDiCreateDeviceInfoW(set, name, ref g, null, IntPtr.Zero, 1, ref i)) throw new Win32Exception();
            if (!SetupDiSetDeviceRegistryPropertyW(set, ref i, 1, ids, ids.Length)) throw new Win32Exception();
            if (!SetupDiCallClassInstaller(0x19, set, ref i)) throw new Win32Exception();
        } finally { SetupDiDestroyDeviceInfoList(set); }
    }
    // Gives it its driver, without any window. True: Windows wants to restart.
    public static bool Update(string id, string inf) {
        bool reboot;
        if (!UpdateDriverForPlugAndPlayDevicesW(IntPtr.Zero, id, inf, 5, out reboot)) throw new Win32Exception();
        return reboot;
    }
}
'@

function Get-Devices([string]$id) { @(Get-CimInstance Win32_PnPEntity | Where-Object { $_.HardwareID -contains $id }) }
function Invoke-PnpUtil { & "$env:windir\System32\pnputil.exe" @args | Out-Null; if ($LASTEXITCODE -notin 0, 259, 3010, 1641) { throw "pnputil $($args[0]) failed ($LASTEXITCODE)." } }

function Remove-Trust {
    foreach ($s in 'My', 'Root', 'TrustedPublisher') { Get-ChildItem "Cert:\LocalMachine\$s" | Where-Object { $_.Subject -eq $Subject } | ForEach-Object { if ($_.HasPrivateKey) { Remove-Item $_.PSPath -DeleteKey } else { Remove-Item $_.PSPath } } }
}

function Set-Signature([string]$catalogue) {
    $c = New-SelfSignedCertificate -Type CodeSigningCert -Subject $Subject -CertStoreLocation Cert:\LocalMachine\My -KeyAlgorithm RSA -KeyLength 3072 -HashAlgorithm SHA256 -KeyExportPolicy NonExportable -NotAfter (Get-Date).AddYears(20) -TextExtension '2.5.29.19={critical}{text}CA=false'
    try {
        foreach ($n in 'Root', 'TrustedPublisher') {
            $s = New-Object Security.Cryptography.X509Certificates.X509Store $n, 'LocalMachine'
            $s.Open('ReadWrite'); $s.Add((New-Object Security.Cryptography.X509Certificates.X509Certificate2 (, $c.RawData))); $s.Close()
        }
        $r = Set-AuthenticodeSignature -LiteralPath $catalogue -Certificate $c -HashAlgorithm SHA256
        if ($r.Status -ne 'Valid') { throw "The driver could not be signed: $($r.StatusMessage)" }
    }
    finally { Remove-Item "Cert:\LocalMachine\My\$($c.Thumbprint)" -DeleteKey }
}

function Remove-Driver {
    foreach ($d in Get-Devices $HardwareId) { Invoke-PnpUtil /remove-device $d.DeviceID }
    foreach ($f in Get-ChildItem "$env:windir\INF" -Filter 'oem*.inf' | Where-Object { Select-String -LiteralPath $_.FullName -SimpleMatch $HardwareId -Quiet }) { Invoke-PnpUtil /delete-driver $f.Name /uninstall /force }
    Remove-Trust
}

# ViGEmBus answers the same requests: only one of the two may be awake
function Set-ViGEmBus([bool]$on) {
    foreach ($d in Get-Devices 'Nefarius\ViGEmBus\Gen1') { if ($on) { Invoke-PnpUtil /enable-device $d.DeviceID } else { Invoke-PnpUtil /disable-device $d.DeviceID } }
}

switch ($Action) {
    'install' {
        $inf = (Resolve-Path -LiteralPath (Join-Path $Folder 'EstradeGamepad.inf')).Path
        try {
            Remove-Driver
            Set-Signature (Join-Path $Folder 'EstradeGamepad.cat')
            Set-ViGEmBus $false
            [EstradeDevice]::Create($HardwareId, '4d36e97d-e325-11ce-bfc1-08002be10318', 'ESTRADEGAMEPAD')
            $reboot = [EstradeDevice]::Update($HardwareId, $inf)
            $d = @(Get-Devices $HardwareId)
            if ($d.Count -ne 1 -or ($d[0].ConfigManagerErrorCode -ne 0 -and -not $reboot)) { throw "Windows did not start the driver (code $($d[0].ConfigManagerErrorCode))." }
        }
        catch { $e = $_; try { Remove-Driver } catch { }; try { Set-ViGEmBus $true } catch { }; throw $e }
        if ($reboot) { 'restart' } else { 'ok' }
    }
    'remove' { Remove-Driver; Set-ViGEmBus $true; 'ok' }
    'state' { $d = @(Get-Devices $HardwareId); if (-not $d.Count) { 'absent' } elseif ($d[0].ConfigManagerErrorCode) { "error $($d[0].ConfigManagerErrorCode)" } else { 'ok' } }
}
