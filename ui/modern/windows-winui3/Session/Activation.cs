// System activation (FR-014, research D6): how a project path reaches the running application.
//   - the command line of the first launch (Loomora.WinUI.exe <file.loomora>);
//   - a second launch, which the Windows App SDK single-instance redirection (Program.cs) forwards to
//     the first instance, whose window then comes to the front;
//   - a file dropped on the main window (Prototype/ShellWindow.xaml.cs).
// All three end in OpenPathAsync: the same open as the Open command, but with the path already known.
// It asks about unsaved changes first (Session/UnsavedPrompt.cs), and a file that does not open
// leaves the current project as it was, with the failure shown in the notice bar.
// The code only calls ProjectSession.OpenAsync; it holds no rule of the project.
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Threading.Tasks;
using Loomora.WinUI.Prototype;
using Microsoft.UI.Windowing;
using Microsoft.UI.Xaml;
using Microsoft.Windows.AppLifecycle;
using Windows.ApplicationModel.Activation;

namespace Loomora.WinUI.Session;

internal static partial class Activation
{
    internal const string FileExtension = ".loomora";

    [LibraryImport("user32.dll")]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static partial bool SetForegroundWindow(nint window);

    [LibraryImport("user32.dll")]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static partial bool AllowSetForegroundWindow(uint processId);

    [LibraryImport("shell32.dll", EntryPoint = "CommandLineToArgvW", StringMarshalling = StringMarshalling.Utf16)]
    private static partial nint CommandLineToArgv(string commandLine, out int count);

    [LibraryImport("kernel32.dll")]
    private static partial nint LocalFree(nint memory);

    private static readonly object gate = new object();
    private static string? startupPath; // a path that arrived before the main window existed
    private static bool opening;        // one open from the system at a time

    // The path of the project to open, from the arguments of a launch: the first argument that is not
    // an option. Null when there is none. Nothing is read from the file system here.
    internal static string? PathFromArguments(IEnumerable<string> args) =>
        args.FirstOrDefault(arg => arg.Length != 0 && !arg.StartsWith("--", StringComparison.Ordinal) &&
                                   !arg.EndsWith(".exe", StringComparison.OrdinalIgnoreCase));

    // The same from the single command-line string of a redirected activation (it may or may not start
    // with the name of the program, which PathFromArguments skips).
    internal static string? PathFromCommandLine(string? commandLine)
    {
        if (string.IsNullOrWhiteSpace(commandLine))
            return null;
        nint argv = CommandLineToArgv(commandLine, out int count);
        if (argv == 0)
            return null;
        try
        {
            var args = new List<string>(count);
            for (int i = 0; i < count; i++)
                args.Add(Marshal.PtrToStringUni(Marshal.ReadIntPtr(argv, i * IntPtr.Size)) ?? string.Empty);
            return PathFromArguments(args);
        }
        finally
        {
            LocalFree(argv);
        }
    }

    // Called on the main thread before the application starts: the path of the first launch.
    internal static void SetLaunchPath(string? path)
    {
        lock (gate)
            startupPath = path;
    }

    // The path that waits for the main window, taken once by App.OnLaunched.
    internal static string? TakeStartupPath()
    {
        lock (gate)
        {
            string? path = startupPath;
            startupPath = null;
            return path;
        }
    }

    // A redirected activation, on a thread of the pool: the path it carries, if any. Before the main
    // window exists the path waits for it; afterwards the window comes to the front and opens it.
    internal static void OnRedirected(AppActivationArguments activation)
    {
        string? path = null;
        if (activation.Kind == ExtendedActivationKind.Launch && activation.Data is ILaunchActivatedEventArgs launch)
            path = PathFromCommandLine(launch.Arguments);
        else if (activation.Kind == ExtendedActivationKind.File && activation.Data is IFileActivatedEventArgs files)
            path = files.Files.Count != 0 ? files.Files[0].Path : null;

        // The path is stored before the window is looked at: a window that does not exist yet takes it
        // from here in App.OnLaunched, and one that exists takes it below.
        if (path != null)
            SetLaunchPath(path);
        ShellWindow? shell = ShellWindow.Current;
        if (shell == null)
            return;
        shell.DispatcherQueue.TryEnqueue(() =>
        {
            BringToFront(shell);
            string? waiting = TakeStartupPath();
            if (waiting != null)
                _ = OpenPathAsync(waiting);
        });
    }

