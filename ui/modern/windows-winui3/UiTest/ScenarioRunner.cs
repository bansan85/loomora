// Runs one scenario (contracts/ui-test-mode.md) against the main window, in the process, on the
// UI thread: finds each control by automation id, acts through the peers, waits for idle, reads
// the value back through the same peers, and writes one result line per check.
//
// Skeleton (T026): argument handling, scenario loading, the step loop, the common steps (go, set,
// invoke, expect, expect_disabled) and the result lines. The steps that need the session, the
// dialogs or the produced files (pick, answer, expect_list, expect_file, restart) report SKIP
// until their tasks wire them. Automation ids of the navigation items are "nav.<page>".
using System;
using System.Collections.Generic;
using System.IO;
using System.Text;
using System.Text.Json;
using System.Threading.Tasks;
using Microsoft.UI.Dispatching;
using Microsoft.UI.Xaml;

namespace Loomora.WinUI.UiTest;

internal sealed class ScenarioRunner
{
    internal const int DefaultTimeoutMs = 5000;
    private const string NavigationPrefix = "nav.";

    private static readonly string[] StepKinds =
    {
        "go", "set", "invoke", "pick", "answer", "expect", "expect_disabled", "expect_list",
        "expect_file", "restart"
    };

    private readonly JsonDocument _document;
    private readonly string _scenarioFolder;
    private readonly Window _window;
    private readonly ResultLines _lines;
    private readonly string _workDirectory;

    internal string Name { get; }

    private ScenarioRunner(JsonDocument document, string name, string scenarioFolder, Window window,
                           ResultLines lines, string workDirectory)
    {
        _document = document;
        Name = name;
        _scenarioFolder = scenarioFolder;
        _window = window;
        _lines = lines;
        _workDirectory = workDirectory;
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

    internal static ScenarioRunner Create(Loaded scenario, Window window, ResultLines lines, string workDirectory) =>
        new ScenarioRunner(scenario.Document, scenario.Name, scenario.Folder, window, lines, workDirectory);

    // Runs every step, in order. A failed step does not stop the run: the later steps still report.
    internal async Task RunAsync()
    {
        JsonElement root = _document.RootElement;
        CopyFiles(root);
        int index = 0;
        foreach (JsonElement step in root.GetProperty("steps").EnumerateArray())
        {
            index++;
            await RunStepAsync(step, index);
        }
    }

    private void CopyFiles(JsonElement root)
    {
        if (!root.TryGetProperty("files", out JsonElement files))
            return;
        Directory.CreateDirectory(_workDirectory);
        int index = 0;
        foreach (JsonElement file in files.EnumerateArray())
        {
            index++;
            string step = "files-" + index;
            string from = string.Empty;
            try
            {
                from = file.ValueKind == JsonValueKind.String ? file.GetString()! : file.GetProperty("from").GetString()!;
                string to = file.ValueKind == JsonValueKind.String
                    ? Path.GetFileName(from)
                    : file.GetProperty("to").GetString()!;
                string source = Path.Combine(_scenarioFolder, from);
                string target = Path.GetFullPath(Path.Combine(_workDirectory, to));
                string workRoot = Path.GetFullPath(_workDirectory + Path.DirectorySeparatorChar);
                if (!target.StartsWith(workRoot, StringComparison.OrdinalIgnoreCase))
                    throw new IOException("the target is outside the work directory");
                Directory.CreateDirectory(Path.GetDirectoryName(target)!);
                File.Copy(source, target, true);
                _lines.Pass(Name, step, "copied " + from + " to the work directory");
            }
            catch (Exception e) when (e is IOException || e is UnauthorizedAccessException ||
                                      e is KeyNotFoundException || e is InvalidOperationException)
            {
                _lines.Fail(Name, step, "file.copy: expected " + from + " copied, read " + e.Message);
            }
        }
    }

    private static string KindOf(JsonElement step)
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

    private async Task RunStepAsync(JsonElement step, int index)
    {
        string kind = KindOf(step);
        string label = index.ToString("00", System.Globalization.CultureInfo.InvariantCulture) + "-" +
                       (kind.Length != 0 ? kind : "unknown");
        if (kind.Length == 0)
        {
            _lines.Fail(Name, label, "step.kind: expected one of go, set, invoke, pick, answer, expect, " +
                                     "expect_disabled, expect_list, expect_file, restart, read " + step.GetRawText());
            return;
        }
        int timeout = DefaultTimeoutMs;
        if (step.TryGetProperty("timeout_ms", out JsonElement timeoutElement) &&
            timeoutElement.ValueKind == JsonValueKind.Number && timeoutElement.TryGetInt32(out int given) && given > 0)
            timeout = given;

        try
        {
            switch (kind)
            {
                case "go":
                    await GoAsync(step, label, timeout);
                    break;
                case "set":
                    await SetAsync(step, label, timeout);
                    break;
                case "invoke":
                    await InvokeAsync(step, label, timeout);
                    break;
                case "expect":
                    await ExpectAsync(step, label, timeout);
                    break;
                case "expect_disabled":
                    await ExpectDisabledAsync(step, label, timeout);
                    break;
                default:
                    _lines.Skip(Name, label, kind + " is not implemented in the runner skeleton yet");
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

    private async Task GoAsync(JsonElement step, string label, int timeout)
    {
        string page = step.GetProperty("go").GetString()!;
        FrameworkElement? item = await FindAsync(NavigationPrefix + page, timeout);
        if (item == null)
        {
            NotFound(label, NavigationPrefix + page, timeout);
            return;
        }
        if (!Peers.IsEnabled(item))
        {
            _lines.FailExpected(Name, label, "nav." + page, "an available item", "unavailable");
            return;
        }
        if (Peers.SupportsSelectionItem(item))
            Peers.Select(item);
        else
            Peers.Invoke(item);
        await IdleAsync();
        _lines.Pass(Name, label, "went to " + page);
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
            Peers.SetValue(element, Peers.Text(value));
        }
        else
        {
            Peers.SelectByName(element, Peers.Text(value)); // a combo box or a list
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
        Peers.Invoke(element);
        await IdleAsync();
        _lines.Pass(Name, label, "invoked " + id);
    }

    private async Task ExpectAsync(JsonElement step, string label, int timeout)
    {
        string id = step.GetProperty("expect").GetString()!;
        string expected = Peers.Text(step.GetProperty("value"));
        FrameworkElement? element = await FindAsync(id, timeout);
        if (element == null)
        {
            NotFound(label, id, timeout);
            return;
        }
        string read = Peers.Read(element);
        if (read == expected)
            _lines.Pass(Name, label, id + " reads " + Quote(expected));
        else
            _lines.FailExpected(Name, label, id, Quote(expected), Quote(read));
    }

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

    private void NotFound(string label, string id, int timeout)
    {
        _lines.FailExpected(Name, label, id, "the control present",
                            "not found within " + timeout + " ms");
    }

    private static string Quote(string text) => "\"" + text + "\"";

    // The control with this id, looked up again until it exists or the timeout ends.
    private async Task<FrameworkElement?> FindAsync(string id, int timeoutMs)
    {
        DateTime end = DateTime.UtcNow.AddMilliseconds(timeoutMs);
        while (true)
        {
            if (_window.Content is DependencyObject root)
            {
                FrameworkElement? found = Peers.Find(root, id);
                if (found != null)
                    return found;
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
