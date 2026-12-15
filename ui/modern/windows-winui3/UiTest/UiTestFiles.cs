// The steps of a scenario that act on files, run by the supervisor (never by the application
// process): the fixtures copied into the work directory, `lock` / `unlock` (a file held with
// exclusive access, from the supervisor, so it stays held across a restart of the application),
// `expect_file`, `expect_no_file`, `expect_pdf_text` and `delete` (removes a file of the work directory).
//
// expect_file checks: "validate" (the backend validates the file, as --validate-project does),
// "matrix:<kind>" (python tools/gen_field_matrix.py --check <file> --variant <case> --kind <kind>,
// run from the repository root, passes on exit status 0: only the entries of that kind are compared;
// the optional "ignore" array of the step adds one --ignore <kind.field> per field the application sets
// on its own; the optional "results" array of result identifiers adds --results <id,id,...>, the
// results the kind results is restricted to), "image-upright" (python tools/gen_ui_scenarios.py
// --check-upright <file>: every picture of the project is stored upright and no entry holds metadata),
// "image-fields" (python tools/gen_ui_scenarios.py --check-image-fields <file> --images <json>: the
// image.name, image.width_px and image.height_px of every image of the project are the ones of the
// "images" array of the step, in the order of the import, and each field that differs is named in the
// failure), "no-settings" (python tools/gen_ui_scenarios.py --check-no-settings <file>: no application setting
// is written into the project), "content:<format>" (python tools/check_exports_content.py <format> <file>, the content
// of an export file of a result against the project it was made from: text-list, csv-list, illustrated-sheet,
// weaving-gcode, structured-svg, machine-json, machine-csv or pdf-template; the optional "project" of the step names the
// project file, work-relative, and the optional "result" the result name, "Result typical" by default; without
// "project" the checker builds the field matrix project itself) and "same-bytes" (the file still has the bytes and the
// modification time of its fixture). Without "check" the file must exist.
// The step passes once the file exists and its check passes: the file is read again every 100 ms until then,
// up to the step's timeout_ms (5000 ms by default).
//
// expect_pdf_text ({"expect_pdf_text": {"path": <file>, "text": <text>}}) passes when one content stream of the PDF file
// holds the text as bytes. Each `stream` ... `endstream` block is inflated as zlib data (FlateDecode). A block that is not
// zlib data (an image, say) is skipped. The file is read again until the timeout, as expect_file does.
//
// expect_progress looks at the progress records in the private application data folder (the "progress"
// subfolder of the run's application data, not the work directory): every file there is a record
// `progress-*.json` that parses as a progress record (no temporary or partial file beside it), and, with "step",
// there is exactly one record and it holds that step. It reads again until the timeout, because a save runs on a
// worker thread after the click that asked for it.
//
// The top-level `deny_write_folders` array names folders of the work directory. Each one is created and gets a rule
// that denies the current account the creation of files and folders in it, so a save into it fails. The rules are
// removed when the run ends (DenyWriteFolders, ReleaseDeniedFolders).
using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Diagnostics;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Security.AccessControl;
using System.Security.Principal;
using System.Text;
using System.Text.Json;
using System.Text.RegularExpressions;

namespace Loomora.WinUI.UiTest;

internal sealed class UiTestFiles
{
    private readonly string _scenario;
    private readonly ResultLines _lines;
    private readonly string _work;
    private readonly string _repository;
    private readonly string _fixtures;
    private readonly Dictionary<string, FileStream> _locks = new Dictionary<string, FileStream>(StringComparer.OrdinalIgnoreCase);
    // work-relative target of each fixture copied -> its source
    private readonly Dictionary<string, string> _sources = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
    // the folders of deny_write_folders, each with the rule that DenyWriteFolders added
    private readonly List<DeniedFolder> _denied = new List<DeniedFolder>();
    // the keywords that delimit the content streams of a PDF file (expect_pdf_text)
    private static readonly byte[] PdfStreamKeyword = Encoding.ASCII.GetBytes("stream");
    private static readonly byte[] PdfEndStreamKeyword = Encoding.ASCII.GetBytes("endstream");