    // Brings the main window to the front, restoring it when it is minimized. Windows may refuse to
    // take the focus from another program (the redirecting instance asks it to allow it first); the
    // window is then shown activated in the task bar.
    internal static void BringToFront(ShellWindow shell)
    {
        if (shell.AppWindow.Presenter is OverlappedPresenter presenter &&
            presenter.State == OverlappedPresenterState.Minimized)
            presenter.Restore();
        shell.Activate();
        SetForegroundWindow(WinRT.Interop.WindowNative.GetWindowHandle(shell));
    }

    // Lets the first instance take the focus (called by the second one before it redirects).
    internal static void AllowForeground(uint processId) => AllowSetForegroundWindow(processId);

    // The project file of a drop: the path when the drop is exactly one item and it is a .loomora file,
    // null otherwise (several items, or another kind of file, are not a project to open).
    internal static string? SingleProjectFile(IReadOnlyList<string> paths) =>
        paths.Count == 1 && paths[0].EndsWith(FileExtension, StringComparison.OrdinalIgnoreCase) ? paths[0] : null;

    // The XamlRoot of the main window, once its content is loaded: a launch opens the path while the
    // window is still being built, and a dialog needs the root.
    private static async Task<XamlRoot?> RootWhenLoadedAsync()
    {
        if (ShellWindow.Current?.Content is not FrameworkElement content)
            return null;
        if (!content.IsLoaded)
        {
            var loaded = new TaskCompletionSource<bool>();
            RoutedEventHandler handler = (sender, e) => loaded.TrySetResult(true);
            content.Loaded += handler;
            await loaded.Task;
            content.Loaded -= handler;
        }
        return content.XamlRoot;
    }

    // Opens the project at `path` for the system (command line, redirection, drop): asks about unsaved
    // changes, then about a running computation, then calls the session. A path that is not a file, or a failed
    // open, is a message in the notice bar and leaves the current project as it is.
    internal static async Task OpenPathAsync(string path)
    {
        lock (gate)
        {
            if (opening)
                return;
            opening = true;
        }
        try
        {
            string full;
            try
            {
                full = Path.GetFullPath(path);
            }
            catch (Exception e) when (e is ArgumentException || e is NotSupportedException || e is PathTooLongException)
            {
                Notice.Error("Open of \"" + path + "\"", "This is not a valid file path.",
                                       "The current project was left unchanged.", "Check the path, then try again.");
                return;
            }
            string name = "\"" + Path.GetFileName(full) + "\"";
            if (!File.Exists(full))
            {
                Notice.Error("Open of " + name, "The file does not exist.",
                                       "The current project was left unchanged.",
                                       "Check the path of the file, then try again.");
                return;
            }
            ProjectSession session = ProjectState.Session;
            XamlRoot? root = await RootWhenLoadedAsync();
            if (root == null || !await ProjectCommands.CommitEditorAsync() || !(await UnsavedPrompt.ConfirmAsync(root, session)).Succeeded)
                return;
            if (!await ProjectCommands.ConfirmStopRunAsync(root,
                    "A computation is running. Opening a project stops it.", "Stop and open"))
                return;
            SessionResult result = await session.OpenAsync(full);
            if (!result.Succeeded)
            {
                Notice.Error("Open of " + name, result.Reason, result.Unchanged,
                                       "Choose another file, or check that this one is a complete Loomora project.");
                return;
            }
            SessionIssue? warning = result.Issues.FirstOrDefault(issue => !issue.IsError);
            if (warning != null)
            {
                int warnings = result.Issues.Count(issue => !issue.IsError);
                ShellWindow.Current?.Notify("Project " + name + " opened with " + warnings +
                                            (warnings == 1 ? " warning: " : " warnings: ") + warning.Message.Trim());
            }
        }
        finally
        {
            lock (gate)
                opening = false;
        }
    }
}
