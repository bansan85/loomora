// The project commands of the person: New, Open, Save, Save as and Export. They are shared by the Project page
// and the shell accelerators (Ctrl+N, Ctrl+O, Ctrl+S), so both do the same thing. Every command that
// leaves the project asks about unsaved changes first (Session/UnsavedPrompt.cs), calls the session,
// and shows a failure as a message with the reason, what stayed unchanged and the next step in the notice
// bar (Prototype/Notice.cs). A failed or cancelled command leaves the previous project as it was.
// Source: docs/implementation/specs/004-winui3-functional-ui/contracts/ui-session.md, "Session commands".
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Threading.Tasks;
using Loomora.WinUI.Prototype;
using Loomora.WinUI.Services;
using Microsoft.UI.Xaml;

namespace Loomora.WinUI.Session;

internal static class ProjectCommands
{
    // The name of a new project: the text of the Project title box until the person types another one.
    internal const string NewProjectTitle = "Project title";

    // The name of a project with no title, and of the window while no project is open.
    internal const string UntitledTitle = "Untitled project";

    // One command at a time: a second request (a repeated shortcut, a click while a picker is open)
    // is ignored, like the second request of the unsaved prompt.
    private static bool running;

    private static ProjectSession Session => ProjectState.Session;

    // Why Save does nothing now; null when it can run. Save is for a project that has changes and a file, and can be
    // edited: a light project is read-only, a project with no file has nothing to write to (Save as gives it one), and
    // a project with no change has nothing to write.
    public static string? SaveDisabledReason()
    {
        ProjectSession session = Session;
        if (!session.HasProject)
            return "There is no project to save. Create or open a project first.";
        if (session.Path == null)
            return "This project has no file yet. Use Save as first.";
        if (session.IsReadOnly)
            return session.ReadOnlyReason;
        if (session.IsFileReadOnly)
            return ProjectSession.FileReadOnlyReason;
        if (session.IsBusy)
            return "Another operation is in progress.";
        if (!session.IsDirty)
            return "There are no changes to save.";
        return null;
    }

    // Why Save as does nothing now; null when it can run.
    public static string? SaveAsDisabledReason()
    {
        ProjectSession session = Session;
        if (!session.HasProject)
            return "There is no project to save. Create or open a project first.";
        if (session.IsBusy)
            return "Another operation is in progress.";
        return null;
    }

    // Why Export does nothing now; null when it can run. An export is made from the saved file, so a project
    // with no file yet or with unsaved changes cannot be exported: Export stays disabled until Save or Save as
    // has run (the person is told which one), instead of offering a second Save inside the export.
    public static string? ExportDisabledReason()
    {
        ProjectSession session = Session;
        if (!session.HasProject)
            return "There is no project to export. Create or open a project first.";
        if (session.IsBusy)
            return "Another operation is in progress.";
        if (session.Path == null)
            return "This project has not been saved yet, and an export is made from the saved file. " +
                   "Use Save as first.";
        if (session.IsDirty)
            return "The project has unsaved changes, and an export is made from the saved file. Save first.";
        return null;
    }

    // The outcome of one Export command that reached the session: its result and the destination file.
    internal sealed record ExportRun(SessionResult Result, string Path, ExportProfile Profile, int ResultCount);

    // Export: the picker for the destination, then the session export with the profile and the results
    // (null: every result). The outcome is shown in the notice bar: one line on success (the warnings are
    // counted there and listed by the caller in the report area), the error message of the application on a
    // failure or a refusal (for example the destination is the file of the open project). Returns null when
    // nothing ran (not available, one command already running, or the picker was cancelled).
    public static async Task<ExportRun?> ExportAsync(ExportProfile profile, IReadOnlyList<uint>? resultIds)
    {
        if (running)
            return null;
        string? reason = ExportDisabledReason();
        if (reason != null)
        {
            ShellWindow.Current?.Notify("Export is not available. " + reason);
            return null;
        }
        running = true;
        try
        {
            string suggested = UnsavedPrompt.SuggestedFileName(Session.Title) +
                               (profile == ExportProfile.Light ? "-light" : "-copy");
            string? path = await Pickers.PickSaveFileAsync(Handle(), suggested, "Loomora project", ".loomora");
            if (path == null)
                return null; // a cancelled picker is not an error
            SessionResult result = await Session.ExportAsync(path, profile, resultIds);
            int count = resultIds?.Count ?? Session.Items(Native.KindResult).Count;
            ShellWindow.Current?.Notify(ExportText(result, path, profile, count));
            return new ExportRun(result, path, profile, count);
        }
        finally
        {
            running = false;
        }
    }

