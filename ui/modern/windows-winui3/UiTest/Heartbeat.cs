// The heartbeat of the --ui-test mode (SC-004): a timer of the UI thread's own dispatcher ticks every
// 100 ms and keeps the longest time between two ticks. While the UI thread is blocked nothing ticks, so
// the longest gap is the longest time the window did not respond (plus at most one period).
// `{"heartbeat": "start"}` begins a measure, `{"heartbeat": "check", "max_ms": N}` ends it
// (contracts/ui-test-mode.md); the measure runs on the UI thread only, so it needs no lock.
using System.Diagnostics;
using Microsoft.UI.Dispatching;

namespace Loomora.WinUI.UiTest;

internal sealed class Heartbeat
{
    private const int PeriodMs = 100;

    private readonly DispatcherQueueTimer _timer;
    private readonly Stopwatch _clock = new Stopwatch();
    private long _lastTickMs;
    private long _longestGapMs;

    internal Heartbeat(DispatcherQueue queue)
    {
        _timer = queue.CreateTimer();
        _timer.Interval = System.TimeSpan.FromMilliseconds(PeriodMs);
        _timer.IsRepeating = true;
        _timer.Tick += (sender, e) => Tick();
    }

    internal bool Running => _timer.IsRunning;

    // Begins a measure: the longest gap is reset.
    internal void Start()
    {
        _clock.Restart();
        _lastTickMs = 0;
        _longestGapMs = 0;
        _timer.Start();
    }

    // Ends the measure and returns the longest gap in milliseconds, the time since the last tick included.
    internal long Stop()
    {
        Tick();
        _timer.Stop();
        return _longestGapMs;
    }

    private void Tick()
    {
        long now = _clock.ElapsedMilliseconds;
        long gap = now - _lastTickMs;
        if (gap > _longestGapMs)
            _longestGapMs = gap;
        _lastTickMs = now;
    }
}
