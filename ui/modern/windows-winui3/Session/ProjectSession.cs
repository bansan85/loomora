// The one object that holds the open project and calls the backend for the pages (principle II:
// a page never calls Native directly and holds no rule of the project).
// Source: docs/implementation/specs/004-winui3-functional-ui/data-model.md "Session", contracts/ui-session.md,
// research.md D4 (open for use, editor created lazily) and D5 (time, random bytes, threads).
//
// State machine: NoProject -> Open(read-only | editable) -> Dirty -> Saving -> Open;
// Open | Dirty -> Closing -> NoProject. A refused or failed operation, a cancelled one, and a file
// that does not open leave the previous state exactly as it was: every long call builds its result
// on a worker thread into private objects, and the session is only changed afterwards, in one step,
// on the caller's thread.
//
// Threads: the members are called from one thread, the UI thread. A long call runs on a worker
// thread with the backend progress and cancel callback; the progress is posted back to the
// SynchronizationContext captured when the session was made (called directly when there is none,
// as in a console test), and the awaiting caller continues on its own context. The session
// depends on no window or control, so its transitions can be exercised without a window.
//
// Two handles: the reader (loomora_project_open_path: validation report, never writes next to the
// file) and the editor (loomora_editor_open_path, loomora_editor_create), created lazily for a
// full project when the person first edits. The reader shows the file as it was last opened or
// saved; once an editor exists, the item lists come from the editor, which holds the staged edits.
using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Text.Json;
using System.Threading;
using System.Threading.Tasks;
using Loomora.WinUI.Services;

namespace Loomora.WinUI.Session;

internal enum SessionState
{
    NoProject,
    Open,    // an unmodified project (a new one nobody has edited too); IsReadOnly tells a light copy from an editable one
    Dirty,   // unsaved changes (FR-011: asked about only when there is something to lose)
    Saving,
    Closing, // transient: the handles are being released
}

// One line of a backend report (loomora_report_*): severity 1 warning, 2 error; ItemKind 0 for the
// project or a LOOMORA_KIND_* value.
internal sealed record SessionIssue(int Severity, int ItemKind, uint ItemId, string Code, string Entry,
                                    string Message)
{
    public bool IsError => Severity == 2;
}

// The outcome of a session operation. On failure Reason says why and Unchanged what was left as it
// was (the error display of contracts/ui-session.md); Issues holds the backend report (the
// warnings after a success, the cause after a failure).
// The answer of the person to the unsaved-changes prompt.
internal enum UnsavedChoice
{
    Save,
    Discard,
    Cancel,
}

// The profile of an export (loomora_project_export_path): Full keeps everything and stays editable, Light
// drops the sources and the processing data and cannot be edited.
internal enum ExportProfile
{
    Full,
    Light,
}

// The operation the session is running (Open, Save, Export...), for the progress dialog: what it is
// doing, on which file, how far it is, and how to cancel it. Total is 0 while it is not known.
internal sealed class SessionOperation
{
    private readonly CancellationTokenSource cancel;

    internal SessionOperation(string name, string path, CancellationTokenSource cancel)
    {
        Name = name;
        Path = path;
        this.cancel = cancel;
    }

    public string Name { get; }
    public string Path { get; }
    public ulong Done { get; internal set; }
    public ulong Total { get; internal set; }
    public bool CancelRequested => cancel.IsCancellationRequested;

    public void Cancel() => cancel.Cancel();
}

// The report of the last Open: what was checked, the outcome, and the backend report
// (warnings after a success, the cause after a failure). It stays until the next Open.
internal sealed class SessionReport
{
    public string Path { get; init; } = string.Empty;
    public bool Succeeded { get; init; }
    public string Reason { get; init; } = string.Empty;
    public IReadOnlyList<SessionIssue> Issues { get; init; } = Array.Empty<SessionIssue>();
    public IReadOnlyList<string> Notes { get; init; } = Array.Empty<string>();
}

internal sealed class SessionResult
{
    public bool Succeeded { get; init; }
    public bool Cancelled { get; init; }
    public int Code { get; init; }
    public string Reason { get; init; } = string.Empty;
    public string Unchanged { get; init; } = string.Empty;
    public IReadOnlyList<SessionIssue> Issues { get; init; } = Array.Empty<SessionIssue>();

    internal static SessionResult Ok(IReadOnlyList<SessionIssue>? issues = null) =>
        new SessionResult { Succeeded = true, Issues = issues ?? Array.Empty<SessionIssue>() };

    internal static SessionResult Fail(int code, string reason, string unchanged,
                                       IReadOnlyList<SessionIssue>? issues = null) =>
        new SessionResult
        {
            Code = code,
            Reason = reason,
            Unchanged = unchanged,
            Cancelled = code == Native.ErrCancelled,
            Issues = issues ?? Array.Empty<SessionIssue>(),
        };
}

// What a change or a removal asks the backend about (loomora_editor_dependents): the removal of the item,
// or a change of one of its fields (the backend decides, from the new content, whether results depend on it).
internal enum DependentsChange
{
    Remove,
    Change,
}

// One item the backend would remove together with the change: a fixed nail set, a String or a result, with its name.
internal sealed record DependentItem(int Kind, uint Id, string Name)
{
    internal string KindText => Kind == Native.KindLayout ? "Fixed nail set" : Kind == Native.KindString ? "String"
        : Kind == Native.KindResult ? "Result" : Kind == Native.KindAnchored ? "Anchored nail set" : "Item";
}

// The last write time (UTC) and the size of a project file, as the session read or wrote the file. A save of the file is refused
// when the file on disk has another stamp (ProjectSession.SaveAsync).
internal readonly record struct FileStamp(DateTime LastWriteUtc, long Length)
{
    // The stamp of the file at path, or null when there is no such file or it cannot be read (a save then refuses, since the
    // file cannot be checked).
    public static FileStamp? Read(string path)
    {
        try
        {
            FileInfo info = new FileInfo(path);
            return info.Exists ? new FileStamp(info.LastWriteTimeUtc, info.Length) : null;
        }
        catch (Exception e) when (e is IOException || e is UnauthorizedAccessException ||
                                  e is ArgumentException || e is NotSupportedException)
        {
            return null;
        }
    }

    // Whether the file changed since `opened` was taken. A missing stamp on either side counts as a change, since the file
    // cannot be proven unchanged.
    public static bool Changed(FileStamp? opened, FileStamp? onDisk) =>
        opened is not { } was || onDisk is not { } now || was != now;
}

