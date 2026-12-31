# Tells Wavy OS in VirtualBox which Wi-Fi networks this Windows computer hears, as long as the machine runs.
# Only names, channels, signal levels and station addresses are passed on; never a password. Nothing is sent over a network.
# Usage: wifi-share.ps1 [-Machine "Wavy OS"] [-Start] [-Print]
param([string]$Machine = 'Wavy OS', [switch]$Start, [switch]$Print)
$ErrorActionPreference = 'Stop'
Add-Type -TypeDefinition @'
using System; using System.Collections.Generic; using System.Runtime.InteropServices; using System.Text;
public static class WavyWifi {
  [DllImport("wlanapi")] static extern uint WlanOpenHandle(uint v, IntPtr r, out uint got, out IntPtr h);
  [DllImport("wlanapi")] static extern uint WlanEnumInterfaces(IntPtr h, IntPtr r, out IntPtr list);
  [DllImport("wlanapi")] static extern uint WlanScan(IntPtr h, ref Guid g, IntPtr ssid, IntPtr ie, IntPtr r);
  [DllImport("wlanapi")] static extern uint WlanGetNetworkBssList(IntPtr h, ref Guid g, IntPtr ssid, int type, bool sec, IntPtr r, out IntPtr list);
  [DllImport("wlanapi")] static extern uint WlanQueryInterface(IntPtr h, ref Guid g, int op, IntPtr r, out uint size, out IntPtr data, IntPtr type);
  [DllImport("wlanapi")] static extern void WlanFreeMemory(IntPtr p);
  static IntPtr handle;
  public static string State = "ok";
  static List<Guid> Cards(out bool on) {
    var l = new List<Guid>(); on = false; uint v; IntPtr p;
    if (handle == IntPtr.Zero && WlanOpenHandle(2, IntPtr.Zero, out v, out handle) != 0) { handle = IntPtr.Zero; return l; }
    if (WlanEnumInterfaces(handle, IntPtr.Zero, out p) != 0) { handle = IntPtr.Zero; return l; }
    int n = Marshal.ReadInt32(p);
    for (int i = 0; i < n; i++) { IntPtr q = IntPtr.Add(p, 8 + i * 532); l.Add((Guid)Marshal.PtrToStructure(q, typeof(Guid))); if (Marshal.ReadInt32(q, 528) != 0) on = true; }
    WlanFreeMemory(p); return l;
  }
  public static void Scan() { bool on; foreach (var c in Cards(out on)) { var g = c; WlanScan(handle, ref g, IntPtr.Zero, IntPtr.Zero, IntPtr.Zero); } }
  static string Mac(IntPtr p, int at) { var b = new byte[6]; Marshal.Copy(IntPtr.Add(p, at), b, 0, 6); return BitConverter.ToString(b).Replace('-', ':').ToLowerInvariant(); }
  static string Current(Guid g) { uint size; IntPtr d; if (WlanQueryInterface(handle, ref g, 7, IntPtr.Zero, out size, out d, IntPtr.Zero) != 0) return "";
    string s = size >= 566 && Marshal.ReadInt32(d) == 1 ? Mac(d, 560) : ""; WlanFreeMemory(d); return s; }
  static string Escape(byte[] b, int n) { var s = new StringBuilder(); for (int i = 0; i < n; i++) { byte c = b[i]; if (c >= '0' && c <= '9' || c >= 'A' && c <= 'Z' || c >= 'a' && c <= 'z' || c == '-' || c == '_') s.Append((char)c); else s.Append("\\x").Append(c.ToString("x2")); } return s.ToString(); }
  static int Channel(int f) { return f < 2500 ? 2407 : f < 5945 ? 5000 : 5950; }
  // What a station says about itself: a list of [number, length, bytes]
  static void Read(byte[] ie, bool privacy, int freq, out string flags, out int wide, out int center) {
    var f = new SortedSet<string>(); wide = 20; center = freq; bool rsn = false;
    for (int i = 0; i + 2 <= ie.Length;) { int id = ie[i], n = ie[i + 1], at = i + 2; if (at + n > ie.Length) break; i = at + n;
      if (id == 48 && n >= 8) { int k = at + 6, end = at + n; if (k + 2 > end) continue; k += 2 + 4 * (ie[k] | ie[k + 1] << 8); if (k + 2 > end) continue; int c = ie[k] | ie[k + 1] << 8; k += 2; rsn = true;
        for (; c > 0 && k + 4 <= end; c--, k += 4) { int t = ie[k + 3]; f.Add(t == 1 || t == 3 || t == 5 || t == 11 || t == 12 || t == 13 ? "EAP" : t == 2 || t == 4 || t == 6 ? "PSK" : t == 8 || t == 9 || t == 24 || t == 25 ? "SAE" : t == 18 ? "OWE" : "PSK"); } }
      else if (id == 221 && n >= 4 && ie[at] == 0 && ie[at + 1] == 0x50 && ie[at + 2] == 0xf2 && ie[at + 3] == 1) { if (!rsn) f.Add("PSK"); rsn = true; }
      else if (id == 61 && n >= 2 && wide < 40) { int s = ie[at + 1] & 3; if (s == 1) { wide = 40; center = freq + 10; } else if (s == 3) { wide = 40; center = freq - 10; } }
      else if (id == 192 && n >= 3 && ie[at] > 0 && freq > 5000) { int a = ie[at + 1], b = ie[at + 2]; if (ie[at] == 1) { bool big = b != 0 && Math.Abs(a - b) == 8; wide = big ? 160 : 80; center = Channel(freq) + 5 * (big ? b : a); } else { wide = 160; center = Channel(freq) + 5 * a; } }
      else if (id == 255 && n >= 7 && ie[at] == 36 && freq > 5945) { int k = at + 7; bool co = (ie[at + 2] & 0x80) != 0, six = (ie[at + 3] & 2) != 0; if ((ie[at + 2] & 0x40) != 0) k += 3; if (co) k += 1; if (six && k + 5 <= at + n) { int w = ie[k + 1] & 3, a = ie[k + 2], b = ie[k + 3]; wide = 20 << w; center = 5950 + 5 * (w == 3 && b != 0 ? b : a); } } }
    if (!rsn && privacy) f.Add("WEP");
    flags = f.Count == 0 ? "" : "[" + string.Join("+", f) + "]";
  }
  public static string[] List() {
    var rows = new SortedDictionary<string, KeyValuePair<int, string>>(); bool on; var cards = Cards(out on); State = cards.Count == 0 ? "nocard" : "ok"; bool any = false; uint fault = 0;
    foreach (var c in cards) { var g = c; IntPtr p; uint e = WlanGetNetworkBssList(handle, ref g, IntPtr.Zero, 3, false, IntPtr.Zero, out p); if (e != 0) { fault = e; continue; } any = true;
      string mine = Current(g); int total = Marshal.ReadInt32(p), n = Marshal.ReadInt32(p, 4);
      for (int i = 0; i < n; i++) { int at = 8 + i * 360; IntPtr q = IntPtr.Add(p, at); int len = Math.Min(32, Math.Max(0, Marshal.ReadInt32(q))); var name = new byte[32]; Marshal.Copy(IntPtr.Add(q, 4), name, 0, 32);
        string mac = Mac(q, 40); int level = Marshal.ReadInt32(q, 56), freq = Marshal.ReadInt32(q, 92) / 1000, cap = (ushort)Marshal.ReadInt16(q, 88), io = Marshal.ReadInt32(q, 352), il = Marshal.ReadInt32(q, 356);
        var ie = new byte[0]; if (io > 0 && il > 0 && il < 65536 && (long)at + io + il <= total) { ie = new byte[il]; Marshal.Copy(IntPtr.Add(q, io), ie, 0, il); }
        string flags; int wide, center; Read(ie, (cap & 16) != 0, freq, out flags, out wide, out center); if (mac == mine) flags += "[ON]";
        if (rows.ContainsKey(mac) && rows[mac].Key >= level) continue;
        rows[mac] = new KeyValuePair<int, string>(level, string.Join("|", new string[] { mac, freq.ToString(), level.ToString(), flags, wide.ToString(), center.ToString(), Escape(name, len) })); }
      WlanFreeMemory(p); }
    if (cards.Count > 0 && !any) State = fault == 5 ? "denied" : "off";
    var l = new List<KeyValuePair<int, string>>(rows.Values); l.Sort((a, b) => b.Key - a.Key); var o = new List<string>(); foreach (var r in l) { if (o.Count < 200) o.Add(r.Value); } return o.ToArray();
  }
}
'@
if ($Print) { [WavyWifi]::Scan(); Start-Sleep -Seconds 4; $rows = [WavyWifi]::List(); "state: $([WavyWifi]::State), stations: $($rows.Count)"; $rows; return }
$box = Join-Path $(if ($env:VBOX_MSI_INSTALL_PATH) { $env:VBOX_MSI_INSTALL_PATH } else { "$env:ProgramFiles\Oracle\VirtualBox" }) 'VBoxManage.exe'
if (-not (Test-Path -LiteralPath $box)) { throw 'VirtualBox was not found on this computer.' }
function Get-State { $l = & $box showvminfo $Machine --machinereadable | Where-Object { $_ -like 'VMState=*' }; if ($LASTEXITCODE -ne 0 -or -not $l) { return 'missing' }; return ($l -replace '^VMState="|"$', '') }
$state = Get-State
if ($state -eq 'missing') { throw "There is no machine named '$Machine'." }
if ($Start -and $state -ne 'running') { & $box startvm $Machine --type gui | Out-Null; if ($LASTEXITCODE -ne 0) { throw 'The machine did not start.' }; $state = 'starting' }
# One at a time for each machine
$one = New-Object System.Threading.Mutex($false, ('Local\WavyWifi-' + ($Machine -replace '[^A-Za-z0-9]', '_')))
$mine = $false; try { $mine = $one.WaitOne(0) } catch [System.Threading.AbandonedMutexException] { $mine = $true }
if (-not $mine) { Write-Host 'The Wi-Fi helper is already running for this machine.'; return }
Write-Host "Sharing the list of Wi-Fi networks with '$Machine'. This window closes by itself when the machine stops."
$gen = [int](Get-Random -Maximum 1000000); $scan = [DateTime]::MinValue; $look = [DateTime]::Now
function Set-Part([string]$name, [string]$value) { & $box guestproperty set $Machine "/Wavy/Wifi/$name" $value --flags 'TRANSIENT,RDONLYGUEST' 2>$null | Out-Null }
try { while ($true) {
  $now = [DateTime]::Now
  if (($now - $look).TotalSeconds -gt 12) { $look = $now; if (@('running', 'starting', 'paused', 'saving', 'restoring') -notcontains (Get-State)) { break } }
  if (($now - $scan).TotalSeconds -gt 12) { $scan = $now; [WavyWifi]::Scan() }
  $all = [WavyWifi]::List() -join '^'; $gen++; $n = 0
  for ($i = 0; $i -lt $all.Length -and $n -lt 40; $i += 900) { Set-Part "$n" ("${gen}:" + $all.Substring($i, [Math]::Min(900, $all.Length - $i))); $n++ }
  Set-Part 'Info' "$gen|$n|$([WavyWifi]::State)"
  Start-Sleep -Milliseconds 2500
} } finally { $one.ReleaseMutex() }