    private readonly record struct DeniedFolder(DirectoryInfo Folder, FileSystemAccessRule Rule);

    internal UiTestFiles(string scenario, ResultLines lines, string work, string repository, string fixtures)
    {
        _scenario = scenario;
        _lines = lines;
        _work = Path.GetFullPath(work);
        _repository = repository;
        _fixtures = fixtures;
    }

    internal bool Handles(string kind) =>
        kind is "lock" or "unlock" or "expect_file" or "expect_no_file" or "expect_pdf_text" or "expect_progress" or "delete";

    // The path of a step: relative to the work directory.
    private string Resolve(string path) => Path.GetFullPath(Path.Combine(_work, path));

    private string Relative(string full) => Path.GetRelativePath(_work, full).Replace('\\', '/');

    // `files`: each entry is a path under tests/ui/fixtures/, copied to the same relative path of
    // the work directory; {"from": ..., "to": ...} copies it to another relative path.
    internal void CopyFixtures(JsonElement root)
    {
        if (!root.TryGetProperty("files", out JsonElement files))
            return;
        int index = 0;
        foreach (JsonElement file in files.EnumerateArray())
        {
            index++;
            string step = "files-" + index;
            string from = string.Empty;
            try
            {
                from = file.ValueKind == JsonValueKind.String ? file.GetString()! : file.GetProperty("from").GetString()!;
                string to = file.ValueKind == JsonValueKind.String ? from : file.GetProperty("to").GetString()!;
                string source = Path.Combine(_fixtures, from);
                string target = Path.GetFullPath(Path.Combine(_work, to));
                if (!target.StartsWith(_work + Path.DirectorySeparatorChar, StringComparison.OrdinalIgnoreCase))
                    throw new IOException("the target is outside the work directory");
                Directory.CreateDirectory(Path.GetDirectoryName(target)!);
                if (File.Exists(target))
                    File.SetAttributes(target, FileAttributes.Normal); // a read-only target would refuse the copy
                File.Copy(source, target, true);
                // The attributes of the fixture are kept: errors/readonly.loomora stays read-only.
                File.SetAttributes(target, File.GetAttributes(source));
                _sources[Relative(target)] = source;
                _lines.Pass(_scenario, step, "copied fixture " + from + " to the work directory");
            }
            catch (Exception e) when (e is IOException || e is UnauthorizedAccessException ||
                                      e is KeyNotFoundException || e is InvalidOperationException)
            {
                _lines.Fail(_scenario, step, "file.copy: expected fixture " + from + " copied, read " + e.Message);
            }
        }
    }

    // `deny_write_folders`: each folder is created in the work directory, and the current account is denied the
    // creation of files and folders in it, so a save into it fails with a message.
    internal void DenyWriteFolders(JsonElement root)
    {
        if (!root.TryGetProperty("deny_write_folders", out JsonElement folders))
            return;
        int index = 0;
        foreach (JsonElement folder in folders.EnumerateArray())
        {
            index++;
            string step = "deny-write-" + index;
            string relative = string.Empty;
            try
            {
                relative = folder.GetString() ?? throw new InvalidOperationException("a folder is not a string");
                string full = Resolve(relative);
                if (!full.StartsWith(_work + Path.DirectorySeparatorChar, StringComparison.OrdinalIgnoreCase))
                    throw new IOException("the folder is outside the work directory");
                Directory.CreateDirectory(full);
                var info = new DirectoryInfo(full);
                var rule = new FileSystemAccessRule(CurrentAccount(),
                                                    FileSystemRights.CreateFiles | FileSystemRights.CreateDirectories,
                                                    AccessControlType.Deny);
                DirectorySecurity security = info.GetAccessControl();
                security.AddAccessRule(rule);
                info.SetAccessControl(security);
                _denied.Add(new DeniedFolder(info, rule));
                _lines.Pass(_scenario, step, "denied the creation of files in " + relative);
            }
            catch (Exception e) when (e is IOException || e is UnauthorizedAccessException ||
                                      e is InvalidOperationException || e is System.Security.SecurityException)
            {
                _lines.Fail(_scenario, step, "deny_write_folders: expected " + relative + " created with writes denied, read " +
                                             e.Message);
            }
        }
    }

