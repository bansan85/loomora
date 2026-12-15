// Runs the window steps of one scenario (contracts/ui-test-mode.md) against the main window, in the
// process, on the UI thread: finds each control by automation id, acts through the peers, waits
// for idle, reads the value back through the same peers, and writes one result line per check.
//
// The application process runs a segment of the scenario: the steps from `first` to the end. What
// needs another process is a host call to the supervisor (UiTestSupervisor.cs): the file steps
// (lock, unlock, expect_file, expect_no_file, expect_pdf_text) and the close of the application itself (close,
// restart), which the supervisor judges from outside by watching the process exit.
//
// Dialogs: `answer` arms a button name; a monitor looks at the open popups of the window and
// presses that button of the next ContentDialog that shows. `pick` arms the answer of the next
// file or folder picker (PickerHook). An armed answer nothing used is a FAIL line.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.Json;
using System.Threading.Tasks;
using Loomora.WinUI.Prototype;
using Microsoft.UI.Dispatching;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;

namespace Loomora.WinUI.UiTest;

internal sealed partial class ScenarioRunner
{
    internal const int DefaultTimeoutMs = 5000;
    private const int WindowReadyTimeoutMs = 10000;
    internal const int CloseTimeoutMs = 10000;
    private const int AnswerSettleMs = 2000;

    // A dialog just answered takes a moment to finish closing; the command that showed it ignores any
    // request until then (one command at a time), so the next step waits this long after an answer.
    private const int DialogClosingMs = 600;
    private DateTime _lastAnswer = DateTime.MinValue;

    private static readonly string[] StepKinds =
    {
        "go", "set", "invoke", "pick", "answer", "expect", "expect_disabled", "expect_enabled", "expect_absent", "expect_list",
        "expect_file", "expect_no_file", "expect_pdf_text", "restart", "lock", "unlock", "close", "launch", "drop", "wait",
        "timer", "timer_stop", "heartbeat", "second_window", "expect_progress", "delete", "expect_first_window_theme",
        "expect_named", "expect_live", "expect_announced", "expect_tab_order", "expect_focus", "tap"
    };

    [LibraryImport("user32.dll", EntryPoint = "PostMessageW")]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static partial bool PostMessage(nint window, uint message, nuint wParam, nint lParam);

    private const uint WmSysCommand = 0x0112;
    private const nuint ScClose = 0xF060;

    private readonly JsonDocument _document;
    private readonly Window _window;
    private readonly ResultLines _lines;
    private readonly string _workDirectory;
    private readonly int _first;
    private readonly HostLink _host;
    private readonly Queue<(string Label, string Button)> _answers = new Queue<(string, string)>();
    private readonly Dictionary<string, Stopwatch> _timers = new Dictionary<string, Stopwatch>();
    private Heartbeat? _heartbeat;
    private string _currentStep = string.Empty; // "<n> <step text>" of the step being run, for the heartbeat report

    internal string Name { get; }

    private ScenarioRunner(JsonDocument document, string name, Window window, ResultLines lines,
                           string workDirectory, int first, HostLink host)
    {
        _document = document;
        Name = name;
        _window = window;
        _lines = lines;
        _workDirectory = workDirectory;
        _first = first;
        _host = host;
        UiaClient.WindowHandle = WinRT.Interop.WindowNative.GetWindowHandle(window);
    }

    // A scenario that was read and has the right shape: a name, a `files` list and a `steps` list.
    internal sealed class Loaded
    {
        internal JsonDocument Document { get; }
        internal string Name { get; }
        internal string Folder { get; }

        internal Loaded(JsonDocument document, string name, string folder)
        {
            Document = document;
            Name = name;
            Folder = folder;
        }
    }

