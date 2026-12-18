# Main 站 Creator 界面辅助：枚举真实顶层句柄、置前、发键
Add-Type -AssemblyName System.Windows.Forms
Add-Type -AssemblyName System.Drawing
Add-Type @"
using System;
using System.Text;
using System.Collections.Generic;
using System.Runtime.InteropServices;
public class W32U {
  public delegate bool EP(IntPtr h, IntPtr l);
  [DllImport("user32.dll")] public static extern bool EnumWindows(EP cb, IntPtr l);
  [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
  [DllImport("user32.dll")] public static extern int GetWindowText(IntPtr h, StringBuilder s, int n);
  [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr h, int n);
  public static IntPtr Find(uint target) {
    IntPtr found = IntPtr.Zero;
    EnumWindows((h,l)=>{ uint pid; GetWindowThreadProcessId(h,out pid);
      if(pid==target && IsWindowVisible(h)){ var sb=new StringBuilder(256); GetWindowText(h,sb,256);
        if(sb.Length>0){ found=h; } } return true; }, IntPtr.Zero);
    return found;
  }
}
"@

function Get-CreatorHwnd {
  param([string]$Name = 'qtcreator')
  $p = Get-Process $Name -ErrorAction SilentlyContinue | Select-Object -First 1
  if (-not $p) { return $null }
  return [W32U]::Find([uint32]$p.Id)
}

function Focus-Creator {
  param([string]$Name = 'qtcreator')
  $p = Get-Process $Name -ErrorAction SilentlyContinue | Select-Object -First 1
  if (-not $p) { throw "进程 $Name 不存在" }
  $h = [W32U]::Find([uint32]$p.Id)
  if ($h -eq [IntPtr]::Zero) { throw "找不到 $Name 顶层窗口" }
  [W32U]::ShowWindow($h, 9) | Out-Null
  [W32U]::SetForegroundWindow($h) | Out-Null
  Start-Sleep -Milliseconds 500
  return $p.Id
}

function Send-Key {
  param([string]$Keys)
  [System.Windows.Forms.SendKeys]::SendWait($Keys)
  Start-Sleep -Milliseconds 600
}
