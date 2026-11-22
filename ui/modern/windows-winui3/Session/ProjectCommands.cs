// The project commands of the person: New, Open, Save and Save as. They are shared by the Project page
// and the shell accelerators (Ctrl+N, Ctrl+O, Ctrl+S), so both do the same thing. Every command that
// leaves the project asks about unsaved changes first (Session/UnsavedPrompt.cs), calls the session,
// and shows a failure as a message with the reason, what stayed unchanged and the next step in the notice
// bar (Prototype/Notice.cs). A failed or cancelled command leaves the previous project as it was.
// Source: specs/004-winui3-functional-ui/contracts/ui-session.md, "Session commands".
using System.IO;
using System.Linq;
using System.Threading.Tasks;
using Loomora.WinUI.Prototype;
using Loomora.WinUI.Services;
using Microsoft.UI.Xaml;

namespace Loomora.WinUI.Session;

internal static class ProjectCommands
{
    internal const string NewProjectTitle = "Untitled project";

    // One command at a time: a second request (a repeated shortcut, a click while a picker is open)
    // is ignored, like the second request of the unsaved prompt.
    private static bool running;

    private static ProjectSession Session => ProjectState.Session;

    // Why Save does nothing now; null when it can run. Save is for a project that has changes and can be
    // edited: a light project is read-only, and a project with no change has nothing to write.
    public static string? SaveDisabledReason()
    {
        ProjectSession session = Session;
        if (!session.HasProject)
            return "There is no project to save. Create or open a project first.";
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

    // New: asks about unsaved changes, then makes an empty project, unsaved until Save as.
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

    // Open: asks about unsaved changes, then the picker, then the session. A file that does not open leaves
    // the current project as it is.
    public static async Task OpenAsync()
    {
        if (running)
            return;
        running = true;
        try
        {
            XamlRoot? root = Root();
            if (root == null || !(await UnsavedPrompt.ConfirmAsync(root, Session)).Succeeded)
                return;
            string? path = await Pickers.PickOpenFileAsync(Handle(), new[] { ".loomora" });
            if (path == null)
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

    // Save: to the file of the project; for a project with no file yet, the Save as picker. Returns the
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
            return Session.Path == null ? await SaveToPickedPathAsync() : await SaveToAsync(null);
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