    // The notice-bar text of an export: a success in one line (with the count of warnings), a cancellation as
    // a plain notice, a failure or a refusal as the error message (reason, what stayed unchanged, next step).
    public static string ExportText(SessionResult result, string path, ExportProfile profile, int resultCount)
    {
        string name = "\"" + Path.GetFileName(path) + "\"";
        if (result.Cancelled)
            return "Export to " + name + " cancelled. " + result.Unchanged + " Export again when you are ready.";
        if (!result.Succeeded)
            return Notice.ErrorText("Export to " + name, result.Reason, result.Unchanged, ExportNextStep(result.Code));
        int warnings = result.Issues.Count(issue => !issue.IsError);
        string text = "Project exported to " + name + " with the " + (profile == ExportProfile.Light ? "light" : "full") +
                      " profile and " + resultCount.ToString(CultureInfo.InvariantCulture) +
                      (resultCount == 1 ? " result" : " results");
        if (warnings == 0)
            return text + ".";
        return text + ", with " + warnings.ToString(CultureInfo.InvariantCulture) +
               (warnings == 1 ? " warning" : " warnings") + " (listed on the Transfer page).";
    }

    // The next step after a failed or refused export, by cause (also used by the path export page).
    internal static string ExportNextStep(int code)
    {
        switch (code)
        {
            case Native.ErrReadOnlyProject:
                return "Choose the light profile: a light project cannot be exported as a full project.";
            case Native.ErrIo:
                return "Check that the folder exists, is not read-only and has enough free space, then export " +
                       "again, or choose another file.";
            case Native.ErrNoMemory:
            case Native.ErrTooLargeForPlatform:
                return "Close other applications or export fewer results, then try again.";
            case ProjectSession.ErrFolderNotFound:
                return "Choose a destination in a folder that exists.";
            case ProjectSession.ErrFileInUse:
                return "Close the other program that uses the file, or choose another file.";
            default:
                return "Change the options or the destination, then export again.";
        }
    }

    // A project replaced while a computation runs (New, Open, a file opened by the system) asks about the run after the
    // unsaved-changes question, as the window close does (FR-015): confirmed, the run is stopped and discarded and the
    // command goes on; refused, nothing changes and the run goes on. True when the command may go on.
    internal static async Task<bool> ConfirmStopRunAsync(XamlRoot root, string content, string confirmText)
    {
        if (!PathComputationSession.Shared.IsRunning)
            return true;
        if (!await RunPrompt.ConfirmStopAsync(root, content, confirmText))
            return false;
        await PathComputationSession.Shared.StopAndDiscardAsync();
        return true;
    }

    // New: asks about unsaved changes, then about a running computation, then makes an empty project, unsaved
    // until Save as.
    public static async Task NewAsync()
    {
        if (running)
            return;
        running = true;
        try
        {
            XamlRoot? root = Root();
            if (root == null || !(await UnsavedPrompt.ConfirmAsync(root, Session)).Succeeded)
                return;
            if (!await ConfirmStopRunAsync(root, "A computation is running. Creating a new project stops it.",
                                           "Stop and create"))
                return;
            SessionResult result = Session.New(NewProjectTitle);
            if (result.Succeeded)
                ProjectState.MarkClean();
            else
                Notice.Error("New project", result.Reason, result.Unchanged, NextStep(result.Code, "Try again."));
        }
        finally
        {
            running = false;
        }
    }

    // Open: asks about unsaved changes, then the picker, then about a running computation, then the session. A file
    // that does not open leaves the current project as it is.
    public static Task OpenAsync() => OpenFileAsync(null);

    // Open of a project of the recent list: the same command, with the path of the row instead of the picker (so the
    // unsaved prompt and the failure messages are the same).
    public static Task OpenRecentAsync(string path) => OpenFileAsync(path);

