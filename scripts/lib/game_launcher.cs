// The Windows side of scripts/game_test.ps1: starts a test copy of Portal 2
// through the boot binary next to a game the player may have open, without
// disturbing it. Loaded with Add-Type; GameLauncher.Launch and .Finish are
// the entry points.
//
// Adapted from the contributor's own tools (Portal 2 Demo Splicer's
// Render.cs / NoFocus.cs, by way of a test launcher written for bettercm),
// for this repository under its GPL-3.0 licence. What it does for the
// player's own game:
// - a second copy is allowed by VPROJECT (set for the child only) plus -allowmultiple;
// - the profile lives in %TEMP%\p2sr-test with its own cfg, so the player's
//   autoexec, saves and plugins are untouched and nothing is written to the install;
//   its config.cfg is read-only, so the player's Steam Cloud config.cfg is never
//   loaded into it nor written from it (docs/testing.md);
// - the game is muted in the Windows mixer as soon as its audio session exists;
// - it runs on a desktop of its own that is never switched to (the default):
//   nothing there is shown on the player's screen, and Windows sends it no
//   mouse or keyboard input, so it can't take the player's (AGENTS.md,
//   "Testing in the game");
// - only with sameDesktop (a check that needs a real fullscreen swapchain or
//   an unfocused game) it runs on the player's desktop, never shown or
//   activated: SetForegroundWindow, BringWindowToTop, ShowWindow and the
//   display-mode calls do nothing in the child before its own code runs
//   (debug API until user32 and win32u load), and SetWindowPos only moves and
//   sizes, so it never takes focus or hitches a fullscreen game. A child
//   whose calls couldn't be blocked is ended before it runs a frame;
// - either way, a game with a visible window on the player's desktop, or with
//   the player's foreground window, is ended at once (Intrusion says why);
// - a run that measures the game (fullSpeed) is the exception: it runs in front
//   of everything, as a player's game does, at the priority theirs has;
// - EnumWindows is blocked too, and the child's hidden 0xFEEDDEAD helper
//   window is untagged: otherwise each Source game tells the others to
//   release and reload their GPU resources whenever it creates its device.
using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Diagnostics;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;

public static class GameLauncher {
	static readonly string Root = Path.Combine(Path.GetTempPath(), "p2sr-test");
	static readonly Dictionary<int, string> Jobs = new Dictionary<int, string>();
	static readonly Dictionary<int, IntPtr> Desktops = new Dictionary<int, IntPtr>();
	static readonly Dictionary<int, string> Intrusions = new Dictionary<int, string>();

	const string GameInfo =
		"\"GameInfo\"\r\n{\r\n\tgame \t\t\"PORTAL 2\"\r\n\ttitle \t\t\"PORTAL 2\"\r\n\tGameData\t\"portal2.fgd\"\r\n\tgamelogo \t1\r\n\tSupportsDX8     0\r\n\r\n" +
		"\tFileSystem\r\n\t{\r\n\t\tSteamAppId\t\t\t\t620\r\n\t\tToolsAppId\t\t\t\t211\r\n\t\tSearchPaths\r\n\t\t{\r\n" +
		"\t\t\tGame\t\t\t\t|gameinfo_path|.\r\n\t\t\tGame\t\t\t\tportal2_dlc2\r\n\t\t\tGame\t\t\t\tportal2_dlc1\r\n\t\t\tGame\t\t\t\tportal2\r\n\t\t}\r\n\t}\r\n}\r\n";

	// starts <boot> (p2sr.exe) for the game in <game> with its own profile in
	// %TEMP%\p2sr-test\<job>\portal2 and returns the game's process id; the
	// game runs on a desktop of its own, muted, until Finish.
	public static int Launch(string game, string boot, string job, string[] gameArgs) {
		return Launch(game, boot, job, gameArgs, true);
	}

	// ownDesktop: the game runs on a desktop of its own that is never switched
	// to (what every run should do). Nothing on it reaches the player and no
	// input reaches it, and there the game is the active window, so it doesn't
	// throttle itself the way an unfocused Source game does. false runs it on
	// the player's desktop with its focus calls blocked, for the few checks
	// that need that (a fullscreen Reset fails on a desktop of its own).
	public static int Launch(string game, string boot, string job, string[] gameArgs, bool ownDesktop) {
		return Launch(game, boot, job, gameArgs, ownDesktop, null, false);
	}

