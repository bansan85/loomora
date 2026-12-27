// The check of a project file that changed on disk since the session opened or saved it: the same write time and size give no
// change, another write time or size gives one, and so does a missing file or a file with no recorded stamp. A file that does
// not exist has no stamp. Called by Settings.SelfTest. Each failing check is added to the list as a sentence.
using System;
using System.Collections.Generic;
using System.IO;

namespace Loomora.WinUI.Session;

internal static class FileStampSelfTest
{
    internal static void Run(List<string> failures)
    {
        var written = new DateTime(2026, 1, 2, 3, 4, 5, DateTimeKind.Utc);
        var opened = new FileStamp(written, 1024);
        Expect(failures, !FileStamp.Changed(opened, new FileStamp(written, 1024)),
            "a project file with the same write time and size must not be reported as changed");
        Expect(failures, FileStamp.Changed(opened, new FileStamp(written.AddSeconds(1), 1024)),
            "a project file with another write time must be reported as changed");
        Expect(failures, FileStamp.Changed(opened, new FileStamp(written, 1025)),
            "a project file with another size must be reported as changed");
        Expect(failures, FileStamp.Changed(opened, null),
            "a missing project file must be reported as changed");
        Expect(failures, FileStamp.Changed(null, new FileStamp(written, 1024)),
            "a project file with no recorded stamp must be reported as changed");
        string missing = Path.Combine(Path.GetTempPath(), "loomora-missing-" + Guid.NewGuid().ToString("N") + ".loomora");
        Expect(failures, FileStamp.Read(missing) == null, "a file that does not exist must have no stamp");
    }

    private static void Expect(List<string> failures, bool condition, string what)
    {
        if (!condition)
            failures.Add(what);
    }
}
