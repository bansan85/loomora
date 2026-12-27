// Runs a job for the latest request only. At most one run is in progress, and a request made during a run makes exactly
// one more run after it. The job reads Superseded to stop early when a newer request waits. Not thread-safe: call
// RequestAsync and read Superseded on one thread (the UI thread for JobStage).
using System;
using System.Threading;
using System.Threading.Tasks;

namespace Loomora.WinUI.Prototype;

internal sealed class LatestRunner
{
    private readonly Func<LatestRunner, Task> _job;
    private bool _running;
    private bool _requested;
    // Completed when the runs of the current call end: the wait of WaitForIdleAsync.
    private TaskCompletionSource _idle = new TaskCompletionSource();

    // The job runs once per run and receives this runner.
    public LatestRunner(Func<LatestRunner, Task> job)
    {
        _job = job;
    }

    // True while a request made after the current run started is waiting.
    public bool Superseded => _requested;

    // Starts a run when none is in progress, and runs the job again for each request that waits. Called while a run is in
    // progress, it returns at once. The task faults with the exception of the job. The runner then accepts requests again,
    // and a request made during the failed run waits for the next call.
    public async Task RequestAsync()
    {
        _requested = true;
        if (_running)
            return;
        _running = true;
        _idle = new TaskCompletionSource();
        try
        {
            while (_requested)
            {
                _requested = false;
                await _job(this);
            }
        }
        finally
        {
            _running = false;
            _idle.SetResult();
        }
    }

    // Completes when no run is in progress, at once when none is. A run made meanwhile is waited for too. The wait ends cancelled
    // when ct is cancelled, and the run goes on.
    public Task WaitForIdleAsync(CancellationToken ct) => _running ? _idle.Task.WaitAsync(ct) : Task.CompletedTask;
}