    // The security identifier of the account that runs the test, so the rule touches no other account.
    private static SecurityIdentifier CurrentAccount()
    {
        using WindowsIdentity identity = WindowsIdentity.GetCurrent();
        return identity.User ?? throw new InvalidOperationException("the current account has no security identifier");
    }

    internal void ReleaseLocks()
    {
        foreach (FileStream held in _locks.Values)
            held.Dispose();
        _locks.Clear();
    }

    // Removes the rules that DenyWriteFolders added, so the work directory can be emptied when the run ends.
    internal void ReleaseDeniedFolders()
    {
        foreach (DeniedFolder denied in _denied)
        {
            try
            {
                DirectorySecurity security = denied.Folder.GetAccessControl();
                security.RemoveAccessRuleSpecific(denied.Rule);
                denied.Folder.SetAccessControl(security);
            }
            catch (Exception e) when (e is IOException || e is UnauthorizedAccessException)
            {
                _lines.Fail(_scenario, "deny-write-release", "deny_write_folders: expected the rule of " + denied.Folder.FullName +
                                                             " removed, read " + e.Message);
            }
        }
        _denied.Clear();
    }

    internal void Run(string kind, JsonElement step, string label)
    {
        try
        {
            switch (kind)
            {
                case "lock":
                    Lock(step.GetProperty("lock").GetString()!, label);
                    break;
                case "unlock":
                    Unlock(step.GetProperty("unlock").GetString()!, label);
                    break;
                case "expect_no_file":
                    ExpectNoFile(step.GetProperty("expect_no_file").GetString()!, label);
                    break;
                case "expect_pdf_text":
                    ExpectPdfText(step, label);
                    break;
                case "expect_progress":
                    ExpectProgress(step, label);
                    break;
                case "delete":
                    Delete(step.GetProperty("delete").GetString()!, label);
                    break;
                default:
                    ExpectFile(step, label);
                    break;
            }
        }
        catch (Exception e) when (e is IOException || e is UnauthorizedAccessException || e is KeyNotFoundException ||
                                  e is InvalidOperationException || e is Win32Exception ||
                                  e is ArgumentException)
        {
            _lines.Fail(_scenario, label, kind + ": expected a well-formed step that can run, read " + e.Message);
        }
    }

    // Holds the file with exclusive access until `unlock` or the end of the run; the file is
    // created empty when it is absent.
    private void Lock(string path, string label)
    {
        string full = Resolve(path);
        if (_locks.ContainsKey(full))
        {
            _lines.FailExpected(_scenario, label, path, "a file not locked yet", "already locked");
            return;
        }
        Directory.CreateDirectory(Path.GetDirectoryName(full)!);
        _locks[full] = new FileStream(full, FileMode.OpenOrCreate, FileAccess.ReadWrite, FileShare.None);
        _lines.Pass(_scenario, label, "locked " + path + " with exclusive access");
    }

    // Removes a file of the work directory (a project that a recent entry still names, for example). A file that is
    // not there is a failure: the step must not pass when it did nothing.
    private void Delete(string path, string label)
    {
        string full = Resolve(path);
        if (!full.StartsWith(_work + Path.DirectorySeparatorChar, StringComparison.OrdinalIgnoreCase))
        {
            _lines.FailExpected(_scenario, label, path, "a path inside the work directory", "outside");
            return;
        }
        if (!File.Exists(full))
        {
            _lines.FailExpected(_scenario, label, path, "the file present", "missing");
            return;
        }
        File.SetAttributes(full, FileAttributes.Normal);
        File.Delete(full);
        _lines.Pass(_scenario, label, "deleted " + path);
    }

    private void Unlock(string path, string label)
    {
        string full = Resolve(path);
        if (!_locks.Remove(full, out FileStream? held))
        {
            _lines.FailExpected(_scenario, label, path, "a locked file", "not locked");
            return;
        }
        held.Dispose();
        _lines.Pass(_scenario, label, "unlocked " + path);
    }

