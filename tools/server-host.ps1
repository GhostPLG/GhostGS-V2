<#
  server-host.ps1 — sobe os servidores dedicados do CoreV2 (GhostGS-V2).

  Faz o mesmo que o Core-Launcher faz para os servidores:
    1. cria o FortniteClient-Win64-Shipping.exe SUSPENSO com os args de servidor;
    2. injeta CoreRedirect.dll e depois Core.dll (LoadLibraryW remoto) antes do WinMain;
    3. retoma o processo;
    4. mantem N servidores vivos (reinicia se sair).

  O CLIENTE continua sendo aberto pelo Reboot Launcher (CoreClient.dll + CoreRedirect.dll).
  Rode este script ANTES de clicar em Play.

  Uso:
    powershell -ExecutionPolicy Bypass -File tools\server-host.ps1
    powershell -ExecutionPolicy Bypass -File tools\server-host.ps1 -Servers 1
#>
param(
    [string]$BuildDir    = "C:\Users\VITOR HUGO\Documents\7.40-CL-5046157\Fortnite\FortniteGame\Binaries\Win64",
    [string]$ExeName     = "FortniteClient-Win64-Shipping.exe",
    [string]$DllDir      = "C:\Users\VITOR HUGO\Documents\GhostGS-V2\x64\Release",
    [string]$Backend     = "http://127.0.0.1:3551",
    [int]$Servers        = 2,
    [string]$LoginPrefix = "CoreServer",
    [string]$Password    = "Rebooted",
    [string]$Region      = "NA",
    [string]$Caldera     = "eyJhbGciOiJFUzI1NiIsInR5cCI6IkpXVCJ9.eyJhY2NvdW50X2lkIjoiYmU5ZGE1YzJmYmVhNDQwN2IyZjQwZWJhYWQ4NTlhZDQiLCJnZW5lcmF0ZWQiOjE2Mzg3MTcyNzgsImNhbGRlcmFHdWlkIjoiMzgxMGI4NjMtMmE2NS00NDU3LTliNTgtNGRhYjNiNDgyYTg2IiwiYWNQcm92aWRlciI6IkVhc3lBbnRpQ2hlYXQiLCJub3RlcyI6IiIsImZhbGxiYWNrIjpmYWxzZX0.VAWQB67RTxhiWOxx7DBjnzDnXyyEnX7OljJm-j2d88G_WgwQ9wrE6lwMEHZHjBd1ISJdUO1UVUqkfLdU5nofBQ",
    [switch]$NoRestart
)

$ErrorActionPreference = "Stop"

$exe      = Join-Path $BuildDir $ExeName
$redirect = Join-Path $DllDir "CoreRedirect.dll"
$core     = Join-Path $DllDir "Core.dll"

foreach ($f in @($exe, $redirect, $core)) {
    if (-not (Test-Path -LiteralPath $f)) { throw "Arquivo nao encontrado: $f" }
}

$port = ([uri]$Backend).Port
$tcp = New-Object System.Net.Sockets.TcpClient
try {
    $tcp.Connect("127.0.0.1", $port)
    $tcp.Close()
    Write-Host "Backend OK em $Backend"
} catch {
    Write-Warning "Backend nao respondeu em $Backend (porta $port). Suba a backend antes."
}

Add-Type -TypeDefinition @"
using System;
using System.Runtime.InteropServices;
using System.Text;

public static class CoreHost
{
    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    public struct STARTUPINFO
    {
        public int cb;
        public string lpReserved;
        public string lpDesktop;
        public string lpTitle;
        public int dwX, dwY, dwXSize, dwYSize, dwXCountChars, dwYCountChars, dwFillAttribute, dwFlags;
        public short wShowWindow, cbReserved2;
        public IntPtr lpReserved2, hStdInput, hStdOutput, hStdError;
    }

    [StructLayout(LayoutKind.Sequential)]
    public struct PROCESS_INFORMATION
    {
        public IntPtr hProcess;
        public IntPtr hThread;
        public int dwProcessId;
        public int dwThreadId;
    }

    [DllImport("kernel32.dll", SetLastError = true, CharSet = CharSet.Unicode)]
    static extern bool CreateProcessW(string lpApplicationName, StringBuilder lpCommandLine,
        IntPtr lpProcessAttributes, IntPtr lpThreadAttributes, bool bInheritHandles, uint dwCreationFlags,
        IntPtr lpEnvironment, string lpCurrentDirectory, ref STARTUPINFO lpStartupInfo,
        out PROCESS_INFORMATION lpProcessInformation);

    [DllImport("kernel32.dll", SetLastError = true)]
    static extern IntPtr VirtualAllocEx(IntPtr hProcess, IntPtr lpAddress, UIntPtr dwSize, uint flAllocationType, uint flProtect);

    [DllImport("kernel32.dll", SetLastError = true)]
    static extern bool WriteProcessMemory(IntPtr hProcess, IntPtr lpBaseAddress, byte[] lpBuffer, UIntPtr nSize, out UIntPtr lpNumberOfBytesWritten);

