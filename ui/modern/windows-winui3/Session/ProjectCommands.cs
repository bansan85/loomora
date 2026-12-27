// The project commands of the person: New, Open, Save, Save as and Export. They are shared by the title bar, the Home page
// and the shell accelerators (Ctrl+N, Ctrl+O, Ctrl+S, Ctrl+Shift+S), so all do the same thing. Every command that
// leaves the project asks about unsaved changes first (Session/UnsavedPrompt.cs; New also asks before it replaces
// a saved project), calls the session,
// and shows a failure as a message with the reason, what stayed unchanged and the next step in the notice
// bar (Prototype/Notice.cs). A failed or cancelled command leaves the previous project as it was.
// Source: docs/implementation/specs/004-winui3-functional-ui/contracts/ui-session.md, "Session commands".
using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Threading.Tasks;
using Loomora.WinUI.Prototype;
using Loomora.WinUI.Services;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;

namespace Loomora.WinUI.Session;

// What Save does now. Save is always available for a project that can be written: with nothing to save, or a file that
// cannot be written, it does what Save as does.
internal enum SaveRoute
{
    Unavailable,
    ToFile,
    ToPickedFile,
}

// What New asks before it replaces the open project (see ProjectCommands.NewPromptFor).
internal enum NewPrompt
{
    None,
    Replace,
    Unsaved,
}

// The project command that runs now. None when no command runs.
internal enum ProjectCommand
{
    None,
    New,
    Open,
    Save,
    SaveAs,
    Export,
}

internal static class ProjectCommands
{
    // The name of a new project until the person renames it in the title bar.
    internal const string NewProjectTitle = "Project title";

    // The consequence added to the unsaved-changes question when New replaces the project.
    internal const string NewUnsavedNote = "Creating a new project closes it: Discard loses these changes.";

    // The buttons of the replace question (tests/ui/automation-ids.md, "New project prompt").
    private const string CreateId = "new.create-button";
    private const string CancelId = "new.cancel-button";

    // The name of a project with no title, and of the window while no project is open.
    internal const string UntitledTitle = "Untitled project";

    // One command at a time: a second request (a repeated shortcut, a click while a picker is open)
    // is ignored. Its busy notice names the running command (BusyText).
    private static ProjectCommand current = ProjectCommand.None;

    private static ProjectSession Session => ProjectState.Session;

    // The route of Save (a pure rule). A light (read-only) project cannot be written. A project with no file yet, with no
    // change or with a file that cannot be written asks for a file, as Save as does.
    internal static SaveRoute RouteOf(bool hasProject, bool isReadOnly, bool hasPath, bool isDirty, bool isFileReadOnly)
    {
        if (!hasProject || isReadOnly)
            return SaveRoute.Unavailable;
        return !hasPath || !isDirty || isFileReadOnly ? SaveRoute.ToPickedFile : SaveRoute.ToFile;
    }

    // Why Save asks for a file although the project has one; null when Save writes the file, and for a new project, whose
    // first save asks for a file anyway.
    internal static string? SaveFallbackReason(bool hasProject, bool isReadOnly, bool hasPath, bool isDirty, bool isFileReadOnly)
    {
        if (RouteOf(hasProject, isReadOnly, hasPath, isDirty, isFileReadOnly) != SaveRoute.ToPickedFile || !hasPath)
            return null;
        return isFileReadOnly ? "This file is read-only" : "There are no changes to save";
    }

    // The route of Save for the open project of the session.
    internal static SaveRoute SaveRouteNow()
    {
        ProjectSession session = Session;
        return RouteOf(session.HasProject, session.IsReadOnly, session.Path != null, session.IsDirty,
                       session.Path != null && session.IsFileReadOnly);
    }

    // Why Save does nothing now; null when it can run. Only a missing project and a light (read-only) project disable Save
    // and Save as: any other state has a route (a busy session is told by the notice bar when the button is pressed).
    public static string? SaveDisabledReason()
    {
        ProjectSession session = Session;
        if (!session.HasProject)
            return "There is no project to save. Create or open a project first.";
        if (session.IsReadOnly)
            return session.ReadOnlyReason;
        return null;
    }

