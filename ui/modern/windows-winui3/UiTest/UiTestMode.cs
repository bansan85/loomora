// The --ui-test mode: checks done before the Windows App Runtime is started (the scenario file,
// the interactive desktop), then the application that runs the scenario on a real main window
// and ends the process with the exit status of contracts/ui-test-mode.md.
using System;
using System.IO;
using System.Threading;
using System.Threading.Tasks;
using Microsoft.UI.Dispatching;
using Microsoft.UI.Xaml;

namespace Loomora.WinUI.UiTest;

internal static class UiTestMode
{
    internal const int StatusUsageOrNoDesktop = 2;
    private const int Continue = -1;

    private static ScenarioRunner.Loaded? _scenario;
    private static ResultLines _lines = new ResultLines(null);

    internal static ScenarioRunner.Loaded? Scenario => _scenario;
    internal static ResultLines Lines => _lines;

    // Before any window: returns the exit status to end with, or -1 to go on. A scenario that cannot
    // be read is a usage error (2); a host without an interactive desktop prints the SKIP line and
    // the summary and gives 2 as well (verify.py reports it as a skip with the reason).
    internal static int Prepare()
    {
        if (!File.Exists(UiTestOptions.ScenarioPath))
        {
            Console.Error.WriteLine("loomora: the scenario file " + UiTestOptions.ScenarioPath + " does not exist");
            return StatusUsageOrNoDesktop;
        }
        _lines = new ResultLines(UiTestOptions.ReportPath);
        if (!UiTestOptions.HasInteractiveDesktop())
        {
            _lines.Skip(UiTestOptions.ScenarioName, "desktop",
                        "no interactive desktop: the UI tests need a logged-on session with a visible window station");
            _lines.Summary();
            return StatusUsageOrNoDesktop;
        }
        _scenario = ScenarioRunner.Load(UiTestOptions.ScenarioPath, out string error);
        if (_scenario == null)
        {
            Console.Error.WriteLine("loomora: " + error);
            return StatusUsageOrNoDesktop;
        }
        return Continue;
    }

    // The work directory: the one given, or a new private one under the temporary folder (named
    // after the supervisor process; the supervisor passes it to the application processes).
    internal static string WorkDirectory()
    {
        if (UiTestOptions.WorkDirectory != null)
            return Path.GetFullPath(UiTestOptions.WorkDirectory);
        return Path.Combine(Path.GetTempPath(), "loomora-ui-test-" + Environment.ProcessId);
    }

    // The private application data folder of the run, next to the work directory and never inside
    // it (a file of it must not show in the work directory's checks). Shared by the restarts.
    // The theme that the content of the main window had at the moment the application was about to show it
    // (read just before Activate, once, so a theme applied after the first window is shown does not count).
    // Read by the step `expect_first_window_theme`.
    internal static string FirstWindowTheme { get; set; } = string.Empty;

    internal static string ApplicationDataFolder() => WorkDirectory().TrimEnd(Path.DirectorySeparatorChar, Path.AltDirectorySeparatorChar) + "-appdata";

    // The environment variable that tells an application process of the run (the segment and the
    // second instance of a `launch` step) the private application data folder of the run. It is also
    // the key of the run: the second instance finds the first one through it, never a Loomora that a
    // person is using.
    internal const string AppDataVariable = "LOOMORA_UI_TEST_APPDATA";

    // The repository root: --repo, else the folder above tests/ (the scenario is in
    // tests/ui/scenarios), else the first folder above the program that has tools/gen_field_matrix.py.
    internal static string RepositoryRoot()
    {
        if (UiTestOptions.RepositoryPath != null)
            return Path.GetFullPath(UiTestOptions.RepositoryPath);
        foreach (string? start in new[] { Path.GetDirectoryName(Path.GetFullPath(UiTestOptions.ScenarioPath)), AppContext.BaseDirectory })
        {
            for (string? folder = start; !string.IsNullOrEmpty(folder); folder = Path.GetDirectoryName(folder))
            {
                if (File.Exists(Path.Combine(folder, "tools", "gen_field_matrix.py")))
                    return folder;
            }
        }
        return Directory.GetCurrentDirectory();
    }

    // The fixtures of the scenarios: --fixtures, else tests/ui/fixtures of the repository.
    internal static string FixturesFolder() =>
        UiTestOptions.FixturesPath != null
            ? Path.GetFullPath(UiTestOptions.FixturesPath)
            : Path.Combine(RepositoryRoot(), "tests", "ui", "fixtures");

    // The application starts the way the generated entry point does (the dispatcher context is
    // installed before the application object is created), with the application of the program
    // but a launch that runs the scenario instead of showing the window to a person.
    internal static void Start()
    {
        Session.AppData.Root = ApplicationDataFolder();
        PickerHook.Start(_lines, _scenario!.Name);
        WatchParent();
        Application.Start(p =>
        {
            var context = new DispatcherQueueSynchronizationContext(DispatcherQueue.GetForCurrentThread());
            SynchronizationContext.SetSynchronizationContext(context);
            new UiTestApp(_scenario!, _lines, WorkDirectory(), UiTestOptions.SegmentFirst, new HostLink());
        });
    }

    // The application process of a run never outlives its supervisor (a supervisor that was killed
    // by a timeout leaves no window behind).
    private static void WatchParent()
    {
        int parent = UiTestOptions.ParentProcessId;
        if (parent == 0)
            return;
        var thread = new Thread(() =>
        {
            try
            {
                using var process = System.Diagnostics.Process.GetProcessById(parent);
                process.WaitForExit();
            }
            catch (ArgumentException)
            {
                // the supervisor is already gone
            }
            Environment.Exit(3);
        });
        thread.IsBackground = true;
        thread.Start();
    }

    // The window the scenarios drive. The functional main window replaces the prototype shell here
    // when it exists (T023).
    internal static Window CreateMainWindow() => new Prototype.ShellWindow();
}

internal sealed class UiTestApp : App
{
    private readonly ScenarioRunner.Loaded _scenario;
    private readonly ResultLines _lines;
    private readonly string _workDirectory;
    private readonly int _first;
    private readonly HostLink _host;
    private Window? _window;
    private ScenarioRunner? _runner;

    internal UiTestApp(ScenarioRunner.Loaded scenario, ResultLines lines, string workDirectory, int first,
                       HostLink host)
    {
        _scenario = scenario;
        _lines = lines;
        _workDirectory = workDirectory;
        _first = first;
        _host = host;
    }

    // Does not call the base launch: that one shows the prototype to a person.
    protected override void OnLaunched(LaunchActivatedEventArgs args)
    {
        _window = UiTestMode.CreateMainWindow();
        UiTestMode.FirstWindowTheme = (_window.Content as FrameworkElement)?.RequestedTheme.ToString() ?? string.Empty;
        _window.Activate();
        _ = RunAsync();
    }

    private async Task RunAsync()
    {
        try
        {
            _runner = ScenarioRunner.Create(_scenario, _window!, _lines, _workDirectory, _first, _host);
            // A window that closes ends the process: the armed answers it did not use are reported then.
            _window!.Closed += (sender, e) => _runner.FlushUnused();
            await _runner.RunAsync();
            _runner.FlushUnused();
        }
        catch (Exception e)
        {
            _lines.Fail(_scenario.Name, "runner", "runner.error: expected the scenario to run, read " + e.Message);
        }
        finally
        {
            _lines.Summary();
            if (_lines.ExitStatus != 0)
                Probe.ExitStatus = _lines.ExitStatus;
            _window?.Close();
            Exit();
        }
    }
}
