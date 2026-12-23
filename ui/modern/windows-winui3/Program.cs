// Entry point of the Windows Modern UI. The application is unpackaged and framework-dependent, so
// the Windows App Runtime is found at start-up through the bootstrapper API (the documented way
// for an unpackaged app that does not carry the runtime). The ABI of the backend is checked first,
// as ui-contract.md asks. The XAML generated entry point (XamlGeneratedMain) starts the
// application once the runtime is loaded.
using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;
using System.Threading.Tasks;
using Loomora.WinUI.Session;
using Loomora.WinUI.UiTest;
using Microsoft.UI.Dispatching;
using Microsoft.Windows.AppLifecycle;
using Microsoft.Windows.ApplicationModel.DynamicDependency;

namespace Loomora.WinUI;

internal static partial class Program
{
    // Windows App SDK 2.6: major 2 in the high 16 bits, minor 6 in the low 16 bits. Any 2.6.x
    // runtime (package family Microsoft.WindowsAppRuntime.2) satisfies it.
    private const uint WindowsAppSdkMajorMinor = 0x00020006;

    [LibraryImport("user32.dll", EntryPoint = "MessageBoxW", StringMarshalling = StringMarshalling.Utf16)]
    private static partial int MessageBox(nint window, string text, string caption, uint type);

    // A GUI executable has no console: the message goes to standard error (for a parent that
    // redirected it) and, outside probe mode, to a message box.
    private static void Fail(string message)
    {
        try
        {
            Console.Error.WriteLine("loomora: " + message);
        }
        catch (IOException)
        {
            // no standard error
        }
        if (!Probe.Enabled && Probe.ProjectMode == 0 && !UiTestOptions.Enabled)
            MessageBox(0, message, "Loomora", 0x10 /* MB_OK | MB_ICONERROR */);
    }

    // The project probe modes (contracts/ui-validate-project.md): the backend only, so neither the
    // Windows App Runtime nor a window is needed. The line goes to standard output, in UTF-8.
    private static int RunProject()
    {
        int status = ProjectProbe.Run(Probe.ProjectMode, Probe.ProjectPath, out string line);
        if (line.Length != 0)
            Probe.WriteToStandardOutput(line + '\n', new UTF8Encoding(false));
        return status;
    }

    // --self-test (tools/verify.py ui-selftest, the UI check of the CI): runs the self-tests of the UI (Settings.SelfTest).
    // The checks create XAML objects and read the application resources, which exist on the XAML dispatcher thread only,
    // so they run there, in the application object of the program, with no window. One line per failing check and a last
    // line with the count, on standard output, in UTF-8. Returns 0 when every check passed, 1 otherwise.
    private static int RunSelfTest()
    {
        if (!Bootstrap.TryInitialize(WindowsAppSdkMajorMinor, out int result))
        {
            Fail("The Windows App Runtime 2.6 for this architecture is not installed (HRESULT 0x" +
                 result.ToString("X8", CultureInfo.InvariantCulture) + ").");
            return 1;
        }
        try
        {
            int status = 1;
            Microsoft.UI.Xaml.Application.Start(p =>
            {
                DispatcherQueue queue = DispatcherQueue.GetForCurrentThread();
                SynchronizationContext.SetSynchronizationContext(new DispatcherQueueSynchronizationContext(queue));
                _ = new App();
                // The checks run in the message loop that the exit ends, also when they throw.
                if (!queue.TryEnqueue(() =>
                    {
                        try
                        {
                            status = ReportSelfTest(Settings.SelfTest());
                        }
                        finally
                        {
                            Microsoft.UI.Xaml.Application.Current.Exit();
                        }
                    }))
                {
                    Fail("The XAML dispatcher cannot run the self-test.");
                    Microsoft.UI.Xaml.Application.Current.Exit();
                }
            });
            return status;
        }
        finally
        {
            Bootstrap.Shutdown();
        }
    }

    // Writes one FAIL line per failing check and the count, and returns the status of the self-test.
    private static int ReportSelfTest(IReadOnlyList<string> failures)
    {
        var report = new StringBuilder();
        foreach (string failure in failures)
            report.Append("FAIL ").Append(failure).Append('\n');
        report.Append(failures.Count == 0 ? "self-test: all the checks passed" : "self-test: " + failures.Count + " check(s) failed")
              .Append('\n');
        Probe.WriteToStandardOutput(report.ToString(), new UTF8Encoding(false));
        return failures.Count == 0 ? 0 : 1;
    }

    // The key of the single instance of the application (Windows App SDK AppInstance).
    // A UI test run (LOOMORA_UI_TEST_APPDATA set) gets a key of its own, derived from its folder, so it
    // never redirects to or from a real session or another run.
    private static string InstanceKey()
    {
        const string key = "fr.bansan.loomora.main";
        string? folder = AppData.TestFolder;
        if (folder == null)
            return key;
        string full = Path.GetFullPath(folder).TrimEnd('\\', '/').ToUpperInvariant();
        byte[] hash = System.Security.Cryptography.SHA256.HashData(Encoding.UTF8.GetBytes(full));
        return key + "." + Convert.ToHexString(hash, 0, 8);
    }

