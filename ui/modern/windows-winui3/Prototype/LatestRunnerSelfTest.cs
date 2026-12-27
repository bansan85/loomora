// The checks of LatestRunner that need no UI: a request runs the job, a request made during a run makes one more run, and a
// failed run leaves the runner usable. The jobs return a completed task, so each call finishes before it returns. Called by
// Settings.SelfTest. Each failing check is added to the list as a sentence.
using System;
using System.Collections.Generic;
using System.Threading;
using System.Threading.Tasks;

namespace Loomora.WinUI.Prototype;

internal static class LatestRunnerSelfTest
{
    internal static void Run(List<string> failures)
    {
        CheckSingleRequest(failures);
        CheckRequestDuringRun(failures);
        CheckRequestsDuringRun(failures);
        CheckSuperseded(failures);
        CheckRequestAfterRun(failures);
        CheckFailedRun(failures);
        CheckWaitWhenIdle(failures);
        CheckWaitDuringRun(failures);
        CheckWaitCancelled(failures);
    }

    private static void CheckWaitWhenIdle(List<string> failures)
    {
        var runner = new LatestRunner(_ => Task.CompletedTask);
        Expect(failures, runner.WaitForIdleAsync(CancellationToken.None).IsCompletedSuccessfully,
            "a wait made while no run is in progress completes at once");
    }

    private static void CheckWaitDuringRun(List<string> failures)
    {
        var gate = new TaskCompletionSource();
        int runs = 0;
        var runner = new LatestRunner(_ =>
        {
            runs++;
            return runs == 1 ? gate.Task : Task.CompletedTask;
        });
        _ = runner.RequestAsync();
        Task waited = runner.WaitForIdleAsync(CancellationToken.None);
        Expect(failures, !waited.IsCompleted, "a wait made during a run does not complete before the run ends");
        _ = runner.RequestAsync();
        gate.SetResult();
        Expect(failures, waited.IsCompleted && runs == 2,
            "a wait made during a run completes once the run and the request made during it have ended");
    }

    private static void CheckWaitCancelled(List<string> failures)
    {
        var gate = new TaskCompletionSource();
        var runner = new LatestRunner(_ => gate.Task);
        _ = runner.RequestAsync();
        using var cancel = new CancellationTokenSource();
        cancel.Cancel();
        Task cancelled = runner.WaitForIdleAsync(cancel.Token);
        Expect(failures, cancelled.IsCanceled, "a wait whose token is cancelled ends cancelled");
        gate.SetResult();
    }

    private static void CheckSingleRequest(List<string> failures)
    {
        int runs = 0;
        var runner = new LatestRunner(_ =>
        {
            runs++;
            return Task.CompletedTask;
        });
        _ = runner.RequestAsync();
        Expect(failures, runs == 1, "a request runs the job once");
    }

    private static void CheckRequestDuringRun(List<string> failures)
    {
        int runs = 0;
        var runner = new LatestRunner(run =>
        {
            runs++;
            if (runs == 1)
                _ = run.RequestAsync();
            return Task.CompletedTask;
        });
        _ = runner.RequestAsync();
        Expect(failures, runs == 2, "a request made during a run runs the job once more");
    }

    private static void CheckRequestsDuringRun(List<string> failures)
    {
        int runs = 0;
        var runner = new LatestRunner(run =>
        {
            runs++;
            if (runs == 1)
            {
                _ = run.RequestAsync();
                _ = run.RequestAsync();
                _ = run.RequestAsync();
            }
            return Task.CompletedTask;
        });
        _ = runner.RequestAsync();
        Expect(failures, runs == 2, "three requests made during a run still run the job once more");
    }

    private static void CheckSuperseded(List<string> failures)
    {
        int runs = 0;
        bool before = true;
        bool after = false;
        var runner = new LatestRunner(run =>
        {
            runs++;
            if (runs == 1)
            {
                before = run.Superseded;
                _ = run.RequestAsync();
                after = run.Superseded;
            }
            return Task.CompletedTask;
        });
        _ = runner.RequestAsync();
        Expect(failures, !before, "Superseded is false before a request made during the run");
        Expect(failures, after, "Superseded is true after a request made during the run");
    }

    private static void CheckRequestAfterRun(List<string> failures)
    {
        int runs = 0;
        var runner = new LatestRunner(_ =>
        {
            runs++;
            return Task.CompletedTask;
        });
        _ = runner.RequestAsync();
        _ = runner.RequestAsync();
        Expect(failures, runs == 2, "a request made after a run completed starts a new run");
        Expect(failures, !runner.Superseded, "Superseded is false once a run completed");
    }

    private static void CheckFailedRun(List<string> failures)
    {
        int runs = 0;
        var runner = new LatestRunner(_ =>
        {
            runs++;
            if (runs == 1)
                throw new InvalidOperationException("the first run fails");
            return Task.CompletedTask;
        });
        Task failed = runner.RequestAsync();
        Expect(failures, failed.IsFaulted, "a job that throws faults the returned task");
        Task later = runner.RequestAsync();
        Expect(failures, later.Status == TaskStatus.RanToCompletion && runs == 2,
            "a request after a failed run runs the job again");
    }

    private static void Expect(List<string> failures, bool condition, string what)
    {
        if (!condition)
            failures.Add("latest runner, " + what);
    }
}
