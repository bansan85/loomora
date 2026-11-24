// The --ui-test argument: `--ui-test <scenario.json> [--workdir <dir>] [--report <file>]`, and the
// test of the interactive desktop. The mode is exclusive with the probe modes.
using System;
using System.IO;
using System.Runtime.InteropServices;

namespace Loomora.WinUI.UiTest;

internal static partial class UiTestOptions
{
    private const string UsageText =
        "usage: Loomora.WinUI.exe --ui-test <scenario.json> [--workdir <dir>] [--report <file>] " +
        "[--repo <dir>] [--fixtures <dir>]";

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

    // The repository root (tools/gen_field_matrix.py is run from there) and the folder of the
    // fixtures the scenarios list in `files`. Derived from the scenario file when not given.
    internal static string? RepositoryPath { get; private set; }
    internal static string? FixturesPath { get; private set; }

    // Internal: the supervisor starts the application as a child that runs the steps from
    // `SegmentFirst` (1-based) to the end and talks to its parent over standard input and output.
    internal static int SegmentFirst { get; private set; }
    internal static int ParentProcessId { get; private set; }
    internal static bool IsSegment => SegmentFirst > 0;

    // Internal: the first window of a run is the single instance of the run (its application data folder gives
    // the key, Program.cs), so that a `launch` step reaches it. The window of a second_window step is not.
    internal static bool SingleInstance { get; private set; }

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
                case "--repo":
                    if (RepositoryPath != null || i + 1 >= args.Length)
                        BadUsage = true;
                    else
                        RepositoryPath = args[++i];
                    break;
                case "--fixtures":
                    if (FixturesPath != null || i + 1 >= args.Length)
                        BadUsage = true;
                    else
                        FixturesPath = args[++i];
                    break;
#if LOOMORA_UI_TEST_DOUBLE
                case LossyDouble.Option:
                    if (LossyDouble.Field != null || i + 1 >= args.Length || !LossyDouble.IsKnown(args[i + 1]))
                    {
                        BadUsage = true;
                        i++;
                    }
                    else
                        LossyDouble.Field = args[++i];
                    break;
#endif
                case "--ui-segment":
                    if (SegmentFirst != 0 || i + 1 >= args.Length ||
                        !int.TryParse(args[++i], out int first) || first < 1)
                        BadUsage = true;
                    else
                        SegmentFirst = first;
                    break;
                case "--ui-single":
                    SingleInstance = true;
                    break;
                case "--ui-parent":
                    if (ParentProcessId != 0 || i + 1 >= args.Length ||
                        !int.TryParse(args[++i], out int parent) || parent < 1)
                        BadUsage = true;
                    else
                        ParentProcessId = parent;
                    break;
                default:
                    sawOther = true; // a probe option, or an unknown one: both are refused below
                    break;
            }
        }
        if (!Enabled)
        {
            // --workdir, --report and the other options only belong to this mode.
            BadUsage = WorkDirectory != null || ReportPath != null || RepositoryPath != null ||
                       FixturesPath != null || SegmentFirst != 0 || ParentProcessId != 0 || SingleInstance;
#if LOOMORA_UI_TEST_DOUBLE
            BadUsage |= LossyDouble.Field != null;
#endif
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