    // No file of the work directory (at any depth) has a name that matches the pattern (`*` and `?`;
    // a pattern with a slash is matched against the path relative to the work directory).
    private void ExpectNoFile(string pattern, string label)
    {
        string expression = "^" + Regex.Escape(pattern.Replace('\\', '/')).Replace("\\*", ".*").Replace("\\?", ".") + "$";
        var matcher = new Regex(expression, RegexOptions.IgnoreCase | RegexOptions.CultureInvariant);
        bool byPath = pattern.Contains('/') || pattern.Contains('\\');
        var found = new List<string>();
        if (Directory.Exists(_work))
        {
            foreach (string file in Directory.EnumerateFiles(_work, "*", SearchOption.AllDirectories))
            {
                string relative = Relative(file);
                if (matcher.IsMatch(byPath ? relative : Path.GetFileName(file)))
                    found.Add(relative);
            }
        }
        if (found.Count == 0)
            _lines.Pass(_scenario, label, "no file matches " + pattern);
        else
            _lines.FailExpected(_scenario, label, pattern, "no matching file", string.Join(", ", found));
    }

    // The progress records of the run: "" when the folder holds only whole records (and, with "step", one record
    // that has the step), else what is wrong. `step` is -1 when the step does not matter.
    private static string ProgressProblem(string folder, long step, out string summary)
    {
        summary = string.Empty;
        if (!Directory.Exists(folder))
            return "no progress folder in the application data";
        var steps = new List<long>();
        foreach (string file in Directory.EnumerateFileSystemEntries(folder))
        {
            string name = Path.GetFileName(file);
            if (!name.StartsWith("progress-", StringComparison.Ordinal) || !name.EndsWith(".json", StringComparison.Ordinal) ||
                !File.Exists(file))
                return "the file " + name + " is not a progress record (a temporary or partial file is left)";
            try
            {
                using JsonDocument record = JsonDocument.Parse(File.ReadAllBytes(file));
                JsonElement root = record.RootElement;
                if (root.ValueKind != JsonValueKind.Object ||
                    !root.TryGetProperty("version", out JsonElement version) || version.ValueKind != JsonValueKind.Number ||
                    !root.TryGetProperty("project_id", out JsonElement project) || project.ValueKind != JsonValueKind.String ||
                    !root.TryGetProperty("result_id", out JsonElement result) || result.ValueKind != JsonValueKind.Number ||
                    !root.TryGetProperty("step", out JsonElement stepElement) || !stepElement.TryGetInt64(out long read) ||
                    !root.TryGetProperty("bookmarks", out JsonElement marks) || marks.ValueKind != JsonValueKind.Array ||
                    !root.TryGetProperty("updated_at", out JsonElement updated) || updated.ValueKind != JsonValueKind.String)
                    return "the record " + name + " does not have the members of a progress record";
                steps.Add(read);
            }
            catch (JsonException e)
            {
                return "the record " + name + " does not parse: " + e.Message;
            }
            catch (IOException e)
            {
                return "the record " + name + " cannot be read: " + e.Message;
            }
        }
        summary = steps.Count + " record(s), step " + string.Join(", ", steps);
        if (steps.Count == 0)
            return "no progress record in the progress folder";
        if (step >= 0 && (steps.Count != 1 || steps[0] != step))
            return "expected one record at step " + step + ", read " + summary;
        return string.Empty;
    }

    private void ExpectProgress(JsonElement step, string label)
    {
        long wanted = step.TryGetProperty("step", out JsonElement stepElement) && stepElement.TryGetInt64(out long given)
            ? given
            : -1;
        int timeout = ScenarioRunner.TimeoutOf(step, ScenarioRunner.DefaultTimeoutMs);
        string folder = Path.Combine(UiTestMode.ApplicationDataFolder(), "progress");
        DateTime end = DateTime.UtcNow.AddMilliseconds(timeout);
        string problem;
        string summary;
        while (true)
        {
            problem = ProgressProblem(folder, wanted, out summary);
            if (problem.Length == 0 || DateTime.UtcNow >= end)
                break;
            System.Threading.Thread.Sleep(100);
        }
        if (problem.Length == 0)
            _lines.Pass(_scenario, label, "the progress folder holds whole records only (" + summary + ")");
        else
            _lines.FailExpected(_scenario, label, "progress", "whole progress records" +
                                (wanted >= 0 ? " at step " + wanted : string.Empty), problem);
    }