internal sealed partial class ProjectSession : IDisposable
{
    // Codes of loomora_project.h that Native.cs does not name; used for the reason texts only.
    private const int ErrNotAProject = -11;        // LOOMORA_ERR_NOT_A_PROJECT
    private const int ErrCorrupt = -12;            // LOOMORA_ERR_CORRUPT
    private const int ErrUnsupportedVersion = -13; // LOOMORA_ERR_UNSUPPORTED_VERSION
    private const int ErrUnsupportedFeature = -14; // LOOMORA_ERR_UNSUPPORTED_FEATURE
    private const int ErrBomb = -15;               // LOOMORA_ERR_BOMB
    // Not a backend code: another operation is running or the operation does not apply in this state.
    internal const int ErrRefused = int.MinValue + 1;
    // Not backend codes either: the cause of an I/O failure, found by looking at the file system after the
    // backend answered LOOMORA_ERR_IO (the backend has one code for them all).
    internal const int ErrFileNotFound = int.MinValue + 2;
    internal const int ErrFolderNotFound = int.MinValue + 3;
    internal const int ErrFileInUse = int.MinValue + 4;

    // Why Save does nothing for a file that has the read-only attribute (the project itself can be edited).
    internal const string FileReadOnlyReason =
        "This file is read-only. Use Save as to keep your changes in another file.";

    internal const string LeftAsIs = "The current project is unchanged.";
    private const string PreviousFileIntact = "The previous file, if there was one, was left intact.";
    private const string ExportLeftAsIs =
        "The open project is unchanged and no export file was written, and a file already at that place was left intact.";
    private const string ChangesKept = " The unsaved changes are still in the project.";
    private const string ChangedOnDisk = "The file changed on disk since it was opened. Use Save as to keep both versions.";

    private static readonly int[] Kinds =
        { Native.KindFrame, Native.KindLayout, Native.KindImage, Native.KindSpool, Native.KindResult };

    private readonly SynchronizationContext? ui = SynchronizationContext.Current;
    private readonly Dictionary<string, uint> selection = new Dictionary<string, uint>();
    private readonly Dictionary<int, IReadOnlyList<uint>> items = new Dictionary<int, IReadOnlyList<uint>>();
    private nint reader;
    private nint editor;
    private bool busy;
    // The project file as the session last opened or saved it. Null when there is no file.
    private FileStamp? stamp;

    // Raised after every change of the state, the dirty flag, the title, the lists or the handles,
    // on the thread that made the change.
    public event EventHandler? Changed;

    public SessionState State { get; private set; } = SessionState.NoProject;
    public string? Path { get; private set; }
    public string Title { get; private set; } = string.Empty;
    public string? ProjectId { get; private set; }
    public bool IsLight { get; private set; }

    public bool HasProject => State != SessionState.NoProject && State != SessionState.Closing;
    public bool IsDirty => State == SessionState.Dirty || (State == SessionState.Saving && dirtyBeforeSave);
    public bool HasUnsavedChanges => IsDirty;
    public bool IsReadOnly => HasProject && IsLight;
    public bool IsBusy => busy;

    // True when the file of the project has the read-only attribute: the project opens and can be edited,
    // but Save cannot write to that file (Save as can write another one). Read when asked, so it follows the
    // file.
    public bool IsFileReadOnly => ProjectBackend.IsReadOnlyFile(Path);
    public bool HasEditor => editor != 0;

    // Why the project cannot be edited; null when it can (or when no project is open).
    public string? ReadOnlyReason => IsReadOnly ? CodeText(Native.ErrReadOnlyProject) : null;

    // The handles for the pages' reads; 0 when absent (no reader for a new project that has never
    // been saved; no editor before the first edit). Valid until the session changes project.
    public nint ReaderHandle => reader;
    public nint EditorHandle => editor;

    private bool dirtyBeforeSave;

    // The running Open, Save or first-edit read (null when none), for the progress dialog
    // (Session/OperationProgress.cs); OperationChanged is raised when it starts, advances and ends, on the
    // UI context. LastReport is the report of the last Open (null before any); ReportChanged
    // is raised when it is replaced.
    public SessionOperation? Operation { get; private set; }
    public SessionReport? LastReport { get; private set; }
    public event EventHandler? OperationChanged;
    public event EventHandler? ReportChanged;

    // The recent projects (Session/Recents.cs, settings.json): a successful Open and a successful Save as add the
    // project to it. The Home page and the Open menu of the title bar list it, and the Home page removes the entries of files that are gone.
    public Recents RecentProjects { get; } = Recents.Load();

    // Asks the running operation to stop; the session is left as it was.
    public void CancelOperation() => Operation?.Cancel();

    // Identifiers of one kind (Native.Kind*), in display order; empty for an unknown kind.
    public IReadOnlyList<uint> Items(int kind) =>
        items.TryGetValue(kind, out IReadOnlyList<uint>? list) ? list : Array.Empty<uint>();

    // The current selection of a page (by page name), or null.
    public uint? GetSelection(string page) => selection.TryGetValue(page, out uint id) ? id : null;

    public void SetSelection(string page, uint? id)
    {
        if (id.HasValue)
            selection[page] = id.Value;
        else
            selection.Remove(page);
        RaiseChanged();
    }

    // ---- transitions ----

    // New: an empty full project in memory (loomora_editor_create), id from 16 OS random bytes, time
    // from the UI clock. It is Dirty until saved. The caller asked about unsaved changes first.
    public SessionResult New(string title)
    {
        SessionResult? refused = RefuseWhenBusy(LeftAsIs);
        if (refused != null)
            return refused;
        int rc = ProjectBackend.CreateEditor(RandomBytes.Get16(), title, Clock.UtcTimestamp(),
                                             out nint created);
        if (rc != 0)
            return Failure(rc, null, LeftAsIs);
        ReleaseHandles();
        editor = created;
        Path = null;
        stamp = null;
        Title = title;
        ProjectId = null;
        IsLight = false;
        selection.Clear();
        State = SessionState.Open; // nothing is edited yet: nothing to lose, no prompt before Open or New
        RefreshItems();
        RaiseChanged();
        return SessionResult.Ok();
    }

