# Starts the game for a background test without the user noticing (user 2026-12-26: "make the test headless so I wont get
# interruptions"): no busy cursor, never activated, below-normal priority. The plugin's test mode does the rest (test.cpp): the
# window is outside every screen, no crash or message boxes. A desktop of its own isn't possible: Direct3D 9 gives no device
# on a desktop that isn't the visible one (0x8876086C / 0x8876086A, tried 2026-12-26).
# Dot-source it, then: $p = Start-Hidden 'C:\Games\MTX\Test\MTX.exe' 'C:\Games\MTX\Test'   (a System.Diagnostics.Process)
Add-Type -Namespace BgTest -Name Quiet -MemberDefinition @'
[StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
public struct STARTUPINFO { public int cb; public string r1; public string desktop; public string title; public int x, y, cx, cy, ccx, ccy, fill, flags; public short show, cbR2; public System.IntPtr r2, i, o, e; }
[StructLayout(LayoutKind.Sequential)]
public struct PROCESS_INFORMATION { public System.IntPtr process, thread; public int pid, tid; }
[DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
public static extern bool CreateProcessW(string app, System.Text.StringBuilder cmd, System.IntPtr pa, System.IntPtr ta, bool inherit, uint flags, System.IntPtr env, string dir, ref STARTUPINFO si, out PROCESS_INFORMATION pi);
[DllImport("kernel32.dll")] public static extern bool CloseHandle(System.IntPtr h);
public static int Start(string exe, string dir) {
    var si = new STARTUPINFO(); si.cb = Marshal.SizeOf(typeof(STARTUPINFO));
    si.flags = 0x80 | 1; si.show = 4;   // STARTF_FORCEOFFFEEDBACK; SW_SHOWNOACTIVATE
    PROCESS_INFORMATION pi;
    if (!CreateProcessW(exe, new System.Text.StringBuilder("\"" + exe + "\""), System.IntPtr.Zero, System.IntPtr.Zero, false, 0x4000, System.IntPtr.Zero, dir, ref si, out pi))   // BELOW_NORMAL_PRIORITY_CLASS
        throw new System.ComponentModel.Win32Exception(Marshal.GetLastWin32Error());
    CloseHandle(pi.thread); CloseHandle(pi.process);
    return pi.pid;
}
'@
function Start-Hidden([string]$Exe, [string]$Dir) { Get-Process -Id ([BgTest.Quiet]::Start($Exe, $Dir)) }