    // One reading of an expected file: Text is the PASS text, or the FAIL text of the line (the text that
    // ResultLines.FailExpected writes for the field, the expected and the read values).
    private readonly record struct CheckResult(bool Passed, string Text)
    {
        internal static CheckResult Pass(string what) => new CheckResult(true, what);

        internal static CheckResult Expected(string field, string expected, string read) =>
            new CheckResult(false, field + ": expected " + expected + ", read " + read);
    }

    // The step passes when the file exists and its check passes. The file is read again every 100 ms until then (a save
    // writes it a moment after the click), up to the step's timeout_ms, 5000 ms by default; only the last reading is written.
    private void ExpectFile(JsonElement step, string label)
    {
        string path = step.GetProperty("expect_file").GetString()!;
        string full = Resolve(path);
        int timeout = ScenarioRunner.TimeoutOf(step, ScenarioRunner.DefaultTimeoutMs);
        DateTime end = DateTime.UtcNow.AddMilliseconds(timeout);
        CheckResult result;
        while (true)
        {
            result = ReadFile(step, path, full);
            if (result.Passed || DateTime.UtcNow >= end)
                break;
            System.Threading.Thread.Sleep(100);
        }
        if (result.Passed)
            _lines.Pass(_scenario, label, result.Text);
        else
            _lines.Fail(_scenario, label, result.Text);
    }

    // One reading of the expected file: it must exist, and then its check must pass.
    private CheckResult ReadFile(JsonElement step, string path, string full)
    {
        if (!File.Exists(full))
            return CheckResult.Expected(path, "the file present", "missing");
        string check = step.TryGetProperty("check", out JsonElement checkElement)
            ? checkElement.GetString() ?? string.Empty
            : string.Empty;
        string variant = step.TryGetProperty("case", out JsonElement caseElement)
            ? caseElement.GetString() ?? string.Empty
            : string.Empty;
        var ignore = new List<string>();
        if (step.TryGetProperty("ignore", out JsonElement ignoreElement) && ignoreElement.ValueKind == JsonValueKind.Array)
            foreach (JsonElement field in ignoreElement.EnumerateArray())
                if (field.GetString() is { Length: > 0 } name)
                    ignore.Add(name);
        var results = new List<string>();
        if (step.TryGetProperty("results", out JsonElement resultsElement) && resultsElement.ValueKind == JsonValueKind.Array)
            foreach (JsonElement id in resultsElement.EnumerateArray())
                if (id.ValueKind == JsonValueKind.Number)
                    results.Add(id.GetRawText());
        if (check.Length == 0)
            return CheckResult.Pass(path + " exists");
        if (check == "validate")
            return Validate(path, full);
        if (check == "same-bytes")
            return SameBytes(path, full);
        if (check == "image-fields")
            return ImageFields(path, full, step, ScenarioRunner.TimeoutOf(step, 30000));
        if (check == "no-settings")
            return NoSettings(path, full, ScenarioRunner.TimeoutOf(step, 30000));
        if (check == "image-upright")
            return ImageUpright(path, full, ScenarioRunner.TimeoutOf(step, 30000));
        if (check.StartsWith("content:", StringComparison.Ordinal) && check.Length > "content:".Length)
            return Content(path, full, check.Substring("content:".Length), step, ScenarioRunner.TimeoutOf(step, 30000));
        if (check.StartsWith("matrix:", StringComparison.Ordinal) && check.Length > "matrix:".Length)
            return Matrix(path, full, check.Substring("matrix:".Length), variant, ignore, results,
                          ScenarioRunner.TimeoutOf(step, 30000));
        return CheckResult.Expected(path, "check validate, matrix:<kind>, content:<format>, image-fields, image-upright, no-settings or same-bytes",
                                    "check " + check);
    }

