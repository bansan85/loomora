// The work of a page that must run in order: each call starts when the call before it has ended, and returns its own result.
// The support editor stores its changes through it, so that a tab switch or a leave waits for a store in progress.
using System;
using System.Threading.Tasks;

namespace Loomora.WinUI.Prototype;

internal sealed class SerialWork
{
    // The last call started. A new call waits for it.
    private Task _last = Task.CompletedTask;

    // Starts the work once the call before it has ended, and returns the result of this work. An exception of an earlier work
    // is raised by this call, and its work does not run.
    public Task<bool> Run(Func<Task<bool>> work)
    {
        Task<bool> call = RunAfter(_last, work);
        _last = call;
        return call;
    }

    private static async Task<bool> RunAfter(Task previous, Func<Task<bool>> work)
    {
        await previous;
        return await work();
    }
}
