// The network mode is written when the Network page shows: an absent member, or another mode, is written as "local", and a
// member that already holds "local" is left as it is. Called by Settings.SelfTest. Each failing check is added to the list as a sentence.
using System.Collections.Generic;

namespace Loomora.WinUI.Session;

internal static class NetworkModeSelfTest
{
    internal static void Run(List<string> failures)
    {
        Expect(failures, JobsEntry.NetworkModeNeedsWrite(null, JobsEntry.LocalNetwork),
               "an absent network mode is not written as local");
        Expect(failures, JobsEntry.NetworkModeNeedsWrite("remote", JobsEntry.LocalNetwork),
               "a network mode other than local is not written");
        Expect(failures, !JobsEntry.NetworkModeNeedsWrite(JobsEntry.LocalNetwork, JobsEntry.LocalNetwork),
               "a network mode already local is written again");
    }

    private static void Expect(List<string> failures, bool condition, string what)
    {
        if (!condition)
            failures.Add(what);
    }
}