    // Reads and checks the scenario file; on a problem returns null and says why (usage error).
    internal static Loaded? Load(string path, out string error)
    {
        error = string.Empty;
        try
        {
            byte[] bytes = File.ReadAllBytes(path);
            JsonDocument document = JsonDocument.Parse(bytes);
            JsonElement root = document.RootElement;
            if (root.ValueKind != JsonValueKind.Object)
            {
                error = "the scenario must be a JSON object";
                return null;
            }
            if (!root.TryGetProperty("steps", out JsonElement steps) || steps.ValueKind != JsonValueKind.Array)
            {
                error = "the scenario has no \"steps\" array";
                return null;
            }
            if (root.TryGetProperty("files", out JsonElement files) && files.ValueKind != JsonValueKind.Array)
            {
                error = "\"files\" must be an array";
                return null;
            }
            if (root.TryGetProperty("deny_write_folders", out JsonElement deniedFolders) &&
                deniedFolders.ValueKind != JsonValueKind.Array)
            {
                error = "\"deny_write_folders\" must be an array";
                return null;
            }
            string? seamError = GpuReportSeam.Validate(root);
            if (seamError != null)
            {
                error = seamError;
                return null;
            }
            string name = Path.GetFileNameWithoutExtension(path);
            if (root.TryGetProperty("name", out JsonElement nameElement) &&
                nameElement.ValueKind == JsonValueKind.String && nameElement.GetString()!.Length != 0)
                name = nameElement.GetString()!;
            return new Loaded(document, name, Path.GetDirectoryName(Path.GetFullPath(path)) ?? ".");
        }
        catch (Exception e) when (e is IOException || e is UnauthorizedAccessException || e is JsonException)
        {
            error = "cannot read the scenario " + path + ": " + e.Message;
            return null;
        }
    }

    internal static ScenarioRunner Create(Loaded scenario, Window window, ResultLines lines,
                                          string workDirectory, int first, HostLink host) =>
        new ScenarioRunner(scenario.Document, scenario.Name, window, lines, workDirectory, first, host);

    // The label of a step in the result lines: its number in the scenario and its kind.
    internal static string StepLabel(int index, string kind) =>
        index.ToString("00", System.Globalization.CultureInfo.InvariantCulture) + "-" +
        (kind.Length != 0 ? kind : "unknown");

    internal static string KindOf(JsonElement step)
    {
        if (step.ValueKind == JsonValueKind.Object)
        {
            foreach (string kind in StepKinds)
            {
                if (step.TryGetProperty(kind, out _))
                    return kind;
            }
        }
        return string.Empty;
    }

    internal static string KindList => string.Join(", ", StepKinds);

    internal static int TimeoutOf(JsonElement step, int fallback)
    {
        if (step.TryGetProperty("timeout_ms", out JsonElement timeoutElement) &&
            timeoutElement.ValueKind == JsonValueKind.Number && timeoutElement.TryGetInt32(out int given) && given > 0)
            return given;
        return fallback;
    }

    // Runs the steps from the first of the segment, in order. A failed step does not stop the run:
    // the later steps still report.
    internal async Task RunAsync()
    {
        _ = MonitorDialogsAsync();
        await WaitForWindowReadyAsync();
        await StartLiveEventsIfNeededAsync();
        GpuReportSeam.InstallIfAsked(_document.RootElement);
        int index = 0;
        foreach (JsonElement step in _document.RootElement.GetProperty("steps").EnumerateArray())
        {
            index++;
            if (index < _first)
                continue;
            await RunStepAsync(step, index);
        }
    }

    // The commands of the title bar need the XAML root of the window: a command that runs before the window is
    // loaded returns without doing anything. The first step waits for the root (a person cannot press a button
    // of a window that is not shown yet).
    private async Task WaitForWindowReadyAsync()
    {
        DateTime end = DateTime.UtcNow.AddMilliseconds(WindowReadyTimeoutMs);
        while (!(_window.Content is FrameworkElement { IsLoaded: true, XamlRoot: not null }) && DateTime.UtcNow < end)
            await Task.Delay(20);
        await IdleAsync();
    }

    // The answers and picks that nothing used, as FAIL lines (end of the segment, window closed).
    internal void FlushUnused()
    {
        while (_answers.Count > 0)
        {
            (string label, string button) = _answers.Dequeue();
            _lines.FailExpected(Name, label, "answer", "a dialog to press " + Quote(button), "no dialog");
        }
        PickerHook.FlushUnused();
    }

