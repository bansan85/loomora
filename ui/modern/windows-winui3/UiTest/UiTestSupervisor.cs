// The --ui-test process as the user starts it: it does not show a window. It prepares the work
// directory (the fixtures of the scenario's `files`), starts the application as a child process
// that runs the window steps (UiTestApp, a "segment"), relays its result lines, and does itself
// what must happen outside the application: the file steps (UiTestFiles) and the judgement of
// close and restart, which pass only when the application process really exits.
//
// Talk with the child: its standard output carries the result lines, and the line
// `@host <step> <label>` when it needs the supervisor for a step; the supervisor answers `ack` on
// the child's standard input. After a close the later steps that need no window still run here; a
// `restart` starts a new child on the same work directory and the same application data folder. A
// `second_window` step starts one more child, in the same way, on the steps written inside the step: a second
// window of the same run (same work directory, same application data folder) beside the first one.
using System;
using System.Collections.Concurrent;
using System.Collections.Generic;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Text;
using System.Text.Json;

namespace Loomora.WinUI.UiTest;

internal static class UiTestSupervisor
{
    private static readonly UTF8Encoding Utf8 = new UTF8Encoding(false);

    private sealed class Child
    {
        internal Process Process = null!;
        internal readonly BlockingCollection<string?> Lines = new BlockingCollection<string?>();
        internal readonly StringBuilder Errors = new StringBuilder();
        internal bool SawSummary;
    }

    // How a child ended, and where the steps go on.
    private readonly record struct Outcome(int Next, bool Restart);

    internal static int Run()
    {
        ScenarioRunner.Loaded scenario = UiTestMode.Scenario!;
        ResultLines lines = UiTestMode.Lines;
        string work = UiTestMode.WorkDirectory();
        var files = new UiTestFiles(scenario.Name, lines, work, UiTestMode.RepositoryRoot(), UiTestMode.FixturesFolder());
        try
        {
            Directory.CreateDirectory(work);
            PrepareApplicationData();
            JsonElement root = scenario.Document.RootElement;
            files.CopyFixtures(root);
            files.DenyWriteFolders(root);
            var steps = new List<JsonElement>();
            foreach (JsonElement step in root.GetProperty("steps").EnumerateArray())
                steps.Add(step);
            RunSteps(scenario, lines, files, steps, work);
        }
        catch (Exception e) when (e is IOException || e is UnauthorizedAccessException)
        {
            lines.Fail(scenario.Name, "runner", "runner.error: expected the work directory to be usable, read " +
                                                e.Message);
        }
        finally
        {
            files.ReleaseLocks();
            files.ReleaseDeniedFolders();
            lines.Summary();
        }
        return lines.ExitStatus;
    }

    // The private application data folder of the run (a sibling of the work directory): emptied
    // at the start, kept across the restarts of the run.
    private static void PrepareApplicationData()
    {
        string folder = UiTestMode.ApplicationDataFolder();
        if (Directory.Exists(folder))
            Directory.Delete(folder, true);
        Directory.CreateDirectory(folder);
    }

    private static void RunSteps(ScenarioRunner.Loaded scenario, ResultLines lines, UiTestFiles files,
                                 List<JsonElement> steps, string work)
    {
        int index = 0; // 0-based index of the next step
        bool running = true; // false after a close: no application until a restart
        while (index < steps.Count)
        {
            if (running)
            {
                Outcome outcome = RunChild(scenario, lines, files, steps, index);
                index = outcome.Next;
                running = outcome.Restart;
                continue;
            }
            // No application is running: only the steps that need none can run.
            JsonElement step = steps[index];
            string kind = ScenarioRunner.KindOf(step);
            string label = ScenarioRunner.StepLabel(index + 1, kind);
            index++;
            if (kind == "restart")
            {
                lines.Pass(scenario.Name, label, "the application was not running; it starts again");
                running = true;
            }
            else if (files.Handles(kind))
            {
                files.Run(kind, step, label);
            }
            else
            {
                lines.Fail(scenario.Name, label, kind.Length == 0
                    ? "step.kind: expected one of " + ScenarioRunner.KindList + ", read " + step.GetRawText()
                    : kind + ": expected a running application, read none (after a close, a restart starts it)");
            }
        }
    }

    private static Child Start(int first) => Start(UiTestOptions.ScenarioPath, first, true);

