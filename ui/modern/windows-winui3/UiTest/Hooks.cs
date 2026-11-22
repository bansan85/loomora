// What the application process of a --ui-test run shares between the runner and the application:
// the answers armed for the file and folder pickers (Services/Pickers.cs asks PickerHook before it
// opens a system picker) and the link to the supervisor process (host calls over the standard
// input and output of the process).
using System;
using System.Collections.Concurrent;
using System.Collections.Generic;
using System.IO;
using System.Text;
using System.Threading.Tasks;

namespace Loomora.WinUI.UiTest;

// A picker never opens in test mode: it is answered by the armed `pick` step, or refused with a
// FAIL line when no `pick` is armed (a system dialog would wait for a person who is not there).
internal static class PickerHook
{
    private sealed record Pending(string Label, string? Path);

    private static readonly Queue<Pending> Armed = new Queue<Pending>();
    private static ResultLines? _lines;
    private static string _scenario = string.Empty;

    internal static bool Active => _lines != null;

    internal static void Start(ResultLines lines, string scenario)
    {
        _lines = lines;
        _scenario = scenario;
    }

    // `path` null: the person cancels the picker.
    internal static void Arm(string label, string? path) => Armed.Enqueue(new Pending(label, path));

    // Called by Pickers on the UI thread. True: the picker must not open, `path` is its answer.
    internal static bool Intercept(string kind, out string? path)
    {
        path = null;
        if (_lines == null)
            return false;
        if (Armed.Count == 0)
        {
            _lines.Fail(_scenario, "picker", "pick: expected a pick step before the " + kind +
                                              " picker opened, read none armed");
            return true;
        }
        Pending next = Armed.Dequeue();
        path = next.Path;
        _lines.Pass(_scenario, next.Label, "the " + kind + " picker was answered with " +
                                           (next.Path ?? "cancel"));
        return true;
    }

    // The armed answers no picker took: one FAIL line each.
    internal static void FlushUnused()
    {
        while (Armed.Count > 0)
        {
            Pending unused = Armed.Dequeue();
            _lines?.Fail(_scenario, unused.Label, "pick: expected a picker to take " +
                                                  (unused.Path ?? "cancel") + ", read no picker opened");
        }
    }
}

// The application process runs the window steps; the steps that need the supervisor (the files, the
// locks, and the close of the application itself) are host calls: the line `@host <step> <label>`
// goes to standard output, and the supervisor answers `ack` on standard input when it has done it.
internal sealed class HostLink
{
    private static readonly UTF8Encoding Utf8 = new UTF8Encoding(false);
    private readonly BlockingCollection<string?> _answers = new BlockingCollection<string?>();

    internal HostLink()
    {
        Task.Run(ReadLoop);
    }

    private void ReadLoop()
    {
        try
        {
            using var reader = new StreamReader(Console.OpenStandardInput(), Utf8);
            string? line;
            while ((line = reader.ReadLine()) != null)
                _answers.Add(line);
        }
        catch (IOException)
        {
            // the supervisor closed the pipe
        }
        _answers.Add(null);
    }

    // False when the supervisor is gone or did not say `ack`.
    internal Task<bool> CallAsync(int step, string label)
    {
        Probe.WriteToStandardOutput("@host " + step + " " + label + "\n", Utf8);
        return Task.Run(() => _answers.Take() == "ack");
    }
}