    // Open: loomora_project_open_path on a worker thread (no write next to the file), with progress and
    // cancellation (Operation and CancelOperation, or the token given). A refused, failed or cancelled
    // open changes nothing but LastReport, which says why; a successful one reports its warnings.
    public async Task<SessionResult> OpenAsync(string path, Action<ulong, ulong>? progress = null,
                                               CancellationToken cancel = default)
    {
        SessionResult? refused = RefuseWhenBusy(LeftAsIs);
        if (refused != null)
            return refused;
        busy = true;
        RaiseChanged();
        using CancellationTokenSource source = CancellationTokenSource.CreateLinkedTokenSource(cancel);
        BeginOperation("Opening", path, source);
        try
        {
            ProjectBackend.OpenOutcome outcome = await RunWorker(
                () => ProjectBackend.OpenReader(path, MakeBridge(TrackProgress(progress), source.Token)),
                code => new ProjectBackend.OpenOutcome(code, null, new List<SessionIssue>()));
            if (outcome.Code != 0 || outcome.Snapshot == null)
            {
                SessionResult failure = Failure(outcome.Code, outcome.Issues, LeftAsIs);
                Report(path, failure, Array.Empty<string>());
                return failure;
            }
            ReleaseHandles();
            reader = outcome.Snapshot.Reader;
            Path = path;
            stamp = FileStamp.Read(path);
            Title = outcome.Snapshot.Title;
            ProjectId = outcome.Snapshot.ProjectId;
            IsLight = outcome.Snapshot.IsLight;
            selection.Clear();
            State = SessionState.Open;
            Adopt(outcome.Snapshot.Items);
            // The thumbnail is written before the recent list is told of the project: its rows read the file then.
            RecentThumbnails.Write(path, FirstImageThumbnail());
            RecordRecent(path, Title);
            SessionResult opened = SessionResult.Ok(outcome.Issues);
            var notes = new List<string>();
            if (IsLight)
                notes.Add("Profile: light. " + CodeText(Native.ErrReadOnlyProject));
            if (IsFileReadOnly)
                notes.Add("The file is read-only: " + FileReadOnlyReason);
            Report(path, opened, notes);
            return opened;
        }
        finally
        {
            EndOperation();
            busy = false;
            RaiseChanged();
        }
    }

    // The editor of a full project, created on the first edit (research D4): loomora_editor_open_path
    // on a worker thread. A light project is refused with LOOMORA_ERR_READ_ONLY_PROJECT, whose text
    // is the reason to show. Already there (or a new project): succeeds at once.
    public async Task<SessionResult> EnsureEditorAsync(Action<ulong, ulong>? progress = null,
                                                       CancellationToken cancel = default)
    {
        if (editor != 0)
            return SessionResult.Ok();
        if (!HasProject)
            return Refused("There is no project to edit.", LeftAsIs);
        if (IsLight)
            return Failure(Native.ErrReadOnlyProject, null, LeftAsIs);
        SessionResult? refused = RefuseWhenBusy(LeftAsIs);
        if (refused != null)
            return refused;
        string path = Path!; // a project with no editor has been opened from a file
        busy = true;
        RaiseChanged();
        using CancellationTokenSource source = CancellationTokenSource.CreateLinkedTokenSource(cancel);
        BeginOperation("Preparing", path, source); // reading the file for the first edit can last: shown with Cancel
        try
        {
            ProjectBackend.EditorOutcome outcome = await RunWorker(
                () => ProjectBackend.OpenEditor(path, MakeBridge(TrackProgress(progress), source.Token)),
                code => new ProjectBackend.EditorOutcome(code, 0, new List<SessionIssue>()));
            if (outcome.Code != 0)
                return Failure(outcome.Code, outcome.Issues, LeftAsIs);
            editor = outcome.Editor;
            return SessionResult.Ok(outcome.Issues);
        }
        finally
        {
            EndOperation();
            busy = false;
            RaiseChanged();
        }
    }

    // Records that an edit of the editor succeeded: the project becomes Dirty and the item lists are
    // read again from the editor. Called by the code that made the edit, never for a failed call.
    public void NotifyEdited()
    {
        if (editor == 0 || !HasProject || State == SessionState.Saving)
            return;
        State = SessionState.Dirty;
        RetireWorkingCopy(); // the copy the reads use shows the project before this edit
        RefreshItems();
        RaiseChanged();
    }

    // Sets the title through the backend (creates the editor first when needed).
    public async Task<SessionResult> SetTitleAsync(string title)
    {
        SessionResult ensured = await EnsureEditorAsync();
        if (!ensured.Succeeded)
            return ensured;
        if (busy)
            return Refused("Another operation is in progress.", LeftAsIs);
        int rc = ProjectBackend.SetTitle(editor, title);
        if (rc != 0)
            return Failure(rc, null, LeftAsIs);
        Title = title;
        NotifyEdited();
        return SessionResult.Ok();
    }

    // Runs one editor call (a loomora_editor_* function taking the editor handle and returning a
    // backend status) on the UI thread: the editor is created first when needed, a light project is
    // refused with its reason, and the project becomes Dirty only when the call succeeded (the dirty
    // flag is set by every editor call that works, never by one that fails). The call itself stays
    // with the code that knows its arguments; the session owns the handle and the state.
    public async Task<SessionResult> EditAsync(Func<nint, int> call)
    {
        SessionResult ensured = await EnsureEditorAsync();
        if (!ensured.Succeeded)
            return ensured;
        if (busy || State == SessionState.Saving || State == SessionState.Closing)
            return Refused("Another operation is in progress.", LeftAsIs);
        int rc = call(editor);
        if (rc != 0)
            return Failure(rc, null, LeftAsIs);
        NotifyEdited();
        return SessionResult.Ok();
    }

    // The dependents confirmation (FR-017): runs one editor call that changes or removes the item
    // (kind, id) and removes the results that depend on it only after the person confirmed.
    // `call` receives the editor handle and the confirm_dependents flag to pass (0 or 1).
    //  - Remove: loomora_editor_dependents lists what the removal takes with it before anything is done;
    //    when the list is empty the call runs at once with the flag 0.
    //  - Change: loomora_editor_dependents(change) does not know the new content, so the call is made
    //    first with the flag 0: the backend refuses it with LOOMORA_ERR_HAS_DEPENDENTS and changes nothing
    //    only for a field results depend on (data-model.md of spec 002, "Which changes count"), so the
    //    name, a label or available_length_mm never ask. The list is then read and asked.
    // `confirm` shows the dialog (DependentsDialog.AskAsync) and answers true for "Remove all";
    // the session itself holds no window. A refusal leaves the session untouched and the result is
    // Cancelled (nothing to report to the person). With the confirmation the call runs again with the
    // flag 1, in the same backend call as the removal.
    public async Task<SessionResult> EditWithDependentsAsync(Func<nint, int, int> call, int kind, uint id,
                                                             DependentsChange change,
                                                             Func<IReadOnlyList<DependentItem>, Task<bool>> confirm,
                                                             Func<Task<bool>>? beforeRemoval = null)
    {
        SessionResult ensured = await EnsureEditorAsync();
        if (!ensured.Succeeded)
            return ensured;
        SessionResult? refused = RefuseWhenBusy(LeftAsIs);
        if (refused != null)
            return refused;

        int confirmFlag = 0;
        if (change == DependentsChange.Remove)
        {
            int code = ProjectBackend.Dependents(editor, kind, id, Native.OpRemove, StringNames(), out List<DependentItem> list);
            if (code != 0)
                return Failure(code, null, LeftAsIs);
            if (list.Count > 0)
            {
                SessionResult? declined = await AskDependentsAsync(list, confirm);
                if (declined != null)
                    return declined;
                confirmFlag = 1;
            }
            // A removal that stops a running computation (FR-015) is confirmed after the dependents and before the removal:
            // a refusal removes nothing, a confirmation has stopped the run when the removal goes on.
            if (beforeRemoval != null)
            {
                if (!await beforeRemoval())
                    return SessionResult.Fail(Native.ErrCancelled, "The removal was cancelled.", LeftAsIs);
                SessionResult? busy = RefuseWhenBusy(LeftAsIs);
                if (busy != null)
                    return busy;
            }
        }

        int rc = call(editor, confirmFlag);
        if (rc == Native.ErrHasDependents && confirmFlag == 0)
        {
            int code = ProjectBackend.Dependents(editor, kind, id, Native.OpChange, StringNames(), out List<DependentItem> list);
            if (code != 0)
                return Failure(code, null, LeftAsIs);
            SessionResult? declined = await AskDependentsAsync(list, confirm);
            if (declined != null)
                return declined;
            rc = call(editor, 1);
        }
        if (rc != 0)
            return Failure(rc, null, LeftAsIs);
        NotifyEdited();
        return SessionResult.Ok();
    }