    // Why Save as does nothing now; null when it can run. The same as Save.
    public static string? SaveAsDisabledReason() => SaveDisabledReason();

    // The text that says what the Save button does now, as help text for assistive technology: the reason it is disabled, or
    // what it writes. With a fallback it names Save as ("... works like Save as ...").
    public static string SaveHelpText()
    {
        string? disabled = SaveDisabledReason();
        if (disabled != null)
            return disabled;
        ProjectSession session = Session;
        string? fallback = SaveFallbackReason(session.HasProject, session.IsReadOnly, session.Path != null, session.IsDirty,
                                              session.Path != null && session.IsFileReadOnly);
        return fallback == null
            ? "Writes the changes to the project file; asks for a file name the first time."
            : fallback + ", so this works like Save as: it saves the project to a file of your choice.";
    }

    // The tooltip of the Save button: its shortcut, or the Save as it turns into.
    public static string SaveToolTip()
    {
        ProjectSession session = Session;
        string? fallback = SaveFallbackReason(session.HasProject, session.IsReadOnly, session.Path != null, session.IsDirty,
                                              session.Path != null && session.IsFileReadOnly);
        return fallback == null ? "Save (Ctrl+S)" : "Save as… (" + fallback.ToLowerInvariant() + ")";
    }

    // Tells the person that a command waits for the running operation (the buttons stay available).
    private static bool BusyNotified()
    {
        if (!Session.IsBusy)
            return false;
        ShellWindow.Current?.Notify("Another operation is in progress. Try again when it is done.");
        return true;
    }

    // The notice of `requested` while `running` runs: the running command, then the one asked for. Null when none runs.
    internal static string? BusyText(ProjectCommand running, ProjectCommand requested)
    {
        if (running == ProjectCommand.None)
            return null;
        return CommandName(running) + " is running: wait for it to finish, then " +
               CommandName(requested).ToLowerInvariant() + " again.";
    }

    // The name of a command in the notice text.
    private static string CommandName(ProjectCommand command) => command switch
    {
        ProjectCommand.New => "New",
        ProjectCommand.Open => "Open",
        ProjectCommand.Save => "Save",
        ProjectCommand.SaveAs => "Save as",
        ProjectCommand.Export => "Export",
        _ => throw new ArgumentOutOfRangeException(nameof(command)),
    };

