// Result lines of the --ui-test mode (docs/implementation/specs/004-winui3-functional-ui/contracts/ui-test-mode.md):
//   PASS <scenario>/<step> <what was checked>
//   FAIL <scenario>/<step> <kind>.<field>: expected <x>, read <y>
//   SKIP <scenario>/<step> <reason>
//   summary: <n> checks, <p> passed, <f> failed, <s> skipped
// Each line goes to standard output as soon as it is known (so a parent that times out still has
// the lines so far) and to the report file when one was asked for.
using System;
using System.Globalization;
using System.IO;
using System.Text;

namespace Loomora.WinUI.UiTest;

internal sealed class ResultLines
{
    private static readonly UTF8Encoding Utf8 = new UTF8Encoding(false);

    private readonly string? _reportPath;
    private readonly StringBuilder _report = new StringBuilder();

    internal int Passed { get; private set; }
    internal int Failed { get; private set; }
    internal int Skipped { get; private set; }
    internal int Checks => Passed + Failed + Skipped;

    internal ResultLines(string? reportPath)
    {
        _reportPath = reportPath;
    }

    // The exit status of the mode: 0 all passed (skips allowed), 1 a failure.
    internal int ExitStatus => Failed > 0 ? 1 : 0;

    internal void Pass(string scenario, string step, string what)
    {
        Passed++;
        Emit("PASS " + Label(scenario, step) + " " + what);
    }

    internal void Fail(string scenario, string step, string detail)
    {
        Failed++;
        Emit("FAIL " + Label(scenario, step) + " " + detail);
    }

    // "<kind>.<field>: expected <x>, read <y>"
    internal void FailExpected(string scenario, string step, string field, string expected, string read)
    {
        Fail(scenario, step, field + ": expected " + expected + ", read " + read);
    }

    internal void Skip(string scenario, string step, string reason)
    {
        Skipped++;
        Emit("SKIP " + Label(scenario, step) + " " + reason);
    }

    // A result line produced by the application process of a segment: counted and written as it is.
    internal void Relay(string line)
    {
        if (line.StartsWith("PASS ", StringComparison.Ordinal))
            Passed++;
        else if (line.StartsWith("FAIL ", StringComparison.Ordinal))
            Failed++;
        else if (line.StartsWith("SKIP ", StringComparison.Ordinal))
            Skipped++;
        else if (!line.StartsWith("heartbeat: ", StringComparison.Ordinal))
            return;
        Emit(line);
    }

    // A line of information, not a check: it is written like a result line and counted in none of the totals.
    internal void Note(string line)
    {
        Emit(line);
    }

    internal void Summary()
    {
        Emit(string.Format(CultureInfo.InvariantCulture,
                           "summary: {0} checks, {1} passed, {2} failed, {3} skipped",
                           Checks, Passed, Failed, Skipped));
        WriteReport();
    }

    private static string Label(string scenario, string step) => scenario + "/" + step;

    // A line is one line: a line break inside a value would break the format.
    private void Emit(string line)
    {
        line = line.Replace("\r", " ").Replace("\n", " ");
        Probe.WriteToStandardOutput(line + '\n', Utf8);
        _report.Append(line).Append('\n');
    }

    private void WriteReport()
    {
        if (_reportPath == null)
            return;
        try
        {
            string? folder = Path.GetDirectoryName(Path.GetFullPath(_reportPath));
            if (!string.IsNullOrEmpty(folder))
                Directory.CreateDirectory(folder);
            File.WriteAllText(_reportPath, _report.ToString(), Utf8);
        }
        catch (Exception e) when (e is IOException || e is UnauthorizedAccessException)
        {
            Console.Error.WriteLine("loomora: cannot write the report " + _reportPath + ": " + e.Message);
        }
    }
}