	// profileFiles: a folder of the test's own whose files are copied into
	// the profile before the game starts. The profile is the game's first
	// search path, so the game finds them as its own (an addons/*.vdf, #933).
	// fullSpeed: a run that measures the game shows it in front, at the
	// priority a player's game has. Lowered, it draws about a third fewer frames.
	public static int Launch(string game, string boot, string job, string[] gameArgs, bool ownDesktop, string profileFiles, bool fullSpeed) {
		game = Path.GetFullPath(game);
		string profile = Path.Combine(Root, job, "portal2");
		// never create a profile (and the folders above it) for something that isn't an install
		if (!File.Exists(Path.Combine(game, "portal2.exe"))) throw new FileNotFoundException("no portal2.exe in " + game);
		Delete(Path.Combine(Root, job));
		Directory.CreateDirectory(Path.Combine(profile, "cfg"));
		File.WriteAllText(Path.Combine(profile, "gameinfo.txt"), GameInfo, Encoding.ASCII);
		// no sound, no mic (co-op maps keep opening it, which hitches the player's audio) and no mouse
		File.WriteAllText(Path.Combine(profile, "cfg", "autoexec.cfg"), "volume 0\r\nvoice_enable 0\r\ncl_mouseenable 0\r\n", Encoding.ASCII);
		// no file transfers with a server: the game runs config.cfg, then
		// autoexec.cfg, then config.cfg again, so these archived cvars hold
		// only from here (the sv_ pair is on the command line, game_process.ps1).
		// read-only, so the game's Steam Cloud copy (the player's own config)
		// can't replace it at startup and the config writer refuses it before
		// it would copy it into the cloud (docs/testing.md, #866).
		// a test that starts the game twice brings the first start's own.
		if (!string.IsNullOrEmpty(profileFiles)) CopyProfileFiles(Path.GetFullPath(profileFiles), profile);
		if (!File.Exists(ConfigPath(profile))) File.WriteAllText(ConfigPath(profile), "cl_allowdownload 0\r\ncl_allowupload 0\r\n", Encoding.ASCII);
		File.SetAttributes(ConfigPath(profile), FileAttributes.ReadOnly);
		LinkWorkshopMaps(game, profile);
		CopySoundCache(game, profile);
		CopyItems(game, profile);

		var extra = new StringBuilder();
		foreach (var arg in gameArgs) extra.Append(' ').Append(Quote(arg));
		string commandLine = "\"" + Path.Combine(game, "portal2.exe") + "\" -game \"" + profile + "\" -allowmultiple -novid -condebug -windowed -w 1280 -h 720" + extra;

		if (fullSpeed) ownDesktop = false;
		bool focusBlocked;
		IntPtr desktop = IntPtr.Zero;
		string desktopName = null;
		if (ownDesktop) {
			desktopName = "p2sr-" + job + "-" + Guid.NewGuid().ToString("N").Substring(0, 8);
			desktop = Child.CreateDesktop(desktopName);
		}
		Process proc;
		try {
			proc = Child.Start(Path.GetFullPath(boot), commandLine, game, desktopName, fullSpeed, out focusBlocked);
		} catch {
			Child.CloseDesktop(desktop);
			throw;
		}
		lock (Jobs) { Jobs[proc.Id] = job; Desktops[proc.Id] = desktop; }
		try { Child.EndWithScript(proc); } catch { Finish(proc.Id); throw; }
		// fail closed: a game on the player's desktop whose focus calls aren't
		// blocked would show its window and could take the focus and the mouse.
		if (!ownDesktop && !fullSpeed && !focusBlocked) {
			Finish(proc.Id);
			throw new InvalidOperationException("the test game's focus calls couldn't be blocked, so it was ended before it could show on your desktop; run again, or without -SameDesktop.");
		}
		new Thread(() => Audio.MuteWhenReady(proc)) { IsBackground = true }.Start();
		if (!fullSpeed) {
			Child.LowerMemoryPriority(proc);
			new Thread(() => Child.LowerGpuPriority(proc)) { IsBackground = true }.Start();
		}
		new Thread(() => Child.UntagHelperUntilExit(proc, reason => { if (!fullSpeed) Intrude(proc.Id, reason); })) { IsBackground = true }.Start();
		return proc.Id;
	}

	// why the game was ended for reaching the player's desktop, or null.
	public static string Intrusion(int pid) {
		lock (Intrusions) { string reason; return Intrusions.TryGetValue(pid, out reason) ? reason : null; }
	}

	static void Intrude(int pid, string reason) {
		lock (Intrusions) { if (Intrusions.ContainsKey(pid)) return; Intrusions[pid] = reason; }
		try { Process.GetProcessById(pid).Kill(); } catch (Exception) { }
	}

	public static bool Running(int pid) {
		try { return !Process.GetProcessById(pid).HasExited; } catch (ArgumentException) { return false; }
	}

	// unmutes (so Windows doesn't remember the game as muted), closes the game
	// if it still runs (only that process) and deletes its profile.
	public static bool Finish(int pid) {
		if (pid <= 0) return false;
		try { Audio.SetMute((uint)pid, false); } catch (Exception) { }
		// a kill can be refused for a moment (the process is still being set up or torn
		// down); try again rather than leave a hidden game running
		bool ended = false;
		for (int attempt = 0; attempt < 5; attempt++) {
			try {
				var proc = Process.GetProcessById(pid);
				// HasExited turns true while an exiting game (the test's own quit) still
				// holds its files; WaitForExit returns once they are closed
				if (!proc.HasExited) proc.Kill();
				if (ended = proc.WaitForExit(15000)) break;
			} catch (ArgumentException) {
				ended = true; // already gone
				break;
			} catch (InvalidOperationException) {
				Thread.Sleep(1000);
			} catch (Win32Exception) {
				Thread.Sleep(1000);
			}
		}
		string job;
		IntPtr desktop;
		lock (Jobs) {
			if (!Jobs.TryGetValue(pid, out job)) return ended;
			Jobs.Remove(pid);
			if (Desktops.TryGetValue(pid, out desktop)) { Desktops.Remove(pid); Child.CloseDesktop(desktop); }
		}
		bool removed = Delete(Path.Combine(Root, job));
		try { if (!Directory.EnumerateFileSystemEntries(Root).GetEnumerator().MoveNext()) Directory.Delete(Root); }
		catch (IOException) { } catch (UnauthorizedAccessException) { }
		return ended && removed;
	}