    private async Task RunStepAsync(JsonElement step, int index)
    {
        string kind = KindOf(step);
        string label = StepLabel(index, kind);
        _currentStep = index.ToString(CultureInfo.InvariantCulture) + " " + step.GetRawText();
        if (kind.Length == 0)
        {
            _lines.Fail(Name, label, "step.kind: expected one of " + KindList + ", read " + step.GetRawText());
            return;
        }
        int timeout = TimeoutOf(step, DefaultTimeoutMs);
        if (kind is "go" or "set" or "invoke" or "launch" or "drop")
            UiaClient.ClearLiveEvents(); // `expect_announced` sees the events of the last action only

        try
        {
            switch (kind)
            {
                case "expect_named":
                    await ExpectNamedAsync(step, label, timeout);
                    break;
                case "expect_live":
                    await ExpectLiveAsync(step, label, timeout);
                    break;
                case "expect_announced":
                    await ExpectAnnouncedAsync(step, label, timeout);
                    break;
                case "expect_tab_order":
                    await ExpectTabOrderAsync(step, label, timeout);
                    break;
                case "expect_focus":
                    await ExpectFocusAsync(step, label, timeout);
                    break;
                case "tap":
                    await TapAsync(step, label, timeout);
                    break;
                case "go":
                    await GoAsync(step, label, timeout);
                    await SettleAnswersAsync();
                    break;
                case "set":
                    await SetAsync(step, label, timeout);
                    await SettleAnswersAsync();
                    break;
                case "invoke":
                    await InvokeAsync(step, label, timeout);
                    await SettleAnswersAsync();
                    break;
                case "pick":
                    {
                        JsonElement path = step.GetProperty("pick");
                        PickerHook.Arm(label, path.ValueKind == JsonValueKind.Null
                                                  ? null
                                                  : Path.GetFullPath(Path.Combine(_workDirectory, path.GetString()!)));
                        break;
                    }
                case "wait":
                    // A pause for what the page does after an action returned (a save that refills a list).
                    await Task.Delay(Math.Clamp(step.GetProperty("wait").GetInt32(), 0, 10000));
                    break;
                case "answer":
                    _answers.Enqueue((label, step.GetProperty("answer").GetString()!));
                    break;
                case "expect":
                    await ExpectAsync(step, label, timeout);
                    break;
                case "expect_disabled":
                    await ExpectDisabledAsync(step, label, timeout);
                    break;
                case "expect_enabled":
                    await ExpectEnabledAsync(step, label, timeout);
                    break;
                case "expect_absent":
                    await ExpectAbsentAsync(step, label, timeout);
                    break;
                case "expect_list":
                    await ExpectListAsync(step, label, timeout);
                    break;
                case "close":
                case "restart":
                    await CloseAsync(index, label);
                    break;
                case "launch":
                    await HostAsync(index, label); // the supervisor starts the second instance
                    await SettleAnswersAsync();
                    break;
                case "drop":
                    DropFile(step, label);
                    await SettleAnswersAsync();
                    break;
                case "timer":
                    StartTimer(step);
                    break;
                case "timer_stop":
                    StopTimer(step, label);
                    break;
                case "heartbeat":
                    HeartbeatStep(step, label);
                    break;
                case "expect_first_window_theme":
                    ExpectFirstWindowTheme(step, label);
                    break;
                default: // lock, unlock, expect_file, expect_no_file, expect_pdf_text, expect_progress, second_window
                    await HostAsync(index, label);
                    break;
            }
        }
        catch (PeerException e)
        {
            _lines.Fail(Name, label, kind + ": expected the action to be accepted, read " + e.Message);
        }
        catch (Exception e) when (e is InvalidOperationException || e is KeyNotFoundException || e is FormatException)
        {
            _lines.Fail(Name, label, kind + ": expected a well-formed step, read " + e.Message);
        }
    }

    // ---- timing (SC-004) ----

    // `{"timer": "<name>"}` starts (or restarts) a named stopwatch.
    private void StartTimer(JsonElement step)
    {
        _timers[step.GetProperty("timer").GetString()!] = Stopwatch.StartNew();
    }

    // `{"timer_stop": "<name>", "max_ms": N}` stops it: PASS when it ran at most N ms (any time passes
    // without max_ms), FAIL otherwise; the line gives the measured time either way.
    private void StopTimer(JsonElement step, string label)
    {
        string name = step.GetProperty("timer_stop").GetString()!;
        if (!_timers.Remove(name, out Stopwatch? watch))
        {
            _lines.FailExpected(Name, label, "timer." + name, "a timer started in this part of the scenario",
                                "no such timer");
            return;
        }
        long elapsed = watch.ElapsedMilliseconds;
        string measured = elapsed.ToString(CultureInfo.InvariantCulture) + " ms";
        if (!step.TryGetProperty("max_ms", out JsonElement limit) || !limit.TryGetInt32(out int max))
            _lines.Pass(Name, label, "timer." + name + " took " + measured);
        else if (elapsed <= max)
            _lines.Pass(Name, label, "timer." + name + " took " + measured + " (limit " + max + " ms)");
        else
            _lines.FailExpected(Name, label, "timer." + name, "at most " + max + " ms", measured);
    }

