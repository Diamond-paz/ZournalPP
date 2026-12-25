<#
.SYNOPSIS
  Registers Zournal++ as a standalone, searchable Windows application with Start Menu
  shortcut, optional Desktop shortcut, AppUserModelID taskbar grouping, and user-only
  App Paths / Open With registration.

.DESCRIPTION
  Does NOT modify stock C:\Program Files\Xournal++ or require Administrator privileges.
  Portable profile isolation is handled automatically by Zournal++.exe itself.

.PARAMETER CreateDesktopShortcut
  Also create a Zournal++.lnk shortcut on the user's Desktop.

.PARAMETER Uninstall
  Remove the Start Menu/Desktop shortcuts and HKCU registry entries.
#>

param(
    [switch]$CreateDesktopShortcut,
    [switch]$Uninstall
)

$ErrorActionPreference = 'Stop'
$RepoRoot = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)
$DistBin = Join-Path $RepoRoot 'build\dist\bin'
$ExePath = Join-Path $DistBin 'Zournal++.exe'
$StartMenuLnk = Join-Path ([Environment]::GetFolderPath('Programs')) 'Zournal++.lnk'
$DesktopLnk = Join-Path ([Environment]::GetFolderPath('Desktop')) 'Zournal++.lnk'
$AppId = 'Paz.ZournalPP'
$AppPathsKey = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\App Paths\Zournal++.exe'
$ApplicationsKey = 'HKCU:\Software\Classes\Applications\Zournal++.exe'

if ($Uninstall) {
    foreach ($lnk in @($StartMenuLnk, $DesktopLnk)) {
        if (Test-Path -LiteralPath $lnk) {
            Remove-Item -LiteralPath $lnk -Force
            Write-Host "Removed shortcut: $lnk" -ForegroundColor Yellow
        }
    }
    foreach ($rk in @($AppPathsKey, $ApplicationsKey)) {
        if (Test-Path -LiteralPath $rk) {
            Remove-Item -LiteralPath $rk -Recurse -Force
            Write-Host "Removed registry key: $rk" -ForegroundColor Yellow
        }
    }
    exit 0
}

if (-not (Test-Path -LiteralPath $ExePath)) {
    throw "Zournal++.exe not found at $ExePath. Build and run package-portable.sh first."
}

$helperCs = @'
using System;
using System.Runtime.InteropServices;
using System.Runtime.InteropServices.ComTypes;
using System.Text;

namespace ZournalShortcutHelper {
    [ComImport, Guid("00021401-0000-0000-C000-000000000046")]
    internal class CShellLink {}

    [ComImport, InterfaceType(ComInterfaceType.InterfaceIsIUnknown), Guid("000214F9-0000-0000-C000-000000000046")]
    internal interface IShellLinkW {
        void GetPath([Out, MarshalAs(UnmanagedType.LPWStr)] StringBuilder pszFile, int cch, IntPtr pfd, uint fFlags);
        void GetIDList(out IntPtr ppidl);
        void SetIDList(IntPtr pidl);
        void GetDescription([Out, MarshalAs(UnmanagedType.LPWStr)] StringBuilder pszName, int cch);
        void SetDescription([MarshalAs(UnmanagedType.LPWStr)] string pszName);
        void GetWorkingDirectory([Out, MarshalAs(UnmanagedType.LPWStr)] StringBuilder pszDir, int cch);
        void SetWorkingDirectory([MarshalAs(UnmanagedType.LPWStr)] string pszDir);
        void GetArguments([Out, MarshalAs(UnmanagedType.LPWStr)] StringBuilder pszArgs, int cch);
        void SetArguments([MarshalAs(UnmanagedType.LPWStr)] string pszArgs);
        void GetHotkey(out short pwHotkey);
        void SetHotkey(short wHotkey);
        void GetShowCmd(out int piShowCmd);
        void SetShowCmd(int iShowCmd);
        void GetIconLocation([Out, MarshalAs(UnmanagedType.LPWStr)] StringBuilder pszIconPath, int cch, out int piIcon);
        void SetIconLocation([MarshalAs(UnmanagedType.LPWStr)] string pszIconPath, int iIcon);
        void SetRelativePath([MarshalAs(UnmanagedType.LPWStr)] string pszPathRel, uint dwReserved);
        void Resolve(IntPtr hwnd, uint fFlags);
        void SetPath([MarshalAs(UnmanagedType.LPWStr)] string pszFile);
    }