    // The application as a child that runs the steps of `scenarioPath` from `first` (1-based) to the end.
    // `single`: the child is the single instance of the run (the first window; not the one of a second_window step).
    private static Child Start(string scenarioPath, int first, bool single = false)
    {
        var info = new ProcessStartInfo(Environment.ProcessPath!)
        {
            UseShellExecute = false,
            RedirectStandardInput = true,
            RedirectStandardOutput = true,
            RedirectStandardError = true,
            StandardOutputEncoding = Utf8,
            StandardErrorEncoding = Utf8,
            CreateNoWindow = true,
        };
        info.Environment[UiTestMode.AppDataVariable] = UiTestMode.ApplicationDataFolder();
        info.ArgumentList.Add("--ui-test");
        info.ArgumentList.Add(scenarioPath);
        info.ArgumentList.Add("--workdir");
        info.ArgumentList.Add(UiTestMode.WorkDirectory());
#if LOOMORA_UI_TEST_DOUBLE
        if (LossyDouble.Field != null)
        {
            info.ArgumentList.Add(LossyDouble.Option);
            info.ArgumentList.Add(LossyDouble.Field);
        }
#endif
        info.ArgumentList.Add("--ui-segment");
        info.ArgumentList.Add(first.ToString(CultureInfo.InvariantCulture));
        if (single)
            info.ArgumentList.Add("--ui-single");
        info.ArgumentList.Add("--ui-parent");
        info.ArgumentList.Add(Environment.ProcessId.ToString(CultureInfo.InvariantCulture));
        var child = new Child();
        child.Process = new Process { StartInfo = info };
        child.Process.OutputDataReceived += (sender, e) => child.Lines.Add(e.Data);
        child.Process.ErrorDataReceived += (sender, e) =>
        {
            if (e.Data != null)
                lock (child.Errors)
                    child.Errors.AppendLine(e.Data);
        };
        child.Process.Start();
        child.Process.StandardInput.AutoFlush = true;
        child.Process.BeginOutputReadLine();
        child.Process.BeginErrorReadLine();
        return child;
    }

    private static void Kill(Child child)
    {
        try
        {
            if (!child.Process.HasExited)
                child.Process.Kill(true);
        }
        catch (Exception e) when (e is InvalidOperationException || e is System.ComponentModel.Win32Exception)
        {
            // already gone
        }
        child.Process.WaitForExit();
    }

    private static void Ack(Child child)
    {
        try
        {
            child.Process.StandardInput.WriteLine("ack");
        }
        catch (IOException)
        {
            // the child is gone
        }
    }

    // Runs the application on the steps from `first` (0-based) to the end, or until a close or a
    // restart ends the process. Returns where the steps go on.
    private static Outcome RunChild(ScenarioRunner.Loaded scenario, ResultLines lines, UiTestFiles files,
                                    List<JsonElement> steps, int first)
    {
        Child child;
        try
        {
            child = Start(first + 1);
        }
        catch (Exception e) when (e is System.ComponentModel.Win32Exception || e is InvalidOperationException)
        {
            lines.Fail(scenario.Name, "launch", "app.start: expected the application to start, read " + e.Message);
            return new Outcome(steps.Count, false);
        }
        try
        {
            while (true)
            {
                string? line = child.Lines.Take();
                if (line == null)
                    break; // the output of the child is closed: it ended
                if (line.StartsWith("summary: ", StringComparison.Ordinal))
                {
                    child.SawSummary = true;
                    continue;
                }
                if (!line.StartsWith("@host ", StringComparison.Ordinal))
                {
                    lines.Relay(line);
                    continue;
                }
                string[] parts = line.Split(' ', 3);
                int step = int.Parse(parts[1], CultureInfo.InvariantCulture); // 1-based
                JsonElement element = steps[step - 1];
                string kind = ScenarioRunner.KindOf(element);
                if (kind == "launch")
                {
                    Launch(scenario, lines, child, element, parts[2]);
                    Ack(child);
                    continue;
                }
                if (kind == "second_window")
                {
                    SecondWindow(scenario, lines, child, element, parts[2]);
                    Ack(child);
                    continue;
                }
                if (kind != "close" && kind != "restart")
                {
                    files.Run(kind, element, parts[2]);
                    Ack(child);
                    continue;
                }
                Outcome? ended = JudgeClose(scenario, lines, child, element, kind, parts[2], step);
                if (ended != null)
                    return ended.Value;
            }
            child.Process.WaitForExit();
            if (!child.SawSummary)
            {
                string errors;
                lock (child.Errors)
                    errors = child.Errors.ToString().Trim().Split('\n')[0].Trim();
                lines.Fail(scenario.Name, "app", "app.exit: expected the application to run to the end, read exit status " +
                                                 child.Process.ExitCode.ToString(CultureInfo.InvariantCulture) +
                                                 (errors.Length != 0 ? " (" + errors + ")" : string.Empty));
            }
            return new Outcome(steps.Count, false);
        }
        finally
        {
            Kill(child);
        }
    }