    // `{"heartbeat": "start"}` begins to watch the UI thread, `{"heartbeat": "check", "max_ms": N}` ends it:
    // FAIL when the longest time between two ticks of the dispatcher timer was above N ms (UiTest/Heartbeat.cs).
    private void HeartbeatStep(JsonElement step, string label)
    {
        string action = step.GetProperty("heartbeat").GetString()!;
        _heartbeat ??= new Heartbeat(_window.DispatcherQueue, () => _currentStep);
        if (action == "start")
        {
            _heartbeat.Start();
            return;
        }
        if (action != "check" || !_heartbeat.Running)
        {
            _lines.FailExpected(Name, label, "heartbeat", "start, then check", action + (action == "check" ? " without start" : ""));
            return;
        }
        long longest = _heartbeat.Stop();
        int max = step.TryGetProperty("max_ms", out JsonElement limit) && limit.TryGetInt32(out int given) ? given : 1000;
        string measured = longest.ToString(CultureInfo.InvariantCulture) + " ms";
        _lines.Note("heartbeat: longest gap " + measured + " during step " + _heartbeat.LongestGapStep);
        if (longest <= max)
            _lines.Pass(Name, label, "the UI thread was never blocked more than " + max + " ms (longest gap " + measured + ")");
        else
            _lines.FailExpected(Name, label, "heartbeat", "the UI thread blocked at most " + max + " ms", measured);
    }

    // `{"expect_first_window_theme": "Dark"}`: the theme (Default, Light or Dark) of the content of the main window when
    // this application process was about to show it, so a setting applied only after the first window is shown fails.
    private void ExpectFirstWindowTheme(JsonElement step, string label)
    {
        string wanted = step.GetProperty("expect_first_window_theme").GetString()!;
        string read = UiTestMode.FirstWindowTheme;
        if (read == wanted)
            _lines.Pass(Name, label, "the first window of this session had the theme " + wanted);
        else
            _lines.FailExpected(Name, label, "first-window-theme", wanted, read.Length != 0 ? read : "none read");
    }

    // Drops the file on the main window as a file drag and drop does (UiTest/FileDrop.cs).
    private void DropFile(JsonElement step, string label)
    {
        string given = step.GetProperty("drop").GetString()!;
        string path = Path.GetFullPath(Path.Combine(_workDirectory, given));
        if (!File.Exists(path))
            throw new PeerException("the file " + given + " does not exist in the work directory");
        try
        {
            FileDrop.Drop(WinRT.Interop.WindowNative.GetWindowHandle(_window), path);
            _lines.Pass(Name, label, "dropped " + given + " on the main window");
        }
        catch (PeerException e) when (FileDrop.IsNoTarget(e) && ShellWindow.Current is ShellWindow shell)
        {
            // The window registers no OLE target the runner can reach: the Drop handler's own method
            // runs with the same paths. It is not awaited (the real drop does not wait for the open,
            // and the unsaved-changes prompt it may show is answered by a later `answer` step).
            _ = shell.OpenDroppedAsync(new[] { path });
            _lines.Pass(Name, label, "dropped " + given + " on the main window (no OLE drop target was " +
                                     "reachable: the handler method of the drop was called directly)");
        }
    }

    // The supervisor does the step and answers when it is done.
    private async Task HostAsync(int index, string label)
    {
        if (!await _host.CallAsync(index, label))
            _lines.Fail(Name, label, "host: expected the supervisor to answer, read no answer");
    }

    // Asks the main window to close the way its close button does (the system close command, so the
    // window's own closing handler and its unsaved-changes prompt run), then hands over to the
    // supervisor, which watches whether the process exits. An armed `answer` responds to a prompt.
    private async Task CloseAsync(int index, string label)
    {
        nint handle = WinRT.Interop.WindowNative.GetWindowHandle(_window);
        PostMessage(handle, WmSysCommand, ScClose, 0);
        await HostAsync(index, label);
    }

    // ---- dialogs ----

    // Looks at the open popups of the window and presses the armed button of the next dialog.
    private async Task MonitorDialogsAsync()
    {
        while (true)
        {
            await Task.Delay(50);
            if (_answers.Count != 0)
                TryAnswer();
        }
    }