    [DllImport("kernel32.dll", SetLastError = true)]
    static extern IntPtr CreateRemoteThread(IntPtr hProcess, IntPtr lpThreadAttributes, uint dwStackSize, IntPtr lpStartAddress, IntPtr lpParameter, uint dwCreationFlags, out uint lpThreadId);

    [DllImport("kernel32.dll", SetLastError = true)]
    static extern uint WaitForSingleObject(IntPtr hHandle, uint dwMilliseconds);

    [DllImport("kernel32.dll", SetLastError = true)]
    static extern bool CloseHandle(IntPtr hObject);

    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    static extern IntPtr GetModuleHandleW(string lpModuleName);

    [DllImport("kernel32.dll", CharSet = CharSet.Ansi, SetLastError = true)]
    static extern IntPtr GetProcAddress(IntPtr hModule, string lpProcName);

    [DllImport("kernel32.dll", SetLastError = true)]
    static extern uint ResumeThread(IntPtr hThread);

    public static PROCESS_INFORMATION StartSuspended(string exe, string cmdLine, string workDir)
    {
        STARTUPINFO si = new STARTUPINFO();
        si.cb = Marshal.SizeOf(typeof(STARTUPINFO));
        PROCESS_INFORMATION pi;
        StringBuilder sb = new StringBuilder(cmdLine, 32768);
        if (!CreateProcessW(exe, sb, IntPtr.Zero, IntPtr.Zero, false, 0x00000004, IntPtr.Zero, workDir, ref si, out pi))
            throw new System.ComponentModel.Win32Exception(Marshal.GetLastWin32Error());
        return pi;
    }

    public static void Inject(IntPtr hProcess, string dllPath)
    {
        byte[] bytes = Encoding.Unicode.GetBytes(dllPath + "\0");
        IntPtr mem = VirtualAllocEx(hProcess, IntPtr.Zero, (UIntPtr)bytes.Length, 0x3000, 0x04);
        if (mem == IntPtr.Zero) throw new System.ComponentModel.Win32Exception(Marshal.GetLastWin32Error());
        UIntPtr written;
        if (!WriteProcessMemory(hProcess, mem, bytes, (UIntPtr)bytes.Length, out written))
            throw new System.ComponentModel.Win32Exception(Marshal.GetLastWin32Error());
        IntPtr k32 = GetModuleHandleW("kernel32.dll");
        IntPtr loadLibrary = GetProcAddress(k32, "LoadLibraryW");
        uint tid;
        IntPtr th = CreateRemoteThread(hProcess, IntPtr.Zero, 0, loadLibrary, mem, 0, out tid);
        if (th == IntPtr.Zero) throw new System.ComponentModel.Win32Exception(Marshal.GetLastWin32Error());
        WaitForSingleObject(th, 15000);
        CloseHandle(th);
    }

    public static void Resume(IntPtr hThread)
    {
        ResumeThread(hThread);
    }
}
"@

function Start-CoreServer([int]$Index) {
    $login = "$LoginPrefix$Index"
    $argList = @(
        "-epicapp=Fortnite", "-epicenv=Prod", "-epiclocale=en-us", "-epicportal",
        "-skippatchcheck", "-nobe", "-fromfl=eac", "-fltoken=3db3ba5dcbd2e16703f3978d",
        "-caldera=$Caldera",
        "-AUTH_LOGIN=$login", "-AUTH_PASSWORD=$Password", "-AUTH_TYPE=epic",
        "-nosplash", "-nosound", "-nullrhi", "-unattended",
        "-httpproxy=127.0.0.1:$port",
        "-CoreBackend=$Backend",
        "-CoreMode=BattleRoyale",
        "-McpRegion=$Region",
        "-log"
    )
    $cmdLine = '"' + $exe + '" ' + ($argList -join ' ')
    $pi = [CoreHost]::StartSuspended($exe, $cmdLine, $BuildDir)
    [CoreHost]::Inject($pi.hProcess, $redirect)
    [CoreHost]::Inject($pi.hProcess, $core)
    [CoreHost]::Resume($pi.hThread)
    Write-Host ("[{0}] servidor {1} iniciado (pid {2})" -f (Get-Date -Format "HH:mm:ss"), $Index, $pi.dwProcessId)
    return $pi.dwProcessId
}

$pids = @{}
for ($i = 1; $i -le $Servers; $i++) { $pids[$i] = Start-CoreServer $i }

Write-Host "Servidores rodando. Ctrl+C encerra."

try {
    while ($true) {
        Start-Sleep -Seconds 5
        foreach ($i in 1..$Servers) {
            $alive = Get-Process -Id $pids[$i] -ErrorAction SilentlyContinue
            if (-not $alive -and -not $NoRestart) {
                Write-Host ("[{0}] servidor {1} (pid {2}) saiu; reiniciando" -f (Get-Date -Format "HH:mm:ss"), $i, $pids[$i])
                $pids[$i] = Start-CoreServer $i
            }
        }
    }
} finally {
    foreach ($i in $pids.Keys) {
        if ($pids[$i]) { Stop-Process -Id $pids[$i] -Force -ErrorAction SilentlyContinue }
    }
}
