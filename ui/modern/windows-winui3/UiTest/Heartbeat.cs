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
    private readonly System.Func<string> _currentStep;
    private string _lastTickStep = string.Empty;
    private string _longestStep = string.Empty;
    private string _longestStartStep = string.Empty;

    // `currentStep` names the scenario step being run (number and text); it is read on the UI thread at each tick.
    internal Heartbeat(DispatcherQueue queue, System.Func<string> currentStep)
    {
        _currentStep = currentStep;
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
        _lastTickStep = _currentStep();
        _longestStep = _lastTickStep;
        _longestStartStep = _lastTickStep;
        _timer.Start();
    }

    // "<n> <action text>" of the step during which the longest gap ended (the step in which the thread was
    // released), and of the step in which the gap began when it is another one.
    internal string LongestGapStep =>
        _longestStartStep == _longestStep ? _longestStep : _longestStep + " (the gap began in step " + _longestStartStep + ")";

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
        string step = _currentStep();
        if (gap > _longestGapMs)
        {
            _longestGapMs = gap;
            _longestStep = step;
            _longestStartStep = _lastTickStep;
        }
        _lastTickMs = now;
        _lastTickStep = step;
    }
}