    private void TryAnswer()
    {
        XamlRoot? root = _window.Content?.XamlRoot;
        if (root == null)
            return;
        foreach (var popup in VisualTreeHelper.GetOpenPopupsForXamlRoot(root))
        {
            if (popup.Child == null)
                continue;
            var buttons = new List<Button>();
            bool isDialog = false;
            Peers.CollectButtons(popup.Child, buttons, ref isDialog);
            if (!isDialog)
                continue;
            (string label, string name) = _answers.Peek();
            Button? wanted = buttons.Find(b => b.Content is string text && text == name);
            if (wanted == null)
            {
                var names = new List<string>();
                foreach (Button b in buttons)
                    if (b.Content is string text && text.Length != 0)
                        names.Add(Quote(text));
                if (names.Count == 0)
                    return; // a dialog still opening or already closing shows no button text: looked at again
                _answers.Dequeue();
                _lines.FailExpected(Name, label, "answer", "a dialog button " + Quote(name),
                                    "buttons " + string.Join(", ", names));
                return;
            }
            if (!Peers.IsEnabled(wanted))
                return; // not usable yet (the dialog is still opening): looked at again
            _answers.Dequeue();
            _lastAnswer = DateTime.UtcNow;
            try
            {
                Peers.Invoke(wanted);
                _lines.Pass(Name, label, "the dialog was answered with " + Quote(name));
            }
            catch (PeerException e)
            {
                _lines.FailExpected(Name, label, "answer", "the button " + Quote(name) + " pressed", e.Message);
            }
            return;
        }
    }

    // After an action that may open a dialog: waits (a little) until the armed answers are used, so
    // the next step sees the window as the answer left it.
    private async Task SettleAnswersAsync()
    {
        DateTime end = DateTime.UtcNow.AddMilliseconds(AnswerSettleMs);
        while (_answers.Count != 0 && DateTime.UtcNow < end)
            await Task.Delay(50);
        TimeSpan closing = _lastAnswer.AddMilliseconds(DialogClosingMs) - DateTime.UtcNow;
        if (closing > TimeSpan.Zero)
            await Task.Delay(closing);
        await IdleAsync();
    }

    // ---- the window steps ----

    private async Task GoAsync(JsonElement step, string label, int timeout)
    {
        string id = step.GetProperty("go").GetString()!;
        FrameworkElement? item = await FindAsync(id, timeout);
        if (item == null)
        {
            NotFound(label, id, timeout);
            return;
        }
        if (!Peers.IsEnabled(item))
        {
            _lines.FailExpected(Name, label, id, "an available item", "unavailable");
            return;
        }
        if (Peers.SupportsSelectionItem(item))
            Peers.Select(item);
        else
            Peers.Invoke(item);
        await IdleAsync();
        _lines.Pass(Name, label, "went to " + id);
    }

    private async Task SetAsync(JsonElement step, string label, int timeout)
    {
        string id = step.GetProperty("set").GetString()!;
        JsonElement value = step.GetProperty("value");
        FrameworkElement? element = await FindAsync(id, timeout);
        if (element == null)
        {
            NotFound(label, id, timeout);
            return;
        }
        if (value.ValueKind == JsonValueKind.True || value.ValueKind == JsonValueKind.False)
        {
            bool on = value.ValueKind == JsonValueKind.True;
            if (Peers.SupportsToggle(element))
                Peers.SetToggle(element, on);
            else if (on && Peers.SupportsSelectionItem(element))
                Peers.Select(element); // a radio button
            else
                throw new PeerException("the control has no toggle or selection peer");
        }
        else if (Peers.CanSetValue(element))
        {
            await Peers.SetValueAsync(element, Peers.Text(value));
        }
        else
        {
            try
            {
                await Peers.SelectByNameAsync(element, Peers.Text(value)); // a combo box or a list
            }
            catch (PeerException e)
            {
                throw new PeerException(e.Message + "; the control is " + Peers.Describe(element));
            }
        }
        await IdleAsync();
        _lines.Pass(Name, label, "set " + id + " to " + Peers.Text(value));
    }