    // expect_pdf_text: the file is read again until one of its inflated streams holds the text, up to the step's timeout.
    private void ExpectPdfText(JsonElement step, string label)
    {
        JsonElement wanted = step.GetProperty("expect_pdf_text");
        string path = wanted.GetProperty("path").GetString()!;
        string text = wanted.GetProperty("text").GetString()!;
        string full = Resolve(path);
        int timeout = ScenarioRunner.TimeoutOf(step, ScenarioRunner.DefaultTimeoutMs);
        DateTime end = DateTime.UtcNow.AddMilliseconds(timeout);
        CheckResult result;
        while (true)
        {
            result = ReadPdfText(path, full, text);
            if (result.Passed || DateTime.UtcNow >= end)
                break;
            System.Threading.Thread.Sleep(100);
        }
        if (result.Passed)
            _lines.Pass(_scenario, label, result.Text);
        else
            _lines.Fail(_scenario, label, result.Text);
    }

    // One reading of the PDF file: it must exist, and one of its inflated streams must hold the text as bytes.
    private static CheckResult ReadPdfText(string path, string full, string text)
    {
        if (text.Length == 0)
            return CheckResult.Expected(path, "a non-empty text", "an empty text");
        if (!File.Exists(full))
            return CheckResult.Expected(path, "the file present", "missing");
        byte[] needle = Encoding.UTF8.GetBytes(text);
        int streams = 0;
        int inflated = 0;
        foreach (byte[] data in PdfStreamData(File.ReadAllBytes(full)))
        {
            streams++;
            byte[]? content = Inflate(data);
            if (content == null)
                continue;
            inflated++;
            if (content.AsSpan().IndexOf(needle.AsSpan()) >= 0)
                return CheckResult.Pass("the text \"" + text + "\" is in a content stream of " + path);
        }
        return CheckResult.Expected(path, "the text \"" + text + "\" in a content stream",
                                    "no inflated stream holds it (" + streams + " streams, " + inflated + " inflated)");
    }

    // The data of each `stream` ... `endstream` block: the bytes after the end of the `stream` line, up to `endstream`.
    // The search resumes after each `endstream`, so the keyword inside `endstream` is never read as a `stream`.
    private static List<byte[]> PdfStreamData(byte[] pdf)
    {
        var streams = new List<byte[]>();
        int from = 0;
        while (true)
        {
            int keyword = IndexOf(pdf, PdfStreamKeyword, from);
            if (keyword < 0)
                break;
            int start = keyword + PdfStreamKeyword.Length;
            if (start + 1 < pdf.Length && pdf[start] == '\r' && pdf[start + 1] == '\n')
                start += 2;
            else if (start < pdf.Length && (pdf[start] == '\n' || pdf[start] == '\r'))
                start += 1;
            int end = IndexOf(pdf, PdfEndStreamKeyword, start);
            if (end < 0)
                break;
            streams.Add(pdf[start..end]);
            from = end + PdfEndStreamKeyword.Length;
        }
        return streams;
    }

    // The position of `needle` in `bytes` at or after `from`, or -1.
    private static int IndexOf(byte[] bytes, byte[] needle, int from)
    {
        int at = bytes.AsSpan(from).IndexOf(needle.AsSpan());
        return at < 0 ? -1 : from + at;
    }

    // The inflated data of a zlib stream (FlateDecode), or null when the data is not zlib data, such as an image.
    private static byte[]? Inflate(byte[] data)
    {
        try
        {
            using var input = new MemoryStream(data, writable: false);
            using var zlib = new ZLibStream(input, CompressionMode.Decompress);
            using var output = new MemoryStream();
            zlib.CopyTo(output);
            return output.ToArray();
        }
        catch (InvalidDataException)
        {
            return null;
        }
    }

    // The backend validates the file: the summary line of `loomora validate --quiet`.
    private CheckResult Validate(string path, string full)
    {
        int status = ProjectProbe.Run(ProjectProbe.Validate, full, out string line);
        if (status == 0)
            return CheckResult.Pass(path + " is valid (" + line + ")");
        return CheckResult.Expected(path, "a valid project", line.Length != 0 ? line : "status " + status);
    }