    // The names of the Strings of compute.json by identifier, for the dependents of kind String.
    private Dictionary<uint, string> StringNames() => JobsEntry.Strings(this).ToDictionary(s => s.Id, s => s.Name);

    // Asks through `confirm`; null when the person confirmed and the session can still be changed,
    // else the result to return (Cancelled for a "Cancel", Refused when another operation started meanwhile).
    private async Task<SessionResult?> AskDependentsAsync(IReadOnlyList<DependentItem> list,
                                                          Func<IReadOnlyList<DependentItem>, Task<bool>> confirm)
    {
        if (!await confirm(list))
            return SessionResult.Fail(Native.ErrCancelled, "The change was cancelled.", LeftAsIs);
        return RefuseWhenBusy(LeftAsIs); // the project could have been closed or saved while the dialog was open
    }

    // Save (path null: to the file the project was opened from or last saved to; only when there are
    // changes, and refused when that file changed on disk since it was opened or saved) or Save as (a path).
    // loomora_editor_save_path on a worker thread with the UI clock. The save is atomic: after a failure or a
    // cancellation the previous file is intact and the project is as it was. A light project cannot be saved (it has no
    // editor): the reason is the editor's.
    public async Task<SessionResult> SaveAsync(string? path = null, Action<ulong, ulong>? progress = null,
                                               CancellationToken cancel = default)
    {
        if (!HasProject)
            return Refused("There is no project to save.", PreviousFileIntact);
        if (IsLight)
            return Failure(Native.ErrReadOnlyProject, null, PreviousFileIntact);
        bool saveAs = path != null; // a path given by the caller: Save as (or the first save), recorded as a recent project
        if (path == null)
        {
            if (Path == null)
                return Refused("The project has no file name yet, so use Save as.", PreviousFileIntact);
            if (IsFileReadOnly)
                return Refused(FileReadOnlyReason, PreviousFileIntact + ChangesKept);
            if (State != SessionState.Dirty)
                return Refused("There are no changes to save.", PreviousFileIntact);
            path = Path;
            if (FileStamp.Changed(stamp, FileStamp.Read(path)))
                return Refused(ChangedOnDisk, PreviousFileIntact + ChangesKept);
        }
        SessionResult? refused = RefuseWhenBusy(PreviousFileIntact);
        if (refused != null)
            return refused;
        if (editor == 0) // Save as of a project opened for use: the editor is needed
        {
            SessionResult ensured = await EnsureEditorAsync(progress, cancel);
            if (!ensured.Succeeded)
                return ensured;
            // the session may have changed while the editor was being opened
            refused = RefuseWhenBusy(PreviousFileIntact);
            if (refused != null)
                return refused;
            if (!HasProject)
                return Refused("There is no project to save.", PreviousFileIntact);
        }
        SessionState before = State;
        string target = path;
        string modifiedAt = Clock.UtcTimestamp();
        nint editorHandle = editor;
        dirtyBeforeSave = before == SessionState.Dirty;
        State = SessionState.Saving;
        busy = true;
        RaiseChanged();
        bool saved = false;
        using CancellationTokenSource source = CancellationTokenSource.CreateLinkedTokenSource(cancel);
        BeginOperation("Saving", target, source);
        try
        {
#if LOOMORA_UI_TEST_DOUBLE
            // The lossy double of the UI battery (UiTest/LossyDouble.cs): the saved file loses one field.
            string? lossy = UiTest.LossyDouble.Apply(this, editorHandle);
            if (lossy != null)
                return Refused("The lossy double could not drop its field: " + lossy, PreviousFileIntact);
#endif
            ProjectBackend.SaveOutcome outcome = await RunWorker(
                () => ProjectBackend.Save(editorHandle, target, modifiedAt,
                                          MakeBridge(TrackProgress(progress), source.Token)),
                code => new ProjectBackend.SaveOutcome(code, null, new List<SessionIssue>()));
            if (outcome.Code != 0)
                return Failure(outcome.Code, outcome.Issues,
                               before == SessionState.Dirty ? PreviousFileIntact + ChangesKept : PreviousFileIntact);
            saved = true;
            // The saved file is now the project: read it again so the reader shows what was saved.
            // When that read fails, the old reader (the file as it was before) is kept and the
            // failure is reported as a warning: the save itself succeeded.
            List<SessionIssue> issues = outcome.Issues;
            if (outcome.Snapshot != null)
            {
                ProjectBackend.CloseReader(reader);
                reader = outcome.Snapshot.Reader;
                ResetStaged(); // the reader shows what the editor staged
                Title = outcome.Snapshot.Title;
                ProjectId = outcome.Snapshot.ProjectId;
                IsLight = outcome.Snapshot.IsLight;
            }
            else
            {
                issues.Add(new SessionIssue(1, 0, 0, "reader.stale", target,
                    "The project was saved, but the saved file could not be read again to refresh the view."));
            }
            Path = target;
            stamp = FileStamp.Read(target);
            RefreshItems();
            // The thumbnail of the saved image is written before the recent list is told of the save (Save As adds the
            // project to it, a plain Save only refreshes the rows that already show it).
            RecentThumbnails.Write(target, FirstImageThumbnail());
            if (saveAs)
                RecordRecent(target, Title);
            else
                RecentProjects.NotifyRowsChanged();
            return SessionResult.Ok(issues);
        }
        finally
        {
            EndOperation();
            State = saved ? SessionState.Open : before;
            dirtyBeforeSave = false;
            busy = false;
            RaiseChanged();
        }
    }