    // launch: a second instance of the application is started with the file as its command-line
    // argument, as the shell does for a double-click. It must hand the file over to the first
    // instance and exit within the timeout, while the first one is still running. The first instance
    // opens the file (an armed `answer` responds to its prompt); the steps after this one look at it.
    private static void Launch(ScenarioRunner.Loaded scenario, ResultLines lines, Child first,
                               JsonElement step, string label)
    {
        string given = step.GetProperty("launch").GetString()!;
        string path = Path.GetFullPath(Path.Combine(UiTestMode.WorkDirectory(), given));
        int timeout = ScenarioRunner.TimeoutOf(step, ScenarioRunner.DefaultTimeoutMs);
        var info = new ProcessStartInfo(Environment.ProcessPath!) { UseShellExecute = false };
        info.Environment[UiTestMode.AppDataVariable] = UiTestMode.ApplicationDataFolder();
        info.ArgumentList.Add(path);
        Process second;
        try
        {
            second = Process.Start(info)!;
        }
        catch (Exception e) when (e is System.ComponentModel.Win32Exception || e is InvalidOperationException)
        {
            lines.FailExpected(scenario.Name, label, "launch", "a second instance started", e.Message);
            return;
        }
        using (second)
        {
            if (!second.WaitForExit(timeout))
            {
                try
                {
                    second.Kill(true);
                }
                catch (Exception e) when (e is InvalidOperationException || e is System.ComponentModel.Win32Exception)
                {
                    // already gone
                }
                lines.FailExpected(scenario.Name, label, "launch",
                                   "the second instance handed " + given + " over and exited within " + timeout + " ms",
                                   "still running (it opened its own window instead of redirecting)");
                return;
            }
            if (first.Process.HasExited)
            {
                lines.FailExpected(scenario.Name, label, "launch", "the first instance still running",
                                   "exited with status " + first.Process.ExitCode.ToString(CultureInfo.InvariantCulture));
                return;
            }
            lines.Pass(scenario.Name, label, "the second instance was started with " + given + " and exited with status " +
                                             second.ExitCode.ToString(CultureInfo.InvariantCulture) +
                                             "; the first instance is still running");
        }
    }

    // second_window: a second window of the application on the same project and result. The steps written in the
    // step (window steps only: go, set, invoke, expect, pick, answer, wait, ...) are a scenario of their own that a
    // second application process runs, as the first one runs the scenario, on the same work directory and the same
    // application data folder (so the same progress records), while the first window stays open. The process is
    // a test segment, never the single instance of a normal start (it does not redirect to the first window). The
    // step passes when that process runs its steps to the end and exits within the timeout; its result lines are
    // relayed under the scenario name `<scenario>-<name>`, and a failed step of it is a failure of the run.
    private static void SecondWindow(ScenarioRunner.Loaded scenario, ResultLines lines, Child first,
                                     JsonElement step, string label)
    {
        string name = step.GetProperty("second_window").GetString()!;
        int timeout = ScenarioRunner.TimeoutOf(step, 60000);
        if (!step.TryGetProperty("steps", out JsonElement inner) || inner.ValueKind != JsonValueKind.Array ||
            inner.GetArrayLength() == 0)
        {
            lines.FailExpected(scenario.Name, label, "second_window", "a steps array of window steps", "none");
            return;
        }
        foreach (JsonElement one in inner.EnumerateArray())
        {
            string kind = ScenarioRunner.KindOf(one);
            if (kind.Length == 0 || kind is "lock" or "unlock" or "expect_file" or "expect_no_file" or "expect_pdf_text" or "expect_progress" or
                "delete" or "launch" or "close" or "restart" or "second_window")
            {
                lines.FailExpected(scenario.Name, label, "second_window", "window steps only (no step of the supervisor)",
                                   kind.Length == 0 ? one.GetRawText() : kind);
                return;
            }
        }
        string secondName = scenario.Name + "-" + name;
        string file = Path.Combine(UiTestMode.ApplicationDataFolder(), "second-window-" + name + ".json");
        Child? second = null;
        try
        {
            Directory.CreateDirectory(UiTestMode.ApplicationDataFolder());
            File.WriteAllText(file, "{\"name\":" + JsonSerializer.Serialize(secondName) + ",\"steps\":" +
                                    inner.GetRawText() + "}", Utf8);
            second = Start(file, 1);
            DateTime end = DateTime.UtcNow.AddMilliseconds(timeout);
            while (true)
            {
                TimeSpan left = end - DateTime.UtcNow;
                if (left <= TimeSpan.Zero || !second.Lines.TryTake(out string? line, left))
                {
                    lines.FailExpected(scenario.Name, label, "second_window", "the second window to run its steps within " +
                                       timeout + " ms", "still running");
                    return;
                }
                if (line == null)
                    break; // its output is closed: it ended
                if (line.StartsWith("summary: ", StringComparison.Ordinal))
                {
                    second.SawSummary = true;
                    continue;
                }
                if (line.StartsWith("@host ", StringComparison.Ordinal))
                    continue; // refused above: no step of the supervisor is in the steps
                lines.Relay(line);
            }
            second.Process.WaitForExit();
            if (!second.SawSummary)
            {
                lines.FailExpected(scenario.Name, label, "second_window", "the second window to run its steps to the end",
                                   "exit status " + second.Process.ExitCode.ToString(CultureInfo.InvariantCulture));
                return;
            }
            if (first.Process.HasExited)
            {
                lines.FailExpected(scenario.Name, label, "second_window", "the first window still running",
                                   "exited with status " + first.Process.ExitCode.ToString(CultureInfo.InvariantCulture));
                return;
            }
            lines.Pass(scenario.Name, label, "a second window ran " + inner.GetArrayLength() + " steps on the same project and " +
                                             "application data and exited; the first window is still running");
        }
        catch (Exception e) when (e is IOException || e is UnauthorizedAccessException ||
                                  e is System.ComponentModel.Win32Exception || e is InvalidOperationException)
        {
            lines.FailExpected(scenario.Name, label, "second_window", "a second window started", e.Message);
        }
        finally
        {
            if (second != null)
                Kill(second);
            try
            {
                File.Delete(file);
            }
            catch (Exception e) when (e is IOException || e is UnauthorizedAccessException)
            {
                // left in the private application data folder of the run
            }
        }
    }