    [StructLayout(LayoutKind.Sequential, Pack = 4)]
    internal struct PROPERTYKEY {
        public Guid fmtid;
        public uint pid;
    }

    [StructLayout(LayoutKind.Explicit)]
    internal struct PROPVARIANT {
        [FieldOffset(0)] public ushort vt;
        [FieldOffset(8)] public IntPtr pwszVal;
    }

    [ComImport, InterfaceType(ComInterfaceType.InterfaceIsIUnknown), Guid("886D8EEB-8CF2-4446-8D02-CDBA1DBDCF99")]
    internal interface IPropertyStore {
        void GetCount(out uint cProps);
        void GetAt(uint iProp, out PROPERTYKEY pkey);
        void GetValue(ref PROPERTYKEY key, out PROPVARIANT pv);
        void SetValue(ref PROPERTYKEY key, ref PROPVARIANT pv);
        void Commit();
    }

    public static class ShortcutCreator {
        private static readonly PROPERTYKEY PKEY_AppUserModel_ID = new PROPERTYKEY {
            fmtid = new Guid("9F4C2855-9F79-4B39-A8D0-E1D42DE1D5F3"),
            pid = 5
        };

        [DllImport("ole32.dll")]
        private static extern int PropVariantClear(ref PROPVARIANT pvar);

        public static void Create(string lnkPath, string targetExe, string workDir, string description, string appUserModelId) {
            var link = (IShellLinkW)new CShellLink();
            link.SetPath(targetExe);
            link.SetWorkingDirectory(workDir);
            link.SetDescription(description);
            link.SetIconLocation(targetExe, 0);

            var store = (IPropertyStore)link;
            var key = PKEY_AppUserModel_ID;
            var pv = new PROPVARIANT { vt = 31 /* VT_LPWSTR */, pwszVal = Marshal.StringToCoTaskMemUni(appUserModelId) };
            try {
                store.SetValue(ref key, ref pv);
                store.Commit();
            } finally {
                PropVariantClear(ref pv);
            }

            var file = (IPersistFile)link;
            file.Save(lnkPath, true);
        }
    }
}
'@

if (-not ('ZournalShortcutHelper.ShortcutCreator' -as [type])) {
    Add-Type -TypeDefinition $helperCs -Language CSharp
}

[ZournalShortcutHelper.ShortcutCreator]::Create(
    $StartMenuLnk,
    $ExePath,
    $DistBin,
    'Zournal++ — Fast Portable PDF & Ink Notebook',
    $AppId
)
Write-Host "Created Start Menu shortcut: $StartMenuLnk" -ForegroundColor Green

if ($CreateDesktopShortcut) {
    [ZournalShortcutHelper.ShortcutCreator]::Create(
        $DesktopLnk,
        $ExePath,
        $DistBin,
        'Zournal++ — Fast Portable PDF & Ink Notebook',
        $AppId
    )
    Write-Host "Created Desktop shortcut: $DesktopLnk" -ForegroundColor Green
}

# User-only App Paths & Open With registration (searchable & launchable as Zournal++.exe)
New-Item -Path $AppPathsKey -Force | Out-Null
Set-ItemProperty -Path $AppPathsKey -Name '(Default)' -Value $ExePath
Set-ItemProperty -Path $AppPathsKey -Name 'Path' -Value $DistBin

New-Item -Path "$ApplicationsKey\shell\open\command" -Force | Out-Null
Set-ItemProperty -Path $ApplicationsKey -Name 'FriendlyAppName' -Value 'Zournal++'
Set-ItemProperty -Path "$ApplicationsKey\DefaultIcon" -Force | Out-Null
Set-ItemProperty -Path "$ApplicationsKey\DefaultIcon" -Name '(Default)' -Value "`"$ExePath`",0"
Set-ItemProperty -Path "$ApplicationsKey\shell\open\command" -Name '(Default)' -Value "`"$ExePath`" `"%1`""

Write-Host "Registered HKCU App Paths & Applications for Zournal++.exe" -ForegroundColor Green