    // Tells the person that `requested` waits for the running command. True when another command runs.
    private static bool CommandBusy(ProjectCommand requested)
    {
        if (BusyText(current, requested) is not { } text)
            return false;
        ShellWindow.Current?.Notify(text);
        return true;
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
        if (CommandBusy(ProjectCommand.Export))
            return null;
        string? reason = ExportDisabledReason();
        if (reason != null)
        {
            ShellWindow.Current?.Notify("Export is not available. " + reason);
            return null;
        }
        current = ProjectCommand.Export;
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
            current = ProjectCommand.None;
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

    // The question New asks before it replaces the open project (a pure rule). Nothing is asked when no project is open,
    // or when the project has no file and no change (nothing would be lost). A project with changes asks about them;
    // a saved project asks to be replaced.
    internal static NewPrompt NewPromptFor(bool hasProject, bool hasFile, bool isDirty)
    {
        if (!hasProject || (!hasFile && !isDirty))
            return NewPrompt.None;
        return isDirty ? NewPrompt.Unsaved : NewPrompt.Replace;
    }

    // The text of the replace question for the project `title`. Its file is not touched by New.
    internal static string ReplaceMessage(string title)
    {
        string name = string.IsNullOrWhiteSpace(title) ? UntitledTitle : title;
        return "Creating a new project closes \"" + name + "\". Its file stays as it is.";
    }

    // New asks before it closes the open project. True when New may go on.
    private static async Task<bool> ConfirmNewAsync(XamlRoot root)
    {
        ProjectSession session = Session;
        switch (NewPromptFor(session.HasProject, session.Path != null, session.IsDirty))
        {
            case NewPrompt.Unsaved:
                return (await UnsavedPrompt.ConfirmAsync(root, session, NewUnsavedNote)).Succeeded;
            case NewPrompt.Replace:
                return await ConfirmReplaceAsync(root, session.Title);
            default:
                return true;
        }
    }

    // The question for a saved project: Create goes on, Cancel (or Escape) keeps the project as it is.
    private static async Task<bool> ConfirmReplaceAsync(XamlRoot root, string title)
    {
        ContentDialog dialog = new ContentDialog
        {
            XamlRoot = root,
            Title = "New project",
            Content = ReplaceMessage(title),
            PrimaryButtonText = "Create",
            CloseButtonText = "Cancel",
            DefaultButton = ContentDialogButton.Primary,
        };
        dialog.Opened += (sender, args) =>
        {
            UnsavedPrompt.Name(dialog, "PrimaryButton", CreateId, "Create");
            UnsavedPrompt.Name(dialog, "CloseButton", CancelId, "Cancel");
        };
        return await dialog.ShowAsync() == ContentDialogResult.Primary;
    }

    // New: asks before it closes the open project, then about a running computation, then makes an empty project, unsaved
    // until Save as. The title box then takes the focus with its name selected, and the Supports page opens
    // (the first-run flow). Returns true when the project was created.
    // The title bar button, Ctrl+N and the Home page button all run this command.
    public static async Task<bool> NewAsync()
    {
        if (CommandBusy(ProjectCommand.New))
            return false;
        current = ProjectCommand.New;
        try
        {
            XamlRoot? root = Root();
            if (root == null || !await CommitEditorAsync() || !await ConfirmNewAsync(root))
                return false;
            if (!await ConfirmStopRunAsync(root, "A computation is running. Creating a new project stops it.",
                                           "Stop and create"))
                return false;
            SessionResult result = Session.New(NewProjectTitle);
            if (!result.Succeeded)
            {
                Notice.Error("New project", result.Reason, result.Unchanged, NextStep(result.Code, "Try again."));
                return false;
            }
            ShellWindow.Current?.FocusProjectTitle();
            if (ShellWindow.Current is { } shell)
                shell.ShowSection(FirstRunFlow.StartSection);
            return true;
        }
        finally
        {
            current = ProjectCommand.None;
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
        if (CommandBusy(ProjectCommand.Open))
            return;
        current = ProjectCommand.Open;
        try
        {
            XamlRoot? root = Root();
            if (root == null || !await CommitEditorAsync() || !(await UnsavedPrompt.ConfirmAsync(root, Session)).Succeeded)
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
            current = ProjectCommand.None;
        }
    }

    // Save: to the file of the project; for a project with no file yet, the Save as picker. Returns the
    // result of the save when one ran (the caller may show it), null when nothing was done.
    public static async Task<SessionResult?> SaveAsync()
    {
        if (CommandBusy(ProjectCommand.Save))
            return null;
        string? reason = SaveDisabledReason();
        if (reason != null)
        {
            ShellWindow.Current?.Notify("Save is not available. " + reason);
            return null;
        }
        if (BusyNotified())
            return null;
        current = ProjectCommand.Save;
        try
        {
            if (!await CommitEditorAsync())
                return null;
            return SaveRouteNow() == SaveRoute.ToFile ? await SaveToAsync(null) : await SaveToPickedPathAsync();
        }
        finally
        {
            current = ProjectCommand.None;
        }
    }

    // Save as: the picker, then the save to the chosen file, which becomes the file of the project.
    public static async Task<SessionResult?> SaveAsAsync()
    {
        if (CommandBusy(ProjectCommand.SaveAs))
            return null;
        string? reason = SaveAsDisabledReason();
        if (reason != null)
        {
            ShellWindow.Current?.Notify("Save as is not available. " + reason);
            return null;
        }
        if (BusyNotified())
            return null;
        current = ProjectCommand.SaveAs;
        try
        {
            if (!await CommitEditorAsync())
                return null;
            return await SaveToPickedPathAsync();
        }
        finally
        {
            current = ProjectCommand.None;
        }
    }

    // Stores the values the open editor has not stored yet, so that the save writes them (ShellWindow.CommitOpenEditorAsync). A
    // refused value stops the command. True when it may go on.
    internal static async Task<bool> CommitEditorAsync() =>
        ShellWindow.Current is not { } shell || await shell.CommitOpenEditorAsync();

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
