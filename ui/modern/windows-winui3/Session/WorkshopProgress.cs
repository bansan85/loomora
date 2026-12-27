// The progress of the workshop (spec 004, T080): the step of each result of a project, read and written through
// loomora_progress_load and loomora_progress_save. The folder is the "progress" subfolder of the application data
// (AppData.Root), never the folder of the project. The file name is the backend's (progress-<project id>-<result
// id>.json, core/src/workshop/workshop.cpp): this code gives only the folder. The bookmarks live in the project file
// (WorkshopBookmarks), so a record keeps none. Calls run on a worker thread, one after another in the order they were
// asked, and a load waits for the saves asked before it, so a result reopened after a step change reads the step saved
// last. Source: tasks.md T080, core/include/loomora_workshop.h.
using System;
using System.IO;
using System.Threading.Tasks;
using Loomora.WinUI.Services;

namespace Loomora.WinUI.Session;

// The record of one result as loaded. Code 0 when a record was read (Step is its value); otherwise the backend code:
// LOOMORA_ERR_NOT_FOUND when no record exists, LOOMORA_ERR_CORRUPT when it is refused.
internal sealed record WorkshopProgressRecord(int Code, ulong Step)
{
    public bool Found => Code == 0;
}

internal static unsafe class WorkshopProgress
{
    private static readonly object Gate = new object();
    private static Task queue = Task.CompletedTask;

    // The folder of the records. The first save creates it; a load of a missing folder finds no record.
    public static string Folder => Path.Combine(AppData.Root, "progress");

    // Loads the record of a result of the project. A null project identifier is refused as invalid, nothing is read.
    public static Task<WorkshopProgressRecord> LoadAsync(string? projectId, uint resultId) =>
        Enqueue(() => Load(projectId, resultId));

    // Saves the step of a result, with the time of the call (Clock, UTC). Returns the backend code (0 when the record is
    // written).
    public static Task<int> SaveAsync(string? projectId, uint resultId, ulong step)
    {
        string updatedAt = Clock.UtcTimestamp();
        return Enqueue(() => Save(projectId, resultId, step, updatedAt));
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
            return new WorkshopProgressRecord(Native.ErrInvalid, 0);
        Native.LoomoraProgress state = default;
        int rc = Native.ProgressLoad(Folder, projectId, resultId, &state);
        if (rc != 0)
            return new WorkshopProgressRecord(rc, 0);
        return new WorkshopProgressRecord(0, state.Step);
    }

    private static int Save(string? projectId, uint resultId, ulong step, string updatedAt)
    {
        if (projectId == null)
            return Native.ErrInvalid;
        try
        {
            Directory.CreateDirectory(Folder);
        }
        catch (Exception e) when (e is IOException || e is UnauthorizedAccessException)
        {
            return Native.ErrIo;
        }
        // The bookmark count stays 0: the record keeps no bookmark.
        Native.LoomoraProgress state = default;
        state.Step = step;
        return Native.ProgressSave(Folder, projectId, resultId, &state, updatedAt);
    }
}
