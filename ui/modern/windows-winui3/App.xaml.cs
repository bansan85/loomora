// Application object of the Windows Modern UI: creates the main window, marks the first drawn
// frame and, in probe mode, ends the program 2 seconds after the window is shown.
using System;
using Microsoft.UI.Dispatching;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Media;

namespace Loomora.WinUI;

public partial class App : Application
{
    private MainWindow? _window;
    private Prototype.ShellWindow? _shell;
    private DispatcherQueueTimer? _exitTimer;

    public App()
    {
        InitializeComponent();
        UnhandledException += (sender, e) =>
        {
            Console.Error.WriteLine("loomora: unhandled exception: " + e.Exception);
            Probe.ExitStatus = 1;
        };
    }

    protected override void OnLaunched(LaunchActivatedEventArgs args)
    {
        CompositionTarget.Rendering += OnFirstFrame;
        if (!Probe.Enabled)
        {
            // Normal start: the interface prototype (spec 003), no backend call.
            // Set before the window exists: the input windows are filtered at their creation.
            if (!Prototype.PostedWheelFilter.Install())
                Console.Error.WriteLine("loomora: the wheel turns posted by a touchpad driver are not filtered");
            _shell = new Prototype.ShellWindow();
            _shell.Activate();
            // The path of the command line (or one redirected from a second launch while the window
            // was being made) is opened through the session, after the unsaved prompt when needed.
            if (Session.Activation.TakeStartupPath() is string startupPath)
                _ = Session.Activation.OpenPathAsync(startupPath);
            return;
        }
        _window = new MainWindow(Probe.HasInput ? Probe.Input : null);
        _window.Activate();
        if (Probe.Enabled)
        {
            _exitTimer = _window.DispatcherQueue.CreateTimer();
            _exitTimer.Interval = TimeSpan.FromMilliseconds(Probe.ExitDelayMs);
            _exitTimer.IsRepeating = false;
            _exitTimer.Tick += (sender, e) => FinishProbe();
            _exitTimer.Start();
        }
    }

    // The first frame drawn after the window was activated.
    private static void OnFirstFrame(object? sender, object e)
    {
        CompositionTarget.Rendering -= OnFirstFrame;
        Probe.MarkDisplayed();
    }

    // Probe mode ends here: the line is built from what the controls hold now.
    private void FinishProbe()
    {
        if (_window != null)
            Probe.Emit(_window.InputText, _window.GreetingTextValue, _window.EolWarningShown);
        _window?.Close();
        Exit();
    }
}
