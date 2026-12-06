// The "Opened ..." line of a recent project card: the time since its last opening in words.
using System;
using System.Globalization;

namespace Loomora.WinUI.Session;

internal static class RelativeTime
{
    // The words for `openedAt` (YYYY-MM-DDTHH:MM:SSZ, UTC) as seen at `now`: "Opened today", "Opened yesterday",
    // "Opened 3 days ago", "Opened 2 weeks ago", "Opened 4 months ago", "Opened 2 years ago". A time that cannot be read, or
    // is in the future, gives an empty text.
    public static string OpenedText(string openedAt, DateTime nowUtc)
    {
        if (!DateTime.TryParseExact(openedAt, "yyyy-MM-dd'T'HH:mm:ss'Z'", CultureInfo.InvariantCulture,
                                    DateTimeStyles.AssumeUniversal | DateTimeStyles.AdjustToUniversal, out DateTime opened))
            return string.Empty;
        int days = (int)(nowUtc.Date - opened.Date).TotalDays;
        if (days < 0)
            return string.Empty;
        if (days == 0)
            return "Opened today";
        if (days == 1)
            return "Opened yesterday";
        if (days < 14)
            return Plural(days, "day");
        if (days < 60)
            return Plural(days / 7, "week");
        if (days < 730)
            return Plural(days / 30, "month");
        return Plural(days / 365, "year");
    }

    private static string Plural(int count, string unit) =>
        "Opened " + count.ToString(CultureInfo.InvariantCulture) + " " + unit + (count == 1 ? "" : "s") + " ago";
}