    // Export: a copy of the saved project written to `path` with a profile and a subset of results
    // (resultIds null: every result; an empty list is refused, it would export nothing). loomora_project_export_path
    // on a worker thread with the UI clock, progress and cancellation (Operation, CancelOperation or the token).
    // It reads the saved file and writes another one: the open project, its path and its dirty state never
    // change, and a refused, failed or cancelled export leaves the session as it was (the file is replaced
    // atomically, so an older file at `path` stays intact). The result's Issues are the warnings of the
    // backend report after a success and the cause after a failure. A full export from a light project is
    // refused by the backend (its message is the reason). A project with unsaved changes or no file yet is
    // refused: the export is made from the saved file and would leave the changes out.
    public async Task<SessionResult> ExportAsync(string path, ExportProfile profile,
                                                 IReadOnlyList<uint>? resultIds = null,
                                                 Action<ulong, ulong>? progress = null,
                                                 CancellationToken cancel = default)
    {
        if (!HasProject)
            return Refused("There is no project to export.", ExportLeftAsIs);
        if (string.IsNullOrWhiteSpace(path))
            return Refused("No destination file was given.", ExportLeftAsIs);
        if (resultIds != null && resultIds.Count == 0)
            return Refused("No result is selected.", ExportLeftAsIs);
        SessionResult? refused = RefuseWhenBusy(ExportLeftAsIs);
        if (refused != null)
            return refused;
        if (reader == 0 || IsDirty)
            return Refused("The project has changes that are not saved yet, and an export is made from the saved file. " +
                           "Save the project first.", ExportLeftAsIs);
        if (IsSameFile(path, Path))
            return Refused("The destination is the file of the open project. Choose another file.", ExportLeftAsIs);
        string target = path;
        string modifiedAt = Clock.UtcTimestamp();
        nint readerHandle = reader;
        uint[]? ids = resultIds?.ToArray();
        int backendProfile = profile == ExportProfile.Light ? Native.ProfileLight : Native.ProfileFull;
        busy = true;
        RaiseChanged();
        using CancellationTokenSource source = CancellationTokenSource.CreateLinkedTokenSource(cancel);
        BeginOperation("Exporting", target, source);
        try
        {
            ProjectBackend.ExportOutcome outcome = await RunWorker(
                () => ProjectBackend.Export(readerHandle, target, backendProfile, ids, modifiedAt,
                                            MakeBridge(TrackProgress(progress), source.Token)),
                code => new ProjectBackend.ExportOutcome(code, new List<SessionIssue>()));
            if (outcome.Code != 0)
                return Failure(outcome.Code, outcome.Issues, ExportLeftAsIs);
            return SessionResult.Ok(outcome.Issues);
        }
        finally
        {
            EndOperation();
            busy = false;
            RaiseChanged();
        }
    }

    private static bool IsSameFile(string path, string? open)
    {
        if (open == null)
            return false;
        try
        {
            return string.Equals(System.IO.Path.GetFullPath(path), System.IO.Path.GetFullPath(open),
                                 StringComparison.OrdinalIgnoreCase);
        }
        catch (Exception e) when (e is ArgumentException || e is NotSupportedException || e is IOException)
        {
            return false;
        }
    }

    // Close: releases both handles and returns to NoProject. The unsaved-changes prompt (save,
    // discard, cancel) is the caller's: it asks when HasUnsavedChanges, then calls this. Refused
    // while an operation is running (a save in progress is never abandoned half way).
    public bool Close()
    {
        if (busy || State == SessionState.Saving)
            return false;
        if (State == SessionState.NoProject)
            return true;
        State = SessionState.Closing;
        RaiseChanged();
        ReleaseHandles();
        Path = null;
        stamp = null;
        Title = string.Empty;
        ProjectId = null;
        IsLight = false;
        selection.Clear();
        items.Clear();
        State = SessionState.NoProject;
        RaiseChanged();
        return true;
    }

    // The unsaved-changes check that New, Open, Close, the window close and the quit run first. A
    // running operation is waited for (a save in progress is never abandoned); a project with no
    // unsaved change goes on at once, without asking. Otherwise `ask` shows the prompt (the UI owns
    // the dialog; the session depends on no window):
    //   Discard: the result succeeds and the caller goes on; the session itself is not touched, the
    //            action that follows (New, Open, Close, quit) replaces or releases the project, so a
    //            follow-up that is refused still finds the project as it was.
    //   Save:    SaveAsync runs (`saveAs` instead when the project has no file name yet: it shows the
    //            Save as picker and saves); the result succeeds only when the save succeeded. A save
    //            that fails or is cancelled returns its own failure, the project stays Dirty and the
    //            caller does not go on.
    //   Cancel:  the result is a cancellation: the caller stops and the project is as it was.
    // The caller goes on only when the result Succeeded.
    public async Task<SessionResult> ResolveUnsavedAsync(Func<Task<UnsavedChoice>> ask,
                                                         Func<Task<SessionResult>>? saveAs = null)
    {
        await WaitIdleAsync();
        if (!IsDirty)
            return SessionResult.Ok();
        UnsavedChoice choice = await ask();
        if (choice == UnsavedChoice.Discard)
            return SessionResult.Ok();
        if (choice == UnsavedChoice.Cancel)
            return SessionResult.Fail(Native.ErrCancelled, "The action was cancelled.", LeftAsIs);
        if (!IsDirty) // the state changed while the prompt was shown: nothing is left to save
            return SessionResult.Ok();
        if (Path != null && !IsFileReadOnly)
            return await SaveAsync();
        if (saveAs != null)
            return await saveAs();
        return Refused("The project has no file name yet, so use Save as.", PreviousFileIntact + ChangesKept);
    }

    // Completes when no operation is running (and no save is in progress), at once when none is.
    public async Task WaitIdleAsync()
    {
        while (IsRunning)
        {
            var idle = new TaskCompletionSource<bool>(TaskCreationOptions.RunContinuationsAsynchronously);
            EventHandler onChanged = (sender, e) =>
            {
                if (!IsRunning)
                    idle.TrySetResult(true);
            };
            Changed += onChanged;
            try
            {
                if (IsRunning)
                    await idle.Task;
            }
            finally
            {
                Changed -= onChanged;
            }
        }
    }

    private bool IsRunning => busy || State == SessionState.Saving;

    public void Dispose() => Close();

    // ---- internals ----

    private void ReleaseHandles()
    {
        ProjectBackend.CloseEditor(editor);
        ProjectBackend.CloseReader(reader);
        editor = 0;
        reader = 0;
        ResetStaged();
    }

    private void Adopt(IReadOnlyList<uint>[] lists)
    {
        items.Clear();
        for (int i = 0; i < Kinds.Length; i++)
            items[Kinds[i]] = lists[i];
    }

    // The lists come from the editor when there is one (it holds the staged edits), else the reader.
    private void RefreshItems()
    {
        var lists = new IReadOnlyList<uint>[Kinds.Length];
        for (int i = 0; i < Kinds.Length; i++)
            lists[i] = editor != 0 ? ProjectBackend.EditorIds(editor, Kinds[i])
                                   : ProjectBackend.ReaderIds(reader, Kinds[i]);
        Adopt(lists);
    }