    private static async Task OpenFileAsync(string? recentPath)
    {
        if (running)
            return;
        running = true;
        try
        {
            XamlRoot? root = Root();
            if (root == null || !(await UnsavedPrompt.ConfirmAsync(root, Session)).Succeeded)
                return;
            string? path = recentPath;
            if (path == null)
                path = await Pickers.PickOpenFileAsync(Handle(), new[] { ".loomora" });
            if (path == null)
                return;
            // The run is asked about once the file is chosen: a picker that is cancelled stops nothing.
            if (!await ConfirmStopRunAsync(root, "A computation is running. Opening a project stops it.",
                                           "Stop and open"))
                return;
            SessionResult result = await Session.OpenAsync(path);
            string name = "\"" + Path.GetFileName(path) + "\"";
            if (!result.Succeeded)
            {
                Notice.Error("Open of " + name, result.Reason, result.Unchanged,
                             NextStep(result.Code, "Choose another file, or check that this one is a complete " +
                                                   "Loomora project."));
                return;
            }
            ProjectState.MarkClean();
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
            running = false;
        }
    }

    // Save: to the file of the project (SaveDisabledReason refuses a project with no file). Returns the
    // result of the save when one ran (the caller may show it), null when nothing was done.
    public static async Task<SessionResult?> SaveAsync()
    {
        if (running)
            return null;
        string? reason = SaveDisabledReason();
        if (reason != null)
        {
            ShellWindow.Current?.Notify("Save is not available. " + reason);
            return null;
        }
        running = true;
        try
        {
            return await SaveToAsync(null);
        }
        finally
        {
            running = false;
        }
    }

    // Save as: the picker, then the save to the chosen file, which becomes the file of the project.
    public static async Task<SessionResult?> SaveAsAsync()
    {
        if (running)
            return null;
        string? reason = SaveAsDisabledReason();
        if (reason != null)
        {
            ShellWindow.Current?.Notify("Save as is not available. " + reason);
            return null;
        }
        running = true;
        try
        {
            if (Session.IsReadOnly)
            {
                // A light project has no editor: it cannot be written as a project; Export makes a copy.
                SessionResult refused = SessionResult.Fail(Native.ErrReadOnlyProject,
                    ProjectSession.CodeText(Native.ErrReadOnlyProject), "The project was not changed.");
                Notice.Save(refused, Session.Path);
                return refused;
            }
            return await SaveToPickedPathAsync();
        }
        finally
        {
            running = false;
        }
    }

    private static async Task<SessionResult?> SaveToPickedPathAsync()
    {
        string? path = await Pickers.PickSaveFileAsync(Handle(), UnsavedPrompt.SuggestedFileName(Session.Title),
                                                       "Loomora project", ".loomora");
        return path == null ? null : await SaveToAsync(path); // a cancelled picker is not an error
    }

    private static async Task<SessionResult> SaveToAsync(string? path)
    {
        SessionResult result = await Session.SaveAsync(path);
        Notice.Save(result, path ?? Session.Path);
        if (result.Succeeded)
            ProjectState.MarkClean();
        return result;
    }

    private static XamlRoot? Root() => (ShellWindow.Current?.Content as FrameworkElement)?.XamlRoot;

    private static nint Handle() =>
        ShellWindow.Current is ShellWindow shell ? WinRT.Interop.WindowNative.GetWindowHandle(shell) : 0;

    // The next step after a failure of New or Open, by cause.
    private static string NextStep(int code, string general)
    {
        switch (code)
        {
            case ProjectSession.ErrRefused:
                return "Wait for the other operation to finish, then try again.";
            case ProjectSession.ErrFileNotFound:
            case ProjectSession.ErrFolderNotFound:
                return "Choose another file.";
            case ProjectSession.ErrFileInUse:
                return "Close the other program, then open the file again.";
            case Native.ErrIo:
                return "Check that the file exists, is not in use by another program and can be read, then try again.";
            case Native.ErrNoMemory:
            case Native.ErrTooLargeForPlatform:
                return "Close other applications, then try again.";
            default:
                return general;
        }
    }
}