    // Unchanged since the fixture was copied: the same bytes and the same modification time.
    private CheckResult SameBytes(string path, string full)
    {
        if (!_sources.TryGetValue(Relative(full), out string? source))
            return CheckResult.Expected(path, "a file listed in the scenario's files", "not a fixture");
        var problems = new List<string>();
        if (!File.ReadAllBytes(full).AsSpan().SequenceEqual(File.ReadAllBytes(source)))
            problems.Add("the bytes differ");
        if (File.GetLastWriteTimeUtc(full) != File.GetLastWriteTimeUtc(source))
            problems.Add("the modification time differs");
        if (problems.Count == 0)
            return CheckResult.Pass(path + " has the bytes and the modification time of its fixture");
        return CheckResult.Expected(path, "the bytes and modification time of its fixture", string.Join(", ", problems));
    }

    // The independent checker compares the entries of `kind` of the archive with the matrix variant
    // `variant` (the base matrix when none is given): the part of the matrix the scenario covers.
    private CheckResult Matrix(string path, string full, string kind, string variant, List<string> ignore,
                               List<string> results, int timeoutMs)
    {
        var arguments = new List<string>
        {
            Path.Combine("tools", "gen_field_matrix.py"), "--check", full, "--kind", kind,
        };
        if (variant.Length != 0)
        {
            arguments.Add("--variant");
            arguments.Add(variant);
        }
        foreach (string field in ignore)
        {
            arguments.Add("--ignore");
            arguments.Add(field);
        }
        if (results.Count != 0)
        {
            arguments.Add("--results");
            arguments.Add(string.Join(",", results));
        }
        string what = path + " against matrix " + kind + (variant.Length != 0 ? " (" + variant + ")" : string.Empty)
            + (results.Count != 0 ? " results " + string.Join(",", results) : string.Empty);
        int status;
        string output;
        try
        {
            status = RunPython(arguments, timeoutMs, out output);
        }
        catch (Win32Exception e)
        {
            return CheckResult.Expected(path, "python to run the independent checker", e.Message);
        }
        if (status == 0)
            return CheckResult.Pass(what);
        return CheckResult.Expected(path, "exit status 0 of gen_field_matrix.py --check",
                                    "status " + status + ": " + Summarize(output));
    }

    // The independent checker of the settings (tools/gen_ui_scenarios.py --check-no-settings): no application setting
    // is written into the saved project.
    private CheckResult NoSettings(string path, string full, int timeoutMs)
    {
        var arguments = new List<string> { Path.Combine("tools", "gen_ui_scenarios.py"), "--check-no-settings", full };
        int status;
        string output;
        try
        {
            status = RunPython(arguments, timeoutMs, out output);
        }
        catch (Win32Exception e)
        {
            return CheckResult.Expected(path, "python to run the independent checker", e.Message);
        }
        if (status == 0)
            return CheckResult.Pass(path + " holds no application setting");
        return CheckResult.Expected(path, "exit status 0 of gen_ui_scenarios.py --check-no-settings",
                                    "status " + status + ": " + Summarize(output));
    }

    // The independent checker of the content of an export file (tools/check_exports_content.py <format> <file>):
    // the file against the project it was made from. Its failure names the format and the first problems.
    private CheckResult Content(string path, string full, string format, JsonElement step, int timeoutMs)
    {
        var arguments = new List<string> { Path.Combine("tools", "check_exports_content.py"), format, full };
        if (step.TryGetProperty("project", out JsonElement projectElement) && projectElement.GetString() is { Length: > 0 } project)
        {
            arguments.Add("--project");
            arguments.Add(Resolve(project));
        }
        if (step.TryGetProperty("result", out JsonElement resultElement) && resultElement.GetString() is { Length: > 0 } result)
        {
            arguments.Add("--result");
            arguments.Add(result);
        }
        int status;
        string output;
        try
        {
            status = RunPython(arguments, timeoutMs, out output);
        }
        catch (Win32Exception e)
        {
            return CheckResult.Expected(path, "python to run the independent checker", e.Message);
        }
        if (status == 0)
            return CheckResult.Pass(path + " holds the content of a " + format + " export of its result");
        return CheckResult.Expected(path, "exit status 0 of check_exports_content.py " + format,
                                    "status " + status + ": " + Summarize(output));
    }