    // Writes the recent-list thumbnail of the open project from its first image, then tells the recent list so that its
    // rows show it. A project with no file yet is not in the recent list: nothing is written.
    public void RefreshRecentThumbnail()
    {
        if (!HasProject || Path == null)
            return;
        RecentThumbnails.Write(Path, FirstImageThumbnail());
        RecentProjects.NotifyRowsChanged();
    }

    // Puts the project at the top of the recent list and writes the list into settings.json (never into the project
    // file). A project with no title is listed by its file name. The open or the save has already succeeded: when
    // settings.json cannot be written, the list keeps the entry in memory and the next change writes it.
    private void RecordRecent(string path, string title)
    {
        string name = string.IsNullOrWhiteSpace(title) ? System.IO.Path.GetFileNameWithoutExtension(path) : title;
        RecentProjects.Add(path, name);
        try
        {
            RecentProjects.Save();
        }
        catch (Exception e) when (e is IOException || e is UnauthorizedAccessException)
        {
            // kept in memory; the next Add, Remove or Save writes it
        }
    }

    private void RaiseChanged() => Changed?.Invoke(this, EventArgs.Empty);

    private void BeginOperation(string name, string path, CancellationTokenSource source)
    {
        Operation = new SessionOperation(name, path, source);
        OperationChanged?.Invoke(this, EventArgs.Empty);
    }

    private void EndOperation()
    {
        Operation = null;
        OperationChanged?.Invoke(this, EventArgs.Empty);
    }

    // The progress of the running operation: kept in Operation, then passed on to the caller's own
    // callback. Called on the UI context (the bridge posts it there).
    private Action<ulong, ulong> TrackProgress(Action<ulong, ulong>? progress) =>
        (done, total) =>
        {
            SessionOperation? operation = Operation;
            if (operation != null)
            {
                operation.Done = done;
                operation.Total = total;
                OperationChanged?.Invoke(this, EventArgs.Empty);
            }
            progress?.Invoke(done, total);
        };

    // Keeps the report of an Open. A cancellation keeps the previous report: nothing was learned about the file.
    private void Report(string path, SessionResult result, IReadOnlyList<string> notes)
    {
        if (result.Cancelled)
            return;
        LastReport = new SessionReport
        {
            Path = path,
            Succeeded = result.Succeeded,
            Reason = result.Reason,
            Issues = result.Issues,
            Notes = notes,
        };
        ReportChanged?.Invoke(this, EventArgs.Empty);
    }

    private SessionResult? RefuseWhenBusy(string unchanged)
    {
        if (busy || State == SessionState.Saving || State == SessionState.Closing)
            return Refused("Another operation is in progress.", unchanged);
        return null;
    }

    private static SessionResult Refused(string reason, string unchanged) =>
        SessionResult.Fail(ErrRefused, reason, unchanged);

    private static SessionResult Failure(int code, List<SessionIssue>? issues, string unchanged) =>
        SessionResult.Fail(code, ReasonOf(code, issues), unchanged, issues);

    // The reason of a failure: the first error of the report, else the text of the code.
    private static string ReasonOf(int code, List<SessionIssue>? issues)
    {
        if (code == ErrFileNotFound || code == ErrFolderNotFound || code == ErrFileInUse)
            return CodeText(code); // found by looking at the file system: clearer than the backend's I/O line
        SessionIssue? first = issues?.Find(i => i.IsError && i.Message.Length > 0);
        return first != null ? first.Message : CodeText(code);
    }

    // The text of an error code. Every code of loomora.h and the session's own refusals has a text. Only a code with no name shows its number.
    internal static string CodeText(int code)
    {
        switch (code)
        {
            case Native.ErrTooLong: return "The input is too long.";
            case Native.ErrCapacity: return "The result does not fit the space given for it.";
            case Native.ErrInvalid: return "The input is not valid.";
            case Native.ErrInternal: return "An unexpected internal error occurred.";
            case ErrRefused: return "The operation was refused.";
            case Native.ErrIo: return "The file could not be read or written.";
            case ErrFileNotFound: return "The file was not found.";
            case ErrFolderNotFound: return "The drive or folder was not found.";
            case ErrFileInUse: return "The file is in use by another program.";
            case ErrNotAProject: return "This file is not a Loomora project.";
            case ErrCorrupt: return "The project file is damaged.";
            case ErrUnsupportedVersion: return "This project was made by a newer version of Loomora.";
            case ErrUnsupportedFeature: return "This project needs a feature this version does not have.";
            case ErrBomb: return "The file was refused: it expands far beyond its size.";
            case Native.ErrNoMemory: return "There is not enough memory for this operation.";
            case Native.ErrReadOnlyProject: return "This project is a light copy and cannot be edited.";
            case Native.ErrCancelled: return "The operation was cancelled.";
            case Native.ErrTooLargeForPlatform: return "The file is too large for this platform.";
            case Native.ErrInvalidItem: return "The item is not valid.";
            case Native.ErrNotFound: return "The item or entry was not found.";
            case Native.ErrHasDependents: return "Other items depend on this one.";
            case Native.ErrAmbiguous: return "More than one item matches this request.";
            default:
                return "The operation failed (error " + code.ToString(CultureInfo.InvariantCulture) + ").";
        }
    }

    // Progress and cancel for one backend call: progress is posted to the UI context; the callback
    // answers "stop" as soon as the token is cancelled.
    private ProjectBackend.Bridge MakeBridge(Action<ulong, ulong>? progress, CancellationToken cancel)
    {
        Action<ulong, ulong>? post = null;
        if (progress != null)
        {
            SynchronizationContext? context = ui;
            post = (done, total) =>
            {
                if (context != null)
                    context.Post(_ => progress(done, total), null);
                else
                    progress(done, total);
            };
        }
        return new ProjectBackend.Bridge(post, cancel);
    }

    // Runs a backend call on a worker thread. A native or marshalling exception becomes a failure
    // (LOOMORA_ERR_INTERNAL) instead of escaping into the UI.
    private static Task<T> RunWorker<T>(Func<T> work, Func<int, T> onException) =>
        Task.Run(() =>
        {
            try
            {
                return work();
            }
            catch (Exception e) when (e is DllNotFoundException || e is BadImageFormatException ||
                                      e is EntryPointNotFoundException || e is OutOfMemoryException ||
                                      e is IOException)
            {
                return onException(Native.ErrInternal);
            }
        });
}

// The calls into Native.cs of the session: unsafe code kept out of the async methods above. Every
// method here is plain and synchronous; none touches the session object.
internal static unsafe class ProjectBackend
{
    private delegate long ByteReader(byte* buffer, nuint capacity);

    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    private delegate int ProgressCallback(nint user, ulong done, ulong total);

    // The native progress callback of one call (loomora_progress_fn): reports, and returns non-zero
    // to cancel. The delegate stays alive as long as the bridge.
    internal sealed class Bridge
    {
        private readonly Action<ulong, ulong>? report;
        private readonly CancellationToken cancel;
        private readonly ProgressCallback callback;

