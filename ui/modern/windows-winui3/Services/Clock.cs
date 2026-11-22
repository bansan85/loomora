// The only place in the UI that reads the time. Timestamps are UTC, in the form the
// backend records expect: YYYY-MM-DDTHH:MM:SSZ.
using System;
using System.Globalization;

namespace Loomora.WinUI.Services;

internal static class Clock
{
    public static string UtcTimestamp() =>
        DateTime.UtcNow.ToString("yyyy-MM-dd'T'HH:mm:ss'Z'", CultureInfo.InvariantCulture);
}
