// The progress of the workshop (spec 004, T080): one record per result of a project, read and written through
// loomora_progress_load and loomora_progress_save. The folder is the "progress" subfolder of the application data
// (AppData.Root), never the folder of the project. The file name is the backend's (progress-<project id>-<result
// id>.json, core/src/workshop/workshop.cpp): this code gives only the folder. Calls run on a worker thread, one after
// another in the order they were asked, and a load waits for the saves asked before it, so a result reopened after a
// step change reads the step saved last. Source: tasks.md T080, core/include/loomora_workshop.h.
using System;
using System.Collections.Generic;
using System.IO;
using System.Threading.Tasks;
using Loomora.WinUI.Services;

namespace Loomora.WinUI.Session;

// The record of one result as loaded. Code 0 when a record was read (Step and Bookmarks are its values); otherwise
// the backend code: LOOMORA_ERR_NOT_FOUND when no record exists, LOOMORA_ERR_CORRUPT when it is refused.
internal sealed record WorkshopProgressRecord(int Code, ulong Step, IReadOnlyList<ulong> Bookmarks)
{
    public bool Found => Code == 0;
}

internal static unsafe class WorkshopProgress
{
    // The most bookmarks one record keeps (LOOMORA_PROGRESS_MAX_BOOKMARKS).
    public const int MaxBookmarks = 256;

    private static readonly object Gate = new object();
    private static Task queue = Task.CompletedTask;

    // The folder of the records. The first save creates it; a load of a missing folder finds no record.
    public static string Folder => Path.Combine(AppData.Root, "progress");

    // Loads the record of a result of the project. A null project identifier is refused as invalid, nothing is read.
    public static Task<WorkshopProgressRecord> LoadAsync(string? projectId, uint resultId) =>
        Enqueue(() => Load(projectId, resultId));

    // Saves the step and the bookmarks of a result, with the time of the call (Clock, UTC). The bookmarks are copied
    // now, so a later change does not reach this save. Returns the backend code (0 when the record is written).
    public static Task<int> SaveAsync(string? projectId, uint resultId, ulong step, IReadOnlyList<ulong> bookmarks)
    {
        string updatedAt = Clock.UtcTimestamp();
        ulong[] marks = new ulong[bookmarks.Count];
        for (int i = 0; i < marks.Length; i++)
            marks[i] = bookmarks[i];
        return Enqueue(() => Save(projectId, resultId, step, marks, updatedAt));
    }

    // Queues work behind the work asked before it, on the thread pool; the UI thread only awaits the result.
    private static Task<T> Enqueue<T>(Func<T> work)
    {
        lock (Gate)
        {
            Task<T> task = queue.ContinueWith(_ => work(), TaskScheduler.Default);
            queue = task;
            return task;
        }
    }

    private static WorkshopProgressRecord Load(string? projectId, uint resultId)
    {
        if (projectId == null)
            return new WorkshopProgressRecord(Native.ErrInvalid, 0, Array.Empty<ulong>());
        Native.LoomoraProgress state = default;
        int rc = Native.ProgressLoad(Folder, projectId, resultId, &state);
        if (rc != 0)
            return new WorkshopProgressRecord(rc, 0, Array.Empty<ulong>());
        if (state.BookmarkCount > MaxBookmarks)
            return new WorkshopProgressRecord(Native.ErrCorrupt, 0, Array.Empty<ulong>());
        int count = (int)state.BookmarkCount;
        ulong[] marks = new ulong[count];
        for (int i = 0; i < count; i++)
            marks[i] = state.Bookmarks[i];
        return new WorkshopProgressRecord(0, state.Step, marks);
    }

    private static int Save(string? projectId, uint resultId, ulong step, ulong[] bookmarks, string updatedAt)
    {
        if (projectId == null || bookmarks.Length > MaxBookmarks)
            return Native.ErrInvalid;
        try
        {
            Directory.CreateDirectory(Folder);
        }
        catch (Exception e) when (e is IOException || e is UnauthorizedAccessException)
        {
            return Native.ErrIo;
        }
        Native.LoomoraProgress state = default;
        state.Step = step;
        state.BookmarkCount = (uint)bookmarks.Length;
        for (int i = 0; i < bookmarks.Length; i++)
            state.Bookmarks[i] = bookmarks[i];
        return Native.ProgressSave(Folder, projectId, resultId, &state, updatedAt);
    }
}