        internal Bridge(Action<ulong, ulong>? report, CancellationToken cancel)
        {
            this.report = report;
            this.cancel = cancel;
            callback = Invoke;
            Pointer = Marshal.GetFunctionPointerForDelegate(callback);
        }

        internal nint Pointer { get; }

        private int Invoke(nint user, ulong done, ulong total)
        {
            try
            {
                report?.Invoke(done, total);
                return cancel.IsCancellationRequested ? 1 : 0;
            }
            catch (Exception)
            {
                return cancel.IsCancellationRequested ? 1 : 0; // never let an exception cross into C
            }
        }

        internal void KeepAlive() => GC.KeepAlive(callback);
    }

    // A project read into private objects, installed in the session only when the whole call worked.
    internal sealed class Snapshot
    {
        internal nint Reader;
        internal string Title = string.Empty;
        internal string? ProjectId;
        internal bool IsLight;
        internal IReadOnlyList<uint>[] Items = Array.Empty<IReadOnlyList<uint>>();
    }

    internal sealed record OpenOutcome(int Code, Snapshot? Snapshot, List<SessionIssue> Issues);
    internal sealed record EditorOutcome(int Code, nint Editor, List<SessionIssue> Issues);
    internal sealed record ExportOutcome(int Code, List<SessionIssue> Issues);
    internal sealed record SaveOutcome(int Code, Snapshot? Snapshot, List<SessionIssue> Issues);

    private static readonly int[] Kinds =
        { Native.KindFrame, Native.KindLayout, Native.KindImage, Native.KindSpool, Native.KindResult };

    internal static OpenOutcome OpenReader(string path, Bridge bridge)
    {
        int rc = Native.ProjectOpenPath(path, bridge.Pointer, 0, out nint project, out nint report);
        bridge.KeepAlive();
        List<SessionIssue> issues = TakeReport(report);
        if (rc != 0)
        {
            if (project != 0)
                Native.ProjectClose(project);
            return new OpenOutcome(DiagnoseIo(rc, path), null, issues);
        }
        return new OpenOutcome(0, Describe(project), issues);
    }

    // The backend answers LOOMORA_ERR_IO for a missing file, a missing folder or drive, and a file another
    // program holds: this looks at the file system to tell them apart (the file is only tested for reading
    // and shared reading, never written). Any other code, and an I/O failure with no such cause, is kept.
    internal static int DiagnoseIo(int rc, string path)
    {
        if (rc != Native.ErrIo)
            return rc;
        try
        {
            string? folder = Path.GetDirectoryName(Path.GetFullPath(path));
            if (folder != null && !Directory.Exists(folder))
                return ProjectSession.ErrFolderNotFound;
            if (!File.Exists(path))
                return ProjectSession.ErrFileNotFound;
            using (File.Open(path, FileMode.Open, FileAccess.Read, FileShare.Read))
            {
            }
        }
        catch (FileNotFoundException)
        {
            return ProjectSession.ErrFileNotFound;
        }
        catch (DirectoryNotFoundException)
        {
            return ProjectSession.ErrFolderNotFound;
        }
        catch (IOException e) when ((e.HResult & 0xFFFF) == 32 || (e.HResult & 0xFFFF) == 33)
        {
            return ProjectSession.ErrFileInUse; // ERROR_SHARING_VIOLATION or ERROR_LOCK_VIOLATION
        }
        catch (Exception e) when (e is IOException || e is UnauthorizedAccessException ||
                                  e is ArgumentException || e is NotSupportedException)
        {
            // no clearer cause: the backend's code stands
        }
        return rc;
    }

    internal static bool IsReadOnlyFile(string? path)
    {
        if (path == null)
            return false;
        try
        {
            FileInfo info = new FileInfo(path);
            return info.Exists && info.IsReadOnly;
        }
        catch (Exception e) when (e is IOException || e is UnauthorizedAccessException ||
                                  e is ArgumentException || e is NotSupportedException)
        {
            return false;
        }
    }

    internal static EditorOutcome OpenEditor(string path, Bridge bridge)
    {
        int rc = Native.EditorOpenPath(path, bridge.Pointer, 0, out nint editor, out nint report);
        bridge.KeepAlive();
        List<SessionIssue> issues = TakeReport(report);
        if (rc != 0 && editor != 0)
        {
            Native.EditorClose(editor);
            editor = 0;
        }
        return new EditorOutcome(rc, editor, issues);
    }

    // Saves, then reads the saved file again (null snapshot when that second step fails: the save
    // itself has worked, and the caller keeps its old reader).
    internal static SaveOutcome Save(nint editor, string path, string modifiedAt, Bridge bridge)
    {
        int rc = Native.EditorSavePath(editor, path, modifiedAt, 0, bridge.Pointer, 0, out nint report);
        bridge.KeepAlive();
        List<SessionIssue> issues = TakeReport(report);
        if (rc != 0)
            return new SaveOutcome(rc, null, issues);
        int readRc = Native.ProjectOpenPath(path, 0, 0, out nint project, out nint readReport);
        if (readReport != 0)
            Native.ReportFree(readReport);
        if (readRc != 0)
        {
            if (project != 0)
                Native.ProjectClose(project);
            return new SaveOutcome(0, null, issues);
        }
        return new SaveOutcome(0, Describe(project), issues);
    }

    // Writes the export (the backend replaces the file atomically). ids null: every result.
    internal static ExportOutcome Export(nint reader, string path, int profile, uint[]? ids, string modifiedAt,
                                         Bridge bridge)
    {
        int rc;
        nint report;
        fixed (uint* pointer = ids)
            rc = Native.ProjectExportPath(reader, path, profile, ids == null ? null : pointer,
                                          ids == null ? 0 : (nuint)ids.Length, modifiedAt, 0, bridge.Pointer, 0,
                                          out report);
        bridge.KeepAlive();
        List<SessionIssue> issues = TakeReport(report);
        if (rc == Native.ErrIo && FolderMissing(path))
            rc = ProjectSession.ErrFolderNotFound;
        return new ExportOutcome(rc, issues);
    }

    internal static bool FolderMissing(string path)
    {
        try
        {
            string? folder = Path.GetDirectoryName(Path.GetFullPath(path));
            return folder != null && !Directory.Exists(folder);
        }
        catch (Exception e) when (e is IOException || e is ArgumentException || e is NotSupportedException)
        {
            return false;
        }
    }

    internal static int CreateEditor(byte[] random16, string title, string createdAt, out nint editor)
    {
        fixed (byte* random = random16)
            return Native.EditorCreate(random, title, createdAt, out editor);
    }

    internal static int SetTitle(nint editor, string title) => Native.EditorSetTitle(editor, title);