    private async Task InvokeAsync(JsonElement step, string label, int timeout)
    {
        string id = step.GetProperty("invoke").GetString()!;
        FrameworkElement? element = await FindAsync(id, timeout);
        if (element == null)
        {
            NotFound(label, id, timeout);
            return;
        }
        await HideMenuAsync(element, timeout);
        Peers.Invoke(element);
        // A button of a dialog (its template parts) closes the dialog, which takes a moment to finish closing, as
        // after an `answer`: the next step waits for it (SettleAnswersAsync).
        if (element is Button { Name: "PrimaryButton" or "SecondaryButton" or "CloseButton" })
            _lastAnswer = DateTime.UtcNow;
        await IdleAsync();
        _lines.Pass(Name, label, "invoked " + id);
    }

    // A button that holds a menu (Button.Flyout) keeps the menu open after an invoke, since nothing here light dismisses it
    // as a click elsewhere does for a person. An open menu is hidden, and the step waits for its Closed event (or the
    // timeout), so the invoke that follows opens it again with its current items.
    private static async Task HideMenuAsync(FrameworkElement element, int timeoutMs)
    {
        if (element is not Button { Flyout: { IsOpen: true } menu })
            return;
        var closed = new TaskCompletionSource<bool>(TaskCreationOptions.RunContinuationsAsynchronously);
        void OnClosed(object? sender, object args) => closed.TrySetResult(true);
        menu.Closed += OnClosed;
        try
        {
            menu.Hide();
            await Task.WhenAny(closed.Task, Task.Delay(timeoutMs));
        }
        finally
        {
            menu.Closed -= OnClosed;
        }
    }

    // Compares the control with "value", or, with "contains": "<text>" instead of "value" (the form of
    // contracts/ui-test-mode.md), looks for the text as a substring ("contains": true with "value" does
    // the same). The control is read again until the timeout of the step ends (a notice appears after
    // the work that raised it, a computation takes longer).
    private async Task ExpectAsync(JsonElement step, string label, int timeout)
    {
        string id = step.GetProperty("expect").GetString()!;
        if (!step.TryGetProperty("value", out _) && !step.TryGetProperty("contains", out _))
        {
            await ExpectShownAsync(id, label, timeout);
            return;
        }
        bool contains = false;
        JsonElement wanted;
        if (step.TryGetProperty("contains", out JsonElement flag) && flag.ValueKind == JsonValueKind.String)
        {
            contains = true;
            wanted = flag;
        }
        else
        {
            contains = flag.ValueKind == JsonValueKind.True;
            wanted = step.GetProperty("value");
        }
        string expected = Peers.Text(wanted);
        FrameworkElement? element = await FindAsync(id, timeout);
        if (element == null)
        {
            NotFound(label, id, timeout);
            return;
        }
        DateTime end = DateTime.UtcNow.AddMilliseconds(timeout);
        string read = await Peers.ReadAsync(element);
        while (!Matches(read, expected, contains) && DateTime.UtcNow < end)
        {
            await Task.Delay(50);
            read = await Peers.ReadAsync(element);
        }
        if (Matches(read, expected, contains))
            _lines.Pass(Name, label, id + (contains ? " contains " : " reads ") + Quote(expected));
        else
            _lines.FailExpected(Name, label, id, (contains ? "text containing " : "") + Quote(expected),
                                Quote(read));
    }

    // `expect` without `value` or `contains`: the control is there and shown (not collapsed) within the timeout.
    private async Task ExpectShownAsync(string id, string label, int timeout)
    {
        FrameworkElement? element = await FindAsync(id, timeout, shownOnly: true);
        if (element == null)
            NotFound(label, id, timeout);
        else
            _lines.Pass(Name, label, id + " is shown");
    }

    // `{"tap": "<id>"[, "at": {"x": fx, "y": fy}]}`: a tap on a stage at a point given as fractions of its width and height
    // (the centre when `at` is absent). The pointer cannot be sent to a window that may not be in front, so the step gives the
    // point to the handler the stage's own Tapped event calls (as `drop` calls the drop handler when no OLE target is reachable).
    private async Task TapAsync(JsonElement step, string label, int timeout)
    {
        string id = step.GetProperty("tap").GetString()!;
        FrameworkElement? element = await FindAsync(id, timeout, shownOnly: true);
        if (element == null)
        {
            NotFound(label, id, timeout);
            return;
        }
        if (element is not JobStage stage)
        {
            _lines.FailExpected(Name, label, id, "a stage", element.GetType().Name);
            return;
        }
        double x = 0.5;
        double y = 0.5;
        if (step.TryGetProperty("at", out JsonElement at))
        {
            x = at.GetProperty("x").GetDouble();
            y = at.GetProperty("y").GetDouble();
        }
        stage.TapAt(x, y);
        _lines.Pass(Name, label, "tapped " + id + " at " + x.ToString(CultureInfo.InvariantCulture) + ", "
                                 + y.ToString(CultureInfo.InvariantCulture));
    }

