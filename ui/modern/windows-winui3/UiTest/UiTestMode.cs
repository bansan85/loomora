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

    // The work directory: the one given, or a new private one under the temporary folder.
    private static string WorkDirectory()
    {
        if (UiTestOptions.WorkDirectory != null)
            return Path.GetFullPath(UiTestOptions.WorkDirectory);
        return Path.Combine(Path.GetTempPath(), "loomora-ui-test-" + Environment.ProcessId);
    }

    // The application starts the way the generated entry point does (the dispatcher context is
    // installed before the application object is created), with the application of the program
    // but a launch that runs the scenario instead of showing the window to a person.
    internal static void Start()
    {
        Application.Start(p =>
        {
            var context = new DispatcherQueueSynchronizationContext(DispatcherQueue.GetForCurrentThread());
            SynchronizationContext.SetSynchronizationContext(context);
            new UiTestApp(_scenario!, _lines, WorkDirectory());
        });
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
    private Window? _window;

    internal UiTestApp(ScenarioRunner.Loaded scenario, ResultLines lines, string workDirectory)
    {
        _scenario = scenario;
        _lines = lines;
        _workDirectory = workDirectory;
    }

    // Does not call the base launch: that one shows the prototype to a person.
    protected override void OnLaunched(LaunchActivatedEventArgs args)
    {
        _window = UiTestMode.CreateMainWindow();
        _window.Activate();
        _ = RunAsync();
    }

    private async Task RunAsync()
    {
        try
        {
            ScenarioRunner runner = ScenarioRunner.Create(_scenario, _window!, _lines, _workDirectory);
            await runner.RunAsync();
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