    internal static void CloseEditor(nint editor)
    {
        if (editor != 0)
            Native.EditorClose(editor);
    }

    // Taken with the lock of the block sources, so that a block is never read from a closing reader.
    internal static void CloseReader(nint reader)
    {
        if (reader == 0)
            return;
        lock (BlockSources.ReaderLock)
            Native.ProjectClose(reader);
    }

    internal static IReadOnlyList<uint> ReaderIds(nint reader, int kind)
    {
        if (reader == 0)
            return Array.Empty<uint>();
        long count = Native.ProjectIds(reader, kind, null, 0);
        if (count <= 0)
            return Array.Empty<uint>();
        var ids = new uint[count];
        fixed (uint* pointer = ids)
        {
            long written = Native.ProjectIds(reader, kind, pointer, (nuint)ids.Length);
            if (written != count)
                return Array.Empty<uint>();
        }
        return ids;
    }

    // What `operation` on the item would remove (loomora_editor_dependents: fixed nail sets, Strings, then results), with
    // their names: the Strings from `stringNames` (compute.json), the others from the editor. Returns 0 or a negative
    // backend code (then `list` is empty).
    internal static int Dependents(nint editor, int kind, uint id, int operation, Dictionary<uint, string> stringNames,
                                   out List<DependentItem> list)
    {
        list = new List<DependentItem>();
        long count = Native.EditorDependents(editor, kind, id, operation, null, 0);
        if (count < 0)
            return (int)count;
        if (count == 0)
            return 0;
        var pairs = new uint[count * 2];
        fixed (uint* pointer = pairs)
        {
            long written = Native.EditorDependents(editor, kind, id, operation, pointer, (nuint)count);
            if (written < 0)
                return (int)written;
            count = Math.Min(count, written);
        }
        var names = new Dictionary<int, Dictionary<uint, string>>();
        for (int i = 0; i < count; i++)
        {
            int itemKind = (int)pairs[2 * i];
            uint itemId = pairs[2 * i + 1];
            if (!names.TryGetValue(itemKind, out Dictionary<uint, string>? ofKind))
                names[itemKind] = ofKind = itemKind == Native.KindString ? stringNames : EditorNames(editor, itemKind);
            list.Add(new DependentItem(itemKind, itemId,
                                       ofKind.TryGetValue(itemId, out string? name) ? name : string.Empty));
        }
        return 0;
    }

    // The names of the items of a kind from the editor's items JSON, by identifier.
    private static Dictionary<uint, string> EditorNames(nint editor, int kind)
    {
        var names = new Dictionary<uint, string>();
        byte[]? json = ReadBytes((buffer, capacity) => Native.EditorItemsJson(editor, kind, buffer, capacity));
        if (json == null)
            return names;
        try
        {
            using JsonDocument document = JsonDocument.Parse(json);
            if (document.RootElement.ValueKind != JsonValueKind.Array)
                return names;
            foreach (JsonElement item in document.RootElement.EnumerateArray())
                if (item.ValueKind == JsonValueKind.Object && item.TryGetProperty("id", out JsonElement id) &&
                    id.TryGetUInt32(out uint value) && item.TryGetProperty("name", out JsonElement name) &&
                    name.ValueKind == JsonValueKind.String)
                    names[value] = name.GetString() ?? string.Empty;
        }
        catch (JsonException)
        {
            // an unreadable list gives no names: the dialog then shows the kind and the identifier
        }
        return names;
    }

    // The identifiers of a kind from the editor's items JSON, in display order.
    internal static IReadOnlyList<uint> EditorIds(nint editor, int kind)
    {
        byte[]? json = ReadBytes((buffer, capacity) => Native.EditorItemsJson(editor, kind, buffer, capacity));
        var ids = new List<uint>();
        if (json == null)
            return ids;
        try
        {
            using JsonDocument document = JsonDocument.Parse(json);
            if (document.RootElement.ValueKind != JsonValueKind.Array)
                return ids;
            foreach (JsonElement item in document.RootElement.EnumerateArray())
                if (item.ValueKind == JsonValueKind.Object && item.TryGetProperty("id", out JsonElement id) &&
                    id.TryGetUInt32(out uint value))
                    ids.Add(value);
        }
        catch (JsonException)
        {
            // an unreadable list is shown as empty, never as an exception
        }
        return ids;
    }

    // The manifest fields and the item lists of an open reader (which the snapshot then owns).
    private static Snapshot Describe(nint project)
    {
        var snapshot = new Snapshot { Reader = project, IsLight = Native.ProjectIsLight(project) == 1 };
        byte[]? manifest = ReadBytes((buffer, capacity) => Native.ProjectManifest(project, buffer, capacity));
        if (manifest != null)
        {
            try
            {
                using JsonDocument document = JsonDocument.Parse(manifest);
                JsonElement root = document.RootElement;
                if (root.TryGetProperty("title", out JsonElement title) && title.ValueKind == JsonValueKind.String)
                    snapshot.Title = title.GetString() ?? string.Empty;
                if (root.TryGetProperty("project_id", out JsonElement id) && id.ValueKind == JsonValueKind.String)
                    snapshot.ProjectId = id.GetString();
            }
            catch (JsonException)
            {
                // the title stays empty
            }
        }
        snapshot.Items = new IReadOnlyList<uint>[Kinds.Length];
        for (int i = 0; i < Kinds.Length; i++)
            snapshot.Items[i] = ReaderIds(project, Kinds[i]);
        return snapshot;
    }

    // Reads the lines of a report (then frees it): field 1 code, 2 entry path, 3 message.
    internal static List<SessionIssue> TakeReport(nint report)
    {
        var issues = new List<SessionIssue>();
        if (report == 0)
            return issues;
        long count = Native.ReportCount(report);
        for (long i = 0; i < count; i++)
        {
            if (Native.ReportIssue(report, (nuint)i, out int severity, out int kind, out uint id) != 0)
                continue;
            issues.Add(new SessionIssue(severity, kind, id, ReportText(report, i, 1), ReportText(report, i, 2),
                                        ReportText(report, i, 3)));
        }
        Native.ReportFree(report);
        return issues;
    }

    private static string ReportText(nint report, long index, int field)
    {
        byte[]? bytes = ReadBytes((buffer, capacity) =>
            Native.ReportText(report, (nuint)index, field, buffer, capacity));
        return bytes == null ? string.Empty : System.Text.Encoding.UTF8.GetString(bytes);
    }

    // The two-call convention of the C API: the length needed, then the bytes. Null on an error.
    private static byte[]? ReadBytes(ByteReader read)
    {
        long needed = read(null, 0);
        if (needed < 0)
            return null;
        var bytes = new byte[needed];
        if (needed == 0)
            return bytes;
        fixed (byte* pointer = bytes)
        {
            long written = read(pointer, (nuint)bytes.Length);
            return written == needed ? bytes : null;
        }
    }
}