    // The independent checker of the pictures of a saved project (tools/gen_ui_scenarios.py --check-upright).
    private CheckResult ImageUpright(string path, string full, int timeoutMs)
    {
        var arguments = new List<string> { Path.Combine("tools", "gen_ui_scenarios.py"), "--check-upright", full };
        int status;
        string output;
        try
        {
            status = RunPython(arguments, timeoutMs, out output);
        }
        catch (Win32Exception e)
        {
            return CheckResult.Expected(path, "python to run the independent checker", e.Message);
        }
        if (status == 0)
            return CheckResult.Pass(path + " holds upright pictures and no metadata");
        return CheckResult.Expected(path, "exit status 0 of gen_ui_scenarios.py --check-upright",
                                    "status " + status + ": " + Summarize(output));
    }

    // The independent checker of the name and the size of the images of a saved project
    // (tools/gen_ui_scenarios.py --check-image-fields): its failure names each field that differs.
    private CheckResult ImageFields(string path, string full, JsonElement step, int timeoutMs)
    {
        if (!step.TryGetProperty("images", out JsonElement images) || images.ValueKind != JsonValueKind.Array)
            return CheckResult.Expected(path, "an images array on the step", "none");
        var arguments = new List<string>
        {
            Path.Combine("tools", "gen_ui_scenarios.py"), "--check-image-fields", full, "--images", images.GetRawText(),
        };
        int status;
        string output;
        try
        {
            status = RunPython(arguments, timeoutMs, out output);
        }
        catch (Win32Exception e)
        {
            return CheckResult.Expected(path, "python to run the independent checker", e.Message);
        }
        if (status == 0)
            return CheckResult.Pass(path + " holds the name and the size of its " + images.GetArrayLength() + " images");
        return CheckResult.Expected(path, "exit status 0 of gen_ui_scenarios.py --check-image-fields",
                                    "status " + status + ": " + Summarize(output));
    }

    private static string Summarize(string output)
    {
        string[] rows = output.Replace("\r", string.Empty).Split('\n', StringSplitOptions.RemoveEmptyEntries);
        return string.Join(" | ", rows.Take(4).Select(r => r.Trim())) + (rows.Length > 4 ? " | ..." : string.Empty);
    }

    // `python` from the path; the launcher `py -3` when there is no `python`.
    private int RunPython(List<string> arguments, int timeoutMs, out string output)
    {
        try
        {
            return Run("python", arguments, timeoutMs, out output);
        }
        catch (Win32Exception)
        {
            var launcher = new List<string> { "-3" };
            launcher.AddRange(arguments);
            return Run("py", launcher, timeoutMs, out output);
        }
    }

    private int Run(string program, List<string> arguments, int timeoutMs, out string output)
    {
        var info = new ProcessStartInfo(program)
        {
            UseShellExecute = false,
            RedirectStandardOutput = true,
            RedirectStandardError = true,
            StandardOutputEncoding = Encoding.UTF8,
            StandardErrorEncoding = Encoding.UTF8,
            CreateNoWindow = true,
            WorkingDirectory = _repository,
        };
        foreach (string argument in arguments)
            info.ArgumentList.Add(argument);
        using var process = Process.Start(info)!;
        var text = new StringBuilder();
        process.OutputDataReceived += (sender, e) => { if (e.Data != null) lock (text) text.AppendLine(e.Data); };
        process.ErrorDataReceived += (sender, e) => { if (e.Data != null) lock (text) text.AppendLine(e.Data); };
        process.BeginOutputReadLine();
        process.BeginErrorReadLine();
        if (!process.WaitForExit(timeoutMs))
        {
            process.Kill(true);
            process.WaitForExit();
            output = "timed out after " + timeoutMs + " ms";
            return -1;
        }
        process.WaitForExit();
        lock (text)
            output = text.ToString();
        return process.ExitCode;
    }
}
