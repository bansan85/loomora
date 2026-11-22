// The --ui-test argument: `--ui-test <scenario.json> [--workdir <dir>] [--report <file>]`, and the
// test of the interactive desktop. The mode is exclusive with the probe modes.
using System;
using System.IO;
using System.Runtime.InteropServices;

namespace Loomora.WinUI.UiTest;

internal static partial class UiTestOptions
{
    private const string UsageText =
        "usage: Loomora.WinUI.exe --ui-test <scenario.json> [--workdir <dir>] [--report <file>]";

    // Test switch: makes the desktop test report "no interactive desktop" (used to run the skip
    // path on a host that has one). Any non-empty value.
    internal const string NoDesktopVariable = "LOOMORA_UI_TEST_NO_DESKTOP";

    private const uint UoiFlags = 1;
    private const uint WsfVisible = 1;

    [StructLayout(LayoutKind.Sequential)]
    private struct UserObjectFlags
    {
        public int Inherit;
        public int Reserved;
        public uint Flags;
    }

    [LibraryImport("user32.dll", SetLastError = true)]
    private static partial nint GetProcessWindowStation();

    [LibraryImport("user32.dll", EntryPoint = "GetUserObjectInformationW", SetLastError = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static partial bool GetUserObjectInformation(nint handle, uint index, out UserObjectFlags info,
                                                         uint length, out uint needed);

    internal static bool Enabled { get; private set; }
    internal static bool BadUsage { get; private set; }
    internal static string ScenarioPath { get; private set; } = string.Empty;
    internal static string? WorkDirectory { get; private set; }
    internal static string? ReportPath { get; private set; }

    internal static string Usage => UsageText;

    // The scenario name used before the file is read (the SKIP line of a host without a desktop).
    internal static string ScenarioName => Path.GetFileNameWithoutExtension(ScenarioPath);

    internal static void Parse(string[] args)
    {
        bool sawOther = false;
        for (int i = 0; i < args.Length; i++)
        {
            switch (args[i])
            {
                case "--ui-test":
                    if (Enabled || i + 1 >= args.Length)
                        BadUsage = true;
                    else
                        ScenarioPath = args[++i];
                    Enabled = true;
                    break;
                case "--workdir":
                    if (WorkDirectory != null || i + 1 >= args.Length)
                        BadUsage = true;
                    else
                        WorkDirectory = args[++i];
                    break;
                case "--report":
                    if (ReportPath != null || i + 1 >= args.Length)
                        BadUsage = true;
                    else
                        ReportPath = args[++i];
                    break;
                default:
                    sawOther = true; // a probe option, or an unknown one: both are refused below
                    break;
            }
        }
        if (!Enabled)
        {
            // --workdir and --report only belong to this mode.
            BadUsage = WorkDirectory != null || ReportPath != null;
            return;
        }
        if (sawOther || ScenarioPath.Length == 0)
            BadUsage = true;
    }

    // True when the process runs in a window station that is shown to a user (a service, or an
    // account that is not logged on, has none). A desktop that is locked still counts.
    internal static bool HasInteractiveDesktop()
    {
        if (!string.IsNullOrEmpty(Environment.GetEnvironmentVariable(NoDesktopVariable)))
            return false;
        if (!Environment.UserInteractive)
            return false;
        nint station = GetProcessWindowStation();
        if (station == 0)
            return false;
        if (!GetUserObjectInformation(station, UoiFlags, out UserObjectFlags info,
                                      (uint)Marshal.SizeOf<UserObjectFlags>(), out _))
            return false;
        return (info.Flags & WsfVisible) != 0;
    }
}