    private static bool Matches(string read, string expected, bool contains) =>
        contains ? read.Contains(expected, StringComparison.Ordinal) : read == expected;

    // The rows of a list in order, cell by cell. A row is an array of cells, or a text compared with
    // the cells of the row joined by one space. Empty cells are left out on both sides.
    private async Task ExpectListAsync(JsonElement step, string label, int timeout)
    {
        string id = step.GetProperty("expect_list").GetString()!;
        JsonElement rows = step.GetProperty("rows");
        FrameworkElement? element = await FindAsync(id, timeout);
        if (element == null)
        {
            NotFound(label, id, timeout);
            return;
        }
        if (element is not ItemsControl list)
        {
            _lines.FailExpected(Name, label, id, "a list", element.GetType().Name);
            return;
        }
        DateTime end = DateTime.UtcNow.AddMilliseconds(Math.Min(timeout, 3000));
        string problem;
        while (true)
        {
            problem = await CompareRowsAsync(list, rows);
            if (problem.Length == 0 || DateTime.UtcNow >= end)
                break;
            await Task.Delay(100);
        }
        if (problem.Length == 0)
            _lines.Pass(Name, label, id + " shows " + rows.GetArrayLength() + " rows as expected");
        else
            _lines.Fail(Name, label, id + ": " + problem);
    }

    // The empty string when the rows match, else what differs ("expected x, read y").
    private async Task<string> CompareRowsAsync(ItemsControl list, JsonElement rows)
    {
        int wanted = rows.GetArrayLength();
        if (list.Items.Count != wanted)
            return "expected " + wanted + " rows, read " + list.Items.Count;
        int i = 0;
        foreach (JsonElement row in rows.EnumerateArray())
        {
            DependencyObject? container = list.ContainerFromIndex(i);
            if (container == null && list is ListViewBase view)
            {
                view.ScrollIntoView(list.Items[i]); // a row outside the window has no container yet
                await IdleAsync();
                container = list.ContainerFromIndex(i);
            }
            if (container == null)
                return "expected row " + (i + 1) + " to be shown, read no row";
            List<string> cells = Peers.Texts(container);
            string expectedText;
            string readText;
            if (row.ValueKind == JsonValueKind.Array)
            {
                var expectedCells = new List<string>();
                foreach (JsonElement cell in row.EnumerateArray())
                {
                    string text = Peers.Text(cell);
                    if (text.Length != 0)
                        expectedCells.Add(text);
                }
                expectedText = Format(expectedCells);
                readText = Format(cells);
            }
            else
            {
                expectedText = Quote(Peers.Text(row));
                readText = Quote(string.Join(" ", cells));
            }
            if (expectedText != readText)
                return "row " + (i + 1) + ": expected " + expectedText + ", read " + readText;
            i++;
        }
        return string.Empty;
    }

    private static string Format(List<string> cells) => "[" + string.Join(", ", cells.ConvertAll(Quote)) + "]";

    // Disabled, named, with the reason in the help text, and an invoke is refused.
    private async Task ExpectDisabledAsync(JsonElement step, string label, int timeout)
    {
        string id = step.GetProperty("expect_disabled").GetString()!;
        string reason = step.TryGetProperty("reason", out JsonElement reasonElement)
            ? reasonElement.GetString() ?? string.Empty
            : string.Empty;
        FrameworkElement? element = await FindAsync(id, timeout);
        if (element == null)
        {
            NotFound(label, id, timeout);
            return;
        }
        var problems = new StringBuilder();
        if (Peers.IsEnabled(element))
            problems.Append("enabled; ");
        if (Peers.Name(element).Length == 0)
            problems.Append("no accessible name; ");
        string help = Peers.HelpText(element);
        if (help.Length == 0 || (reason.Length != 0 && !help.Contains(reason, StringComparison.Ordinal)))
            problems.Append("help text " + Quote(help) + "; ");
        try
        {
            Peers.Invoke(element);
            problems.Append("invoke accepted; ");
        }
        catch (PeerException)
        {
            // refused, as expected
        }
        if (problems.Length == 0)
            _lines.Pass(Name, label, id + " is disabled, named, with its reason, and refuses invoke");
        else
            _lines.FailExpected(Name, label, id, "disabled, named, reason " + Quote(reason) + ", invoke refused",
                                problems.ToString().TrimEnd(' ', ';'));
    }