    // close and restart: the application has asked its window to close. The step passes when the
    // process exits within the timeout ("stays": true: when it does not).
    // Returns where the steps go on when the process ended, null when it stays (an ack was sent).
    private static Outcome? JudgeClose(ScenarioRunner.Loaded scenario, ResultLines lines, Child child,
                                       JsonElement step, string kind, string label, int index)
    {
        int timeout = ScenarioRunner.TimeoutOf(step, ScenarioRunner.CloseTimeoutMs);
        bool stays = kind == "close" && step.TryGetProperty("stays", out JsonElement flag) &&
                     flag.ValueKind == JsonValueKind.True;
        DateTime end = DateTime.UtcNow.AddMilliseconds(timeout);
        bool ended = false;
        while (true)
        {
            TimeSpan left = end - DateTime.UtcNow;
            if (left <= TimeSpan.Zero)
                break;
            if (!child.Lines.TryTake(out string? line, left))
                break;
            if (line == null) // the output is closed: the process is exiting
            {
                ended = child.Process.WaitForExit(Math.Max(1000, (int)Math.Max(0, left.TotalMilliseconds)));
                if (!ended)
                    break;
                // the last lines the child wrote are not lost: they were queued before the end
                break;
            }
            if (line.StartsWith("summary: ", StringComparison.Ordinal))
                continue;
            if (!line.StartsWith("@host ", StringComparison.Ordinal))
                lines.Relay(line);
        }
        if (!ended)
            ended = child.Process.HasExited;
        if (ended)
            child.Process.WaitForExit();
        // lines that arrived between the last read and the end of the process
        while (child.Lines.TryTake(out string? rest, 0) && rest != null)
        {
            if (!rest.StartsWith("summary: ", StringComparison.Ordinal) && !rest.StartsWith("@host ", StringComparison.Ordinal))
                lines.Relay(rest);
        }
        if (stays)
        {
            if (ended)
            {
                lines.FailExpected(scenario.Name, label, "application", "still running after " + timeout + " ms",
                                   "exited with status " + child.Process.ExitCode.ToString(CultureInfo.InvariantCulture));
                return new Outcome(index, false);
            }
            lines.Pass(scenario.Name, label, "the application is still running after " + timeout + " ms");
            Ack(child);
            return null;
        }
        if (ended)
        {
            lines.Pass(scenario.Name, label, kind == "restart"
                ? "the application exited; it starts again"
                : "the application exited");
            return new Outcome(index, kind == "restart");
        }
        lines.FailExpected(scenario.Name, label, "application", "exited within " + timeout + " ms", "still running");
        Kill(child);
        return new Outcome(index, kind == "restart");
    }
}