	static string Quote(string arg) { return arg.IndexOf(' ') >= 0 ? "\"" + arg + "\"" : arg; }

	[DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
	static extern bool CreateHardLink(string newFile, string existingFile, IntPtr security);

	// a fresh profile would otherwise sync every subscribed workshop map at the main menu (gigabytes);
	// hard links in the profile point at the install's files without writing to the install
	static void LinkWorkshopMaps(string game, string profile) {
		var from = Path.Combine(game, "portal2", "maps", "workshop");
		if (!Directory.Exists(from)) return;
		foreach (var src in Directory.GetFiles(from, "*", SearchOption.AllDirectories)) {
			var dst = Path.Combine(profile, "maps", "workshop", src.Substring(from.Length + 1));
			Directory.CreateDirectory(Path.GetDirectoryName(dst));
			if (!CreateHardLink(dst, src, IntPtr.Zero)) return;
		}
	}

	// without the sound cache a fresh profile rebuilds it at startup (thousands of files, minutes
	// with two games starting at once). a copy, not a link: the game may write it back.
	static void CopySoundCache(string game, string profile) {
		var from = Path.Combine(game, "portal2", "maps", "soundcache", "_master.cache");
		if (!File.Exists(from)) return;
		var dst = Path.Combine(profile, "maps", "soundcache", "_master.cache");
		Directory.CreateDirectory(Path.GetDirectoryName(dst));
		File.Copy(from, dst, true);
	}

	// the coop items' list. the game reads it only from its own folder, which is the profile here.
	// without it an item the player wears has no class, and the game crashes once Steam has sent
	// the player's items and a coop level starts.
	static void CopyItems(string game, string profile) {
		var from = Path.Combine(game, "portal2_dlc1", "scripts", "items", "items_game.txt");
		if (!File.Exists(from)) return;
		var dst = Path.Combine(profile, "scripts", "items", "items_game.txt");
		Directory.CreateDirectory(Path.GetDirectoryName(dst));
		File.Copy(from, dst, true);
	}

	static void CopyProfileFiles(string from, string profile) {
		if (!Directory.Exists(from)) throw new DirectoryNotFoundException("no profile files in " + from);
		foreach (var src in Directory.GetFiles(from, "*", SearchOption.AllDirectories)) {
			var dst = Path.Combine(profile, src.Substring(from.Length).TrimStart('\\', '/'));
			Directory.CreateDirectory(Path.GetDirectoryName(dst));
			File.Copy(src, dst, true);
		}
	}

	static string ConfigPath(string profile) { return Path.Combine(profile, "cfg", "config.cfg"); }

	// a job's folder; the game's files stay locked for a moment after it exits
	static bool Delete(string dir) {
		for (int attempt = 0; attempt < 40; attempt++) {
			try {
				// the profile's read-only config.cfg (Launch); only that file, as the
				// workshop maps are hard links to the install's own files
				string config = ConfigPath(Path.Combine(dir, "portal2"));
				if (File.Exists(config)) File.SetAttributes(config, FileAttributes.Normal);
				if (Directory.Exists(dir)) Directory.Delete(dir, true);
				return true;
			} catch (IOException) {
			} catch (UnauthorizedAccessException) {
			}
			Thread.Sleep(250);
		}
		return false;
	}
}

static class Child {
	[StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
	struct StartupInfo {
		public int cb;
		public string reserved, desktop, title;
		public int x, y, width, height, xChars, yChars, fillAttribute, flags;
		public short showWindow, reserved2;
		public IntPtr reserved3, stdInput, stdOutput, stdError;
	}

	[StructLayout(LayoutKind.Sequential)]
	struct ProcessInformation { public IntPtr process, thread; public int processId, threadId; }

	[DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
	static extern bool CreateProcess(string application, StringBuilder commandLine, IntPtr processAttributes, IntPtr threadAttributes,
		bool inheritHandles, int creationFlags, IntPtr environment, string currentDirectory, ref StartupInfo startupInfo, out ProcessInformation info);
	[DllImport("kernel32.dll")] static extern bool CloseHandle(IntPtr handle);
	[DllImport("advapi32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
	static extern bool CreateProcessAsUser(IntPtr token, string application, StringBuilder commandLine, IntPtr processAttributes, IntPtr threadAttributes,
		bool inheritHandles, int creationFlags, IntPtr environment, string currentDirectory, ref StartupInfo startupInfo, out ProcessInformation info);
	[DllImport("advapi32.dll", SetLastError = true)] static extern bool SaferCreateLevel(int scope, int level, int openFlags, out IntPtr levelHandle, IntPtr reserved);
	[DllImport("advapi32.dll", SetLastError = true)] static extern bool SaferComputeTokenFromLevel(IntPtr levelHandle, IntPtr inToken, out IntPtr outToken, int flags, IntPtr reserved);
	[DllImport("advapi32.dll")] static extern bool SaferCloseLevel(IntPtr levelHandle);
	[DllImport("advapi32.dll", SetLastError = true)] static extern bool ConvertStringSidToSid(string sid, out IntPtr sidPointer);
	[DllImport("advapi32.dll", SetLastError = true)] static extern bool SetTokenInformation(IntPtr token, int infoClass, IntPtr info, int size);
	[DllImport("kernel32.dll")] static extern IntPtr LocalFree(IntPtr memory);
	const int SAFER_SCOPEID_USER = 2, SAFER_LEVELID_NORMALUSER = 0x20000, SAFER_LEVEL_OPEN = 1, TokenIntegrityLevel = 25, SE_GROUP_INTEGRITY = 0x20;

	// P2SR_TEST_UNELEVATED=1 from an elevated shell: the game gets a normal
	// user's token at medium integrity, as a player's game usually has: the
	// client's Vulkan layer (#1177) then loads through the loader's
	// variables, not straight under DXVK as in an elevated game (#1201).
	// Zero otherwise.
	static IntPtr UnelevatedToken() {
		if (Environment.GetEnvironmentVariable("P2SR_TEST_UNELEVATED") != "1") return IntPtr.Zero;
		IntPtr level, token, sid;
		if (!SaferCreateLevel(SAFER_SCOPEID_USER, SAFER_LEVELID_NORMALUSER, SAFER_LEVEL_OPEN, out level, IntPtr.Zero)) throw new Win32Exception();
		try {
			if (!SaferComputeTokenFromLevel(level, IntPtr.Zero, out token, 0, IntPtr.Zero)) throw new Win32Exception();
		} finally { SaferCloseLevel(level); }
		if (!ConvertStringSidToSid("S-1-16-8192", out sid)) throw new Win32Exception();
		// TOKEN_MANDATORY_LABEL: a SID_AND_ATTRIBUTES.
		IntPtr label = Marshal.AllocHGlobal(IntPtr.Size * 2);
		try {
			Marshal.WriteIntPtr(label, 0, sid);
			Marshal.WriteInt32(label, IntPtr.Size, SE_GROUP_INTEGRITY);
			if (!SetTokenInformation(token, TokenIntegrityLevel, label, IntPtr.Size * 2)) throw new Win32Exception();
		} finally { Marshal.FreeHGlobal(label); LocalFree(sid); }
		return token;
	}

	const int STARTF_USESHOWWINDOW = 1;
	const short SW_SHOWNORMAL = 1, SW_SHOWNOACTIVATE = 4;

	[DllImport("gdi32.dll")] static extern int D3DKMTSetProcessSchedulingPriorityClass(IntPtr process, int priority);
	[DllImport("kernel32.dll")] static extern bool SetProcessInformation(IntPtr process, int infoClass, ref int info, int size);
	const int D3DKMT_SCHEDULINGPRIORITYCLASS_BELOW_NORMAL = 1, ProcessMemoryPriority = 0, MEMORY_PRIORITY_LOW = 2;

	// its memory is the first to go to disk when memory runs short
	public static void LowerMemoryPriority(Process game) {
		int memory = MEMORY_PRIORITY_LOW;
		SetProcessInformation(game.Handle, ProcessMemoryPriority, ref memory, sizeof(int));
	}

	// the player's game comes first on the GPU too. Windows takes a GPU priority only once the process has a
	// device, so this keeps trying for the first minute; returns whether it took.
	public static bool LowerGpuPriority(Process game) {
		var until = DateTime.Now + TimeSpan.FromSeconds(60);
		while (DateTime.Now < until) {
			try {
				if (game.HasExited) return false;
				if (D3DKMTSetProcessSchedulingPriorityClass(game.Handle, D3DKMT_SCHEDULINGPRIORITYCLASS_BELOW_NORMAL) == 0) return true;
			} catch (InvalidOperationException) { return false; }
			Thread.Sleep(250);
		}
		return false;
	}
	const int CREATE_NO_WINDOW = 0x08000000, CREATE_UNICODE_ENVIRONMENT = 0x400, NORMAL_PRIORITY_CLASS = 0x20, BELOW_NORMAL_PRIORITY_CLASS = 0x4000;

	[DllImport("user32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
	static extern IntPtr CreateDesktopW(string name, IntPtr device, IntPtr mode, int flags, uint access, IntPtr attributes);
	[DllImport("user32.dll", EntryPoint = "CloseDesktop")] static extern bool CloseDesktopHandle(IntPtr desktop);
	const uint GENERIC_ALL = 0x10000000;

	[DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)] static extern IntPtr CreateJobObject(IntPtr attributes, string name);
	[DllImport("kernel32.dll", SetLastError = true)] static extern bool SetInformationJobObject(IntPtr job, int infoClass, IntPtr info, int size);
	[DllImport("kernel32.dll", SetLastError = true)] static extern bool AssignProcessToJobObject(IntPtr job, IntPtr process);
	const int JobObjectExtendedLimitInformation = 9, JOB_OBJECT_LIMIT_SILENT_BREAKAWAY_OK = 0x1000, JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE = 0x2000;

	// a job this script's process holds the only handle of: Windows ends the
	// games in it when the script ends for any reason, a kill included. What a
	// game starts itself (Steam) stays out of it.
	static readonly IntPtr EndsWithScript = CreateEndingJob();
	static IntPtr CreateEndingJob() {
		IntPtr job = CreateJobObject(IntPtr.Zero, null);
		if (job == IntPtr.Zero) throw new Win32Exception();
		int size = IntPtr.Size == 8 ? 144 : 112;  // JOBOBJECT_EXTENDED_LIMIT_INFORMATION, LimitFlags at 16
		IntPtr info = Marshal.AllocHGlobal(size);
		try {
			Marshal.Copy(new byte[size], 0, info, size);
			Marshal.WriteInt32(info, 16, JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_SILENT_BREAKAWAY_OK);
			if (!SetInformationJobObject(job, JobObjectExtendedLimitInformation, info, size)) throw new Win32Exception();
		} finally { Marshal.FreeHGlobal(info); }
		return job;
	}

	public static void EndWithScript(Process game) {
		if (!AssignProcessToJobObject(EndsWithScript, game.Handle) && !game.HasExited) throw new Win32Exception();
	}

	// a desktop in this window station that nobody switches to.
	public static IntPtr CreateDesktop(string name) {
		IntPtr desktop = CreateDesktopW(name, IntPtr.Zero, IntPtr.Zero, 0, GENERIC_ALL, IntPtr.Zero);
		if (desktop == IntPtr.Zero) throw new Win32Exception();
		return desktop;
	}

	public static void CloseDesktop(IntPtr desktop) { if (desktop != IntPtr.Zero) CloseDesktopHandle(desktop); }

	// desktop: null for the player's desktop with the focus calls blocked
	// (none are with fullSpeed), or the name of a desktop from CreateDesktop,
	// where nothing needs blocking.
	public static Process Start(string exe, string args, string workingDir, string desktop, bool fullSpeed, out bool focusBlocked) {
		bool blocks = desktop == null && !fullSpeed;
		var si = new StartupInfo { cb = Marshal.SizeOf(typeof(StartupInfo)), desktop = desktop, flags = STARTF_USESHOWWINDOW, showWindow = fullSpeed ? SW_SHOWNORMAL : SW_SHOWNOACTIVATE };
		var env = new StringBuilder();
		string dxvkLog = null;
		foreach (System.Collections.DictionaryEntry e in Environment.GetEnvironmentVariables()) {
			string key = (string)e.Key;
			if (string.Equals(key, "DXVK_LOG_PATH", StringComparison.OrdinalIgnoreCase)) dxvkLog = (string)e.Value;
			if (string.Equals(key, "VPROJECT", StringComparison.OrdinalIgnoreCase) || string.Equals(key, "DXVK_LOG_PATH", StringComparison.OrdinalIgnoreCase)) continue;
			env.Append(key).Append('=').Append(e.Value).Append('\0');
		}
		// DXVK would write its log (portal2_d3d9.log) into the game folder, the working directory,
		// unless the caller names a folder (scripts/game_test.ps1: the run's logs/).
		env.Append("DXVK_LOG_PATH=").Append(string.IsNullOrEmpty(dxvkLog) ? "none" : dxvkLog).Append('\0');
		env.Append("VPROJECT=").Append(workingDir).Append('\0').Append('\0');
		IntPtr block = Marshal.StringToHGlobalUni(env.ToString());
		IntPtr token = UnelevatedToken();
		try {
			ProcessInformation pi;
			int flags = CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT | (fullSpeed ? NORMAL_PRIORITY_CLASS : BELOW_NORMAL_PRIORITY_CLASS) | (blocks ? NoFocus.DEBUG_ONLY_THIS_PROCESS : 0);
			bool started = token != IntPtr.Zero
				? CreateProcessAsUser(token, exe, new StringBuilder("\"" + exe + "\" " + args), IntPtr.Zero, IntPtr.Zero, false, flags, block, workingDir, ref si, out pi)
				: CreateProcess(exe, new StringBuilder("\"" + exe + "\" " + args), IntPtr.Zero, IntPtr.Zero, false, flags, block, workingDir, ref si, out pi);
			if (!started)
				throw new Win32Exception();
			focusBlocked = blocks && NoFocus.PatchAndDetach(pi.process, pi.processId);
			try {
				var proc = Process.GetProcessById(pi.processId);
				IntPtr keep = proc.Handle; // opened now, so the exit code can be read later
				return proc;
			} finally { CloseHandle(pi.thread); CloseHandle(pi.process); }
		} finally {
			Marshal.FreeHGlobal(block);
			if (token != IntPtr.Zero) CloseHandle(token);
		}
	}

	const int GWL_USERDATA = -21;
	const uint SourceHelperTag = 0xFEEDDEAD;
	delegate bool EnumWindowsProc(IntPtr hwnd, IntPtr lParam);
	[DllImport("user32.dll")] static extern bool EnumWindows(EnumWindowsProc callback, IntPtr lParam);
	[DllImport("user32.dll")] static extern bool EnumChildWindows(IntPtr parent, EnumWindowsProc callback, IntPtr lParam);
	[DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr hwnd, out uint processId);
	[DllImport("user32.dll", EntryPoint = "GetWindowLongW")] static extern int GetWindowLong(IntPtr hwnd, int index);
	[DllImport("user32.dll", EntryPoint = "SetWindowLongW")] static extern int SetWindowLong(IntPtr hwnd, int index, int value);

	[DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr hwnd);
	[DllImport("user32.dll")] static extern IntPtr GetForegroundWindow();

	// the player's game finds the test game's helper window when it creates its own device and waits on it: untag it.
	// The same pass watches the player's desktop (this process's): a visible window of the game there, or the
	// foreground, is an intrusion, and the game is ended (GameLauncher.Intrude). On a desktop of its own the game has
	// no window here at all.
	public static void UntagHelperUntilExit(Process game, Action<string> intrusion) {
		EnumWindowsProc untag = (child, _) => {
			if (unchecked((uint)GetWindowLong(child, GWL_USERDATA)) == SourceHelperTag) SetWindowLong(child, GWL_USERDATA, 0);
			return true;
		};
		EnumWindowsProc topLevel = (hwnd, _) => {
			uint pid;
			GetWindowThreadProcessId(hwnd, out pid);
			if (pid == game.Id) {
				if (IsWindowVisible(hwnd)) intrusion("a window of the test game became visible on your desktop");
				untag(hwnd, IntPtr.Zero);
				EnumChildWindows(hwnd, untag, IntPtr.Zero);
			}
			return true;
		};
		try {
			while (!game.HasExited) {
				EnumWindows(topLevel, IntPtr.Zero);
				uint foreground;
				GetWindowThreadProcessId(GetForegroundWindow(), out foreground);
				if (foreground == game.Id) intrusion("the test game took the foreground on your desktop");
				Thread.Sleep(100);
			}
		} catch (InvalidOperationException) { }
		GC.KeepAlive(untag);
		GC.KeepAlive(topLevel);
	}
}

static class NoFocus {
	public const int DEBUG_ONLY_THIS_PROCESS = 0x2;
	const int EXCEPTION_DEBUG_EVENT = 1, CREATE_PROCESS_DEBUG_EVENT = 3, EXIT_PROCESS_DEBUG_EVENT = 5, LOAD_DLL_DEBUG_EVENT = 6;
	const uint DBG_CONTINUE = 0x00010002, DBG_EXCEPTION_NOT_HANDLED = 0x80010001;
	const uint STATUS_BREAKPOINT = 0x80000003, STATUS_WX86_BREAKPOINT = 0x4000001F, PAGE_EXECUTE_READWRITE = 0x40;

	static readonly string[] Blocked = {
		"SetForegroundWindow", "BringWindowToTop", "ShowWindow", "SetWindowPos",
		"ChangeDisplaySettingsA", "ChangeDisplaySettingsW", "ChangeDisplaySettingsExA", "ChangeDisplaySettingsExW",
		"EnumWindows",
	};
	static readonly int[] ArgumentBytes = { 4, 4, 8, 28, 8, 8, 20, 20, 8 };

	[DllImport("kernel32.dll", SetLastError = true)] static extern bool WaitForDebugEvent(IntPtr debugEvent, uint milliseconds);
	[DllImport("kernel32.dll", SetLastError = true)] static extern bool ContinueDebugEvent(int processId, int threadId, uint status);
	[DllImport("kernel32.dll", SetLastError = true)] static extern bool DebugActiveProcessStop(int processId);
	[DllImport("kernel32.dll")] static extern bool DebugSetProcessKillOnExit(bool kill);
	[DllImport("kernel32.dll", SetLastError = true)] static extern bool ReadProcessMemory(IntPtr process, IntPtr address, byte[] buffer, int size, out IntPtr read);
	[DllImport("kernel32.dll", SetLastError = true)] static extern bool WriteProcessMemory(IntPtr process, IntPtr address, byte[] buffer, int size, out IntPtr written);
	[DllImport("kernel32.dll", SetLastError = true)] static extern bool VirtualProtectEx(IntPtr process, IntPtr address, IntPtr size, uint protect, out uint old);
	[DllImport("kernel32.dll")] static extern bool FlushInstructionCache(IntPtr process, IntPtr address, IntPtr size);
	[DllImport("kernel32.dll")] static extern bool CloseHandle(IntPtr handle);
	[DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)] static extern int GetFinalPathNameByHandle(IntPtr file, StringBuilder path, int size, int flags);

	// SetWindowPos(hwnd, insertAfter, x, y, cx, cy, flags) still sizes the window, but never shows, activates or raises
	// it: single-player maps draw only the HUD into a window that was never sized (black renders). user32's
	// SetWindowPos becomes "mov eax, [esp+28]; and eax, ~SWP_SHOWWINDOW; or eax, SWP_NOZORDER | SWP_NOACTIVATE;
	// mov [esp+28], eax; jmp NtUserSetWindowPos" (win32u's system call stub; same arguments, returns to the caller).
	// The technique is Portal 2 Demo Splicer's (src/NoFocus.cs, 7457e58).
	const byte SWP_NOZORDER = 0x04, SWP_NOACTIVATE = 0x10, SWP_SHOWWINDOW = 0x40;
	static byte[] FilteredSetWindowPos(long at, long target) {
		var code = new byte[] {
			0x8B, 0x44, 0x24, 0x1C,
			0x83, 0xE0, unchecked((byte)~SWP_SHOWWINDOW),
			0x83, 0xC8, SWP_NOZORDER | SWP_NOACTIVATE,
			0x89, 0x44, 0x24, 0x1C,
			0xE9, 0, 0, 0, 0,
		};
		BitConverter.GetBytes((int)(target - (at + code.Length))).CopyTo(code, code.Length - 4);
		return code;
	}

	// debug the new process only until its user32.dll is patched and, once win32u.dll (which user32 imports) is
	// mapped, SetWindowPos filtered; both come before the WOW64 loader's breakpoint, before any game code runs
	public static bool PatchAndDetach(IntPtr process, int processId) {
		int union = IntPtr.Size == 8 ? 16 : 12;
		IntPtr ev = Marshal.AllocHGlobal(512);
		bool patched = false, filtered = false, loaded = false, exited = false;
		long user32 = 0;
		var until = DateTime.Now + TimeSpan.FromSeconds(15);
		try {
			while (!(patched && (filtered || loaded)) && !exited && DateTime.Now < until) {
				if (!WaitForDebugEvent(ev, 200)) continue;
				int code = Marshal.ReadInt32(ev, 0), tid = Marshal.ReadInt32(ev, 8);
				uint status = DBG_CONTINUE;
				if (code == CREATE_PROCESS_DEBUG_EVENT) {
					CloseFile(Marshal.ReadIntPtr(ev, union));
				} else if (code == LOAD_DLL_DEBUG_EVENT) {
					IntPtr file = Marshal.ReadIntPtr(ev, union), dllBase = Marshal.ReadIntPtr(ev, union + IntPtr.Size);
					string dll = DllName(file);
					if (dll == "user32.dll" && user32 == 0) {
						try { patched = Patch(process, dllBase); user32 = dllBase.ToInt64(); } catch (Win32Exception) { until = DateTime.MinValue; }
					} else if (dll == "win32u.dll" && patched && Is32Bit(process, dllBase)) { // the game's, not WOW64's own
						try { filtered = FilterSetWindowPos(process, user32, dllBase.ToInt64()); } catch (Win32Exception) { filtered = false; }
					}
					CloseFile(file);
				} else if (code == EXCEPTION_DEBUG_EVENT) {
					uint exception = (uint)Marshal.ReadInt32(ev, union);
					if (exception != STATUS_BREAKPOINT && exception != STATUS_WX86_BREAKPOINT) status = DBG_EXCEPTION_NOT_HANDLED;
					if (exception == STATUS_WX86_BREAKPOINT) loaded = true;
				} else if (code == EXIT_PROCESS_DEBUG_EVENT) {
					exited = true;
				}
				ContinueDebugEvent(processId, tid, status);
			}
		} finally {
			Marshal.FreeHGlobal(ev);
			if (!exited) {
				DebugSetProcessKillOnExit(false);
				DebugActiveProcessStop(processId);
			}
		}
		return patched;
	}

	static void CloseFile(IntPtr file) { if (file != IntPtr.Zero) CloseHandle(file); }

	// "user32.dll" for a dll's file handle (lower case), or null
	static string DllName(IntPtr file) {
		if (file == IntPtr.Zero) return null;
		var path = new StringBuilder(1024);
		if (GetFinalPathNameByHandle(file, path, path.Capacity, 0) == 0) return null;
		string p = path.ToString();
		return p.Substring(p.LastIndexOf('\\') + 1).ToLowerInvariant();
	}

	static bool Is32Bit(IntPtr process, IntPtr dllBase) {
		long b = dllBase.ToInt64();
		return ReadUShort(process, b + ReadInt(process, b + 0x3C) + 24) == 0x10B; // optional header magic
	}

	// the addresses of the named exports of the dll loaded at dllBase (0 for one it doesn't export)
	static long[] FindExports(IntPtr process, long b, string[] wanted) {
		int pe = ReadInt(process, b + 0x3C);
		bool pe32 = ReadUShort(process, b + pe + 24) == 0x10B;
		long exports = b + ReadInt(process, b + pe + 24 + (pe32 ? 96 : 112));
		int names = ReadInt(process, exports + 24);
		long functionsAt = b + ReadInt(process, exports + 28), namesAt = b + ReadInt(process, exports + 32), ordinalsAt = b + ReadInt(process, exports + 36);
		var found = new long[wanted.Length];
		for (int i = 0, done = 0; i < names && done < wanted.Length; i++) {
			int which = Array.IndexOf(wanted, ReadString(process, b + ReadInt(process, namesAt + 4 * i)));
			if (which < 0) continue;
			found[which] = b + ReadInt(process, functionsAt + 4 * ReadUShort(process, ordinalsAt + 2 * i));
			done++;
		}
		return found;
	}

	static void Write(IntPtr process, long at, byte[] code) {
		var address = new IntPtr(at);
		uint old;
		if (!VirtualProtectEx(process, address, (IntPtr)code.Length, PAGE_EXECUTE_READWRITE, out old)) throw new Win32Exception();
		IntPtr written;
		bool ok = WriteProcessMemory(process, address, code, code.Length, out written);
		VirtualProtectEx(process, address, (IntPtr)code.Length, old, out old);
		if (!ok) throw new Win32Exception();
		FlushInstructionCache(process, address, (IntPtr)code.Length);
	}

	// each blocked function returns FALSE at once: xor eax, eax; ret N
	static bool Patch(IntPtr process, IntPtr dllBase) {
		var at = FindExports(process, dllBase.ToInt64(), Blocked);
		if (Array.IndexOf(at, 0L) >= 0) return false;
		for (int i = 0; i < Blocked.Length; i++) Write(process, at[i], new byte[] { 0x33, 0xC0, 0xC2, (byte)ArgumentBytes[i], 0x00 });
		return true;
	}

	// user32's SetWindowPos (patched to do nothing) becomes the filter in front of win32u's NtUserSetWindowPos
	static bool FilterSetWindowPos(IntPtr process, long user32, long win32u) {
		long at = FindExports(process, user32, new[] { "SetWindowPos" })[0];
		long target = FindExports(process, win32u, new[] { "NtUserSetWindowPos" })[0];
		if (at == 0 || target == 0) return false;
		Write(process, at, FilteredSetWindowPos(at, target));
		return true;
	}

	static byte[] Read(IntPtr process, long at, int n) {
		var buf = new byte[n];
		IntPtr read;
		if (!ReadProcessMemory(process, new IntPtr(at), buf, n, out read)) throw new Win32Exception();
		return buf;
	}
	static int ReadInt(IntPtr process, long at) { return BitConverter.ToInt32(Read(process, at, 4), 0); }
	static int ReadUShort(IntPtr process, long at) { return BitConverter.ToUInt16(Read(process, at, 2), 0); }
	static string ReadString(IntPtr process, long at) {
		var buf = Read(process, at, 32);
		int n = Array.IndexOf(buf, (byte)0);
		return Encoding.ASCII.GetString(buf, 0, n < 0 ? buf.Length : n);
	}
}

static class Audio {
	[ComImport, Guid("BCDE0395-E52F-467C-8E3D-C4579291692E")] class MMDeviceEnumerator { }

	[Guid("A95664D2-9614-4F35-A746-DE8DB63617E6"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
	interface IMMDeviceEnumerator {
		int EnumAudioEndpoints(int dataFlow, int mask, out IntPtr devices);
		int GetDefaultAudioEndpoint(int dataFlow, int role, out IMMDevice device);
	}

	[Guid("D666063F-1587-4E43-81F1-B948E807363F"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
	interface IMMDevice {
		int Activate(ref Guid iid, int clsCtx, IntPtr activationParams, [MarshalAs(UnmanagedType.IUnknown)] out object iface);
	}

	[Guid("77AA99A0-1BD6-484F-8BC7-2C654C9A9B6F"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
	interface IAudioSessionManager2 {
		int GetAudioSessionControl(IntPtr guid, int flags, out IntPtr ctl);
		int GetSimpleAudioVolume(IntPtr guid, int flags, out IntPtr vol);
		int GetSessionEnumerator(out IAudioSessionEnumerator e);
	}

	[Guid("E2F5BB11-0570-40CA-ACDD-3AA01277DEE8"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
	interface IAudioSessionEnumerator {
		int GetCount(out int count);
		int GetSession(int index, out IAudioSessionControl2 session);
	}

	[Guid("BFB7FF88-7239-4FC9-8FA2-07C950BE9C6D"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
	interface IAudioSessionControl2 {
		int GetState(out int state);
		int GetDisplayName(out IntPtr name);
		int SetDisplayName(IntPtr name, IntPtr ctx);
		int GetIconPath(out IntPtr path);
		int SetIconPath(IntPtr path, IntPtr ctx);
		int GetGroupingParam(out Guid g);
		int SetGroupingParam(ref Guid g, IntPtr ctx);
		int RegisterAudioSessionNotification(IntPtr n);
		int UnregisterAudioSessionNotification(IntPtr n);
		int GetSessionIdentifier(out IntPtr id);
		int GetSessionInstanceIdentifier(out IntPtr id);
		int GetProcessId(out uint pid);
	}

	[Guid("87CE5498-68D6-44E5-9215-6DA47EF883D8"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
	interface ISimpleAudioVolume {
		int SetMasterVolume(float level, ref Guid ctx);
		int GetMasterVolume(out float level);
		int SetMute(bool mute, ref Guid ctx);
		int GetMute(out bool mute);
	}

	// the game opens its audio session a few seconds in
	public static void MuteWhenReady(Process p) {
		var until = DateTime.Now.AddMinutes(2);
		while (DateTime.Now < until) {
			try { if (p.HasExited) return; } catch (InvalidOperationException) { return; }
			try { if (SetMute((uint)p.Id, true)) return; }
			catch (COMException) { } catch (InvalidCastException) { }
			Thread.Sleep(100);
		}
	}

	// "muted", "unmuted" or "no session": read only, for checking a game this tool didn't start
	public static string MuteState(uint pid) {
		var en = (IMMDeviceEnumerator)new MMDeviceEnumerator();
		IMMDevice dev;
		if (en.GetDefaultAudioEndpoint(0, 1, out dev) != 0) return "no device";
		Guid iid = typeof(IAudioSessionManager2).GUID;
		object o;
		if (dev.Activate(ref iid, 23, IntPtr.Zero, out o) != 0) return "no device";
		IAudioSessionEnumerator sessions;
		((IAudioSessionManager2)o).GetSessionEnumerator(out sessions);
		int n;
		sessions.GetCount(out n);
		for (int i = 0; i < n; i++) {
			IAudioSessionControl2 s;
			sessions.GetSession(i, out s);
			uint p;
			s.GetProcessId(out p);
			if (p != pid) continue;
			bool muted;
			((ISimpleAudioVolume)s).GetMute(out muted);
			return muted ? "muted" : "unmuted";
		}
		return "no session";
	}

	public static bool SetMute(uint pid, bool mute) {
		var en = (IMMDeviceEnumerator)new MMDeviceEnumerator();
		IMMDevice dev;
		if (en.GetDefaultAudioEndpoint(0, 1, out dev) != 0) return false;
		Guid iid = typeof(IAudioSessionManager2).GUID;
		object o;
		if (dev.Activate(ref iid, 23, IntPtr.Zero, out o) != 0) return false;
		IAudioSessionEnumerator sessions;
		((IAudioSessionManager2)o).GetSessionEnumerator(out sessions);
		int n;
		sessions.GetCount(out n);
		bool done = false;
		for (int i = 0; i < n; i++) {
			IAudioSessionControl2 s;
			sessions.GetSession(i, out s);
			uint p;
			s.GetProcessId(out p);
			if (p != pid) continue;
			Guid g = Guid.Empty;
			((ISimpleAudioVolume)s).SetMute(mute, ref g);
			done = true;
		}
		return done;
	}
}
