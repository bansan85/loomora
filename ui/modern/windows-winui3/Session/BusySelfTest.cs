// The busy flag of a session is announced: a copy of the editor raises Changed when it starts (IsBusy set) and when it ends
// (IsBusy cleared), as the other operations do, so a page that reads IsBusy is told when the work is over. Called by
// Settings.SelfTest. Each failing check is added to the list as a sentence.
using System.Collections.Generic;
using System.Threading.Tasks;

namespace Loomora.WinUI.Session;

internal static class BusySelfTest
{
    internal static void Run(List<string> failures) =>
        Task.Run(() => CheckLeaseAsync(failures)).GetAwaiter().GetResult();

    // A reader leased for an unsaved project copies the editor: Changed is raised with IsBusy set, then again with IsBusy cleared.
    private static async Task CheckLeaseAsync(List<string> failures)
    {
        using var session = new ProjectSession();
        SessionResult created = session.New("Busy self-test");
        if (!created.Succeeded)
        {
            failures.Add("the project of the busy check cannot be created: " + created.Reason);
            return;
        }
        string spoolJson = SpoolItems.NewJson("Spool", "#000000", SpoolItems.NewOpacity, 0.1, 1000 * SpoolItems.MillimetresPerMetre);
        SessionResult added = await session.EditAsync(editor => Native.EditorAddSpool(editor, spoolJson, out _));
        if (!added.Succeeded)
        {
            failures.Add("the spool of the busy check cannot be added: " + added.Reason);
            return;
        }

        var busyAtChange = new List<bool>();
        session.Changed += (_, _) => busyAtChange.Add(session.IsBusy);
        (ProjectSession.ReaderLease? lease, string? refusal) = await session.LeaseReaderAsync();
        lease?.Dispose();
        if (lease == null)
        {
            failures.Add("a reader of an unsaved project must be leased: " + refusal);
            return;
        }
        Expect(failures, busyAtChange.Count >= 2 && busyAtChange[0],
            "a copy of the editor must raise Changed when it starts, with IsBusy set");
        Expect(failures, busyAtChange.Count >= 2 && !busyAtChange[^1],
            "a copy of the editor must raise Changed when it ends, with IsBusy cleared");
        Expect(failures, !session.IsBusy, "the session must not be busy after the copy");
    }

    private static void Expect(List<string> failures, bool condition, string what)
    {
        if (!condition)
            failures.Add(what);
    }
}