    // Found, then enabled: the mirror of expect_disabled (no reason and no invoke here, an optional part of the help text). The enabled
    // state is waited for up to the timeout, because a page can enable a control a moment after it is shown
    // (ComputePage validates its inputs 200 ms after a change).
    private async Task ExpectEnabledAsync(JsonElement step, string label, int timeout)
    {
        string id = step.GetProperty("expect_enabled").GetString()!;
        FrameworkElement? element = await FindAsync(id, timeout);
        if (element == null)
        {
            NotFound(label, id, timeout);
            return;
        }
        DateTime end = DateTime.UtcNow.AddMilliseconds(timeout);
        while (!Peers.IsEnabled(element) && DateTime.UtcNow < end)
            await Task.Delay(50);
        if (!Peers.IsEnabled(element))
        {
            _lines.FailExpected(Name, label, id, "enabled", "disabled");
            return;
        }
        // The optional "help" is a part of the help text the enabled control must have (its mode: Save or Save as). It is
        // read again until the timeout ends, because the help text follows the end of the action that changes it (a save).
        string help = step.TryGetProperty("help", out JsonElement helpElement) ? helpElement.GetString() ?? string.Empty : string.Empty;
        string read = Peers.HelpText(element);
        while (help.Length != 0 && !read.Contains(help, StringComparison.Ordinal) && DateTime.UtcNow < end)
        {
            await Task.Delay(50);
            read = Peers.HelpText(element);
        }
        if (help.Length == 0 || read.Contains(help, StringComparison.Ordinal))
            _lines.Pass(Name, label, id + " is enabled");
        else
            _lines.FailExpected(Name, label, id, "enabled, help text containing " + Quote(help), "help text " + Quote(read));
    }

    // Not found within the timeout: the mirror of expect_enabled (no reason and no invoke here). The control is looked
    // up until the timeout ends, so a control that appears a moment after a change is caught. A collapsed control is
    // absent, as it is for a UI Automation client.
    private async Task ExpectAbsentAsync(JsonElement step, string label, int timeout)
    {
        string id = step.GetProperty("expect_absent").GetString()!;
        FrameworkElement? element = await FindAsync(id, timeout, shownOnly: true);
        if (element == null)
            _lines.Pass(Name, label, id + " is absent");
        else
            _lines.FailExpected(Name, label, id, "absent", "present");
    }

    private void NotFound(string label, string id, int timeout)
    {
        _lines.FailExpected(Name, label, id, "the control present",
                            "not found within " + timeout + " ms");
    }

    private static string Quote(string text) => "\"" + text + "\"";

    // The control with this id, looked up again until it exists or the timeout ends. With `shownOnly`, a control that is
    // collapsed (itself or an ancestor) does not count as found.
    private async Task<FrameworkElement?> FindAsync(string id, int timeoutMs, bool shownOnly = false)
    {
        DateTime end = DateTime.UtcNow.AddMilliseconds(timeoutMs);
        while (true)
        {
            if (_window.Content is DependencyObject root)
            {
                FrameworkElement? found = Peers.Find(root, id);
                if (found != null && (!shownOnly || Peers.IsShown(found)))
                    return found;
                // The items of a menu and the controls of a dialog live in an open popup, outside the tree of the page.
                if (_window.Content.XamlRoot is XamlRoot xamlRoot)
                {
                    foreach (var popup in VisualTreeHelper.GetOpenPopupsForXamlRoot(xamlRoot))
                    {
                        found = popup.Child == null ? null : Peers.Find(popup.Child, id);
                        if (found != null && (!shownOnly || Peers.IsShown(found)))
                            return found;
                    }
                }
            }
            if (DateTime.UtcNow >= end)
                return null;
            await Task.Delay(50);
        }
    }

    // Completes when the UI thread has handled what was queued before (layout, bindings, events).
    private Task IdleAsync()
    {
        var done = new TaskCompletionSource<bool>();
        if (!_window.DispatcherQueue.TryEnqueue(DispatcherQueuePriority.Low, () => done.SetResult(true)))
            done.SetResult(true);
        return done.Task;
    }
}