    // Single instance (FR-014): the first instance registers the key and receives the activations that
    // the next launches redirect to it; a later launch forwards its command line to it and ends. Returns
    // true when this launch was redirected and must end. A failure of the redirection is not fatal: the
    // program then starts as an instance of its own.
    private static bool RedirectToRunningInstance()
    {
        try
        {
            AppInstance main = AppInstance.FindOrRegisterForKey(InstanceKey());
            if (main.IsCurrent)
            {
                main.Activated += (sender, e) => Activation.OnRedirected(e);
                return false;
            }
            AppActivationArguments activation = AppInstance.GetCurrent().GetActivatedEventArgs();
            Activation.AllowForeground((uint)main.ProcessId);
            // The redirection must not block the single-threaded apartment of this thread.
            using var done = new ManualResetEvent(false);
            Exception? failure = null;
            Task.Run(async () =>
            {
                try
                {
                    await main.RedirectActivationToAsync(activation);
                }
                catch (Exception e)
                {
                    failure = e;
                }
                finally
                {
                    done.Set();
                }
            });
            done.WaitOne();
            if (failure == null)
                return true;
            Console.Error.WriteLine("loomora: the running instance did not take the activation: " + failure.Message);
        }
        catch (Exception e) when (e is COMException || e is InvalidOperationException)
        {
            Console.Error.WriteLine("loomora: single-instance redirection is not available: " + e.Message);
        }
        return false;
    }

    [STAThread]
    private static int Main(string[] args)
    {
        Probe.Start();
        UiTestOptions.Parse(args);
        if (UiTestOptions.BadUsage)
        {
            Console.Error.WriteLine(UiTestOptions.Usage);
            return 2;
        }
        if (UiTestOptions.Enabled)
        {
            // --ui-test: the scenario and the desktop are checked first, so a host without a
            // desktop reports a skip (status 2) without needing the engine or the runtime.
            int early = UiTestMode.Prepare();
            if (early >= 0)
                return early;
            // Started by a person or by run_ui_tests.py: the supervisor runs the scenario and starts
            // the application itself as a child process (UiTestSupervisor.cs); no runtime, no window.
            if (!UiTestOptions.IsSegment)
                return UiTest.UiTestSupervisor.Run();
        }
        else
        {
            Probe.ParseCommandLine(args);
            if (Probe.BadUsage)
            {
                Console.Error.WriteLine("usage: Loomora.WinUI.exe [--probe [--probe-input <utf8>] | " +
                                        "--validate-project <path> | --roundtrip-project <path> | --self-test] | " +
                                        "--ui-test <scenario.json> [--workdir <dir>] [--report <file>]");
                return 2;
            }
        }

        try
        {
            if (Native.AbiVersion() != Native.ExpectedAbiVersion)
            {
                Fail("ABI version mismatch between the interface and the engine.");
                return 1;
            }
        }
        catch (Exception e) when (e is DllNotFoundException || e is BadImageFormatException || e is EntryPointNotFoundException)
        {
            Fail("The engine (loomora.dll, same architecture as this program) cannot be loaded: " + e.Message);
            return 1;
        }

        if (Probe.ProjectMode != 0) // --validate-project / --roundtrip-project: no window, no runtime
            return RunProject();
        if (Probe.SelfTest) // --self-test: the runtime is loaded, no window
            return RunSelfTest();

        if (!Bootstrap.TryInitialize(WindowsAppSdkMajorMinor, out int result))
        {
            Fail("The Windows App Runtime 2.6 for this architecture is not installed (HRESULT 0x" +
                 result.ToString("X8", CultureInfo.InvariantCulture) +
                 "). Install it, then start the program again.");
            return 1;
        }
        try
        {
            if (UiTestOptions.Enabled)
            {
                // The first window of a run registers as the single instance of the run, so that the second launch of
                // a `launch` step (a normal start, with the same application data folder) redirects to it.
                if (UiTestOptions.SingleInstance && RedirectToRunningInstance())
                    return 0;
                UiTestMode.Start();
            }
            else if (Probe.Enabled)
            {
                XamlGeneratedProgram.XamlGeneratedMain(); // probe mode: never single instance, no path
            }
            else
            {
                // Normal start: the path of the command line is opened once the window exists, unless
                // another instance is running, which then gets it.
                Activation.SetLaunchPath(Activation.PathFromArguments(args));
                if (RedirectToRunningInstance())
                    return 0;
                XamlGeneratedProgram.XamlGeneratedMain();
            }
        }
        finally
        {
            Bootstrap.Shutdown();
        }
        return Probe.ExitStatus;
    }
}
