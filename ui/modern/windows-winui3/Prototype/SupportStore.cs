// The supports of the project as the supports page uses them: the frames read from the session, the JSON the shape
// module takes (loomora_shape_validate, loomora_shape_resolve, loomora_shape_frame_json) and the editor calls that
// store a frame (add, replace, remove, display order). The page holds no rule of the project: the ranges of the
// parameters, the outline and the frame JSON all come from the backend. Source: docs/implementation/specs/004-winui3-functional-ui,
// tasks.md T062, core/include/loomora_shape.h.
using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;
using Loomora.WinUI.Prototype.Pages;
using Loomora.WinUI.Session;

namespace Loomora.WinUI.Prototype;

internal static unsafe class SupportStore
{
    private const int ErrCapacity = -2; // LOOMORA_ERR_CAPACITY
    private const string FreeSilhouette = "CSV coordinates";
    // The colour of a new support.
    public const string DefaultBackground = "#ffffff";

    // The names of the shapes of the panel and the "shape" tokens of the shape module.
    private static readonly (string Name, string Token)[] Shapes =
    {
        ("Circle", "circle"), ("Ellipse", "ellipse"), ("Rectangle", "rectangle"), ("Square", "square"),
        ("Regular polygon", "regular_polygon"), ("Heart", "heart"), ("Drop", "drop"), ("Star", "star"),
        ("Clover", "clover"), ("Crescent moon", "crescent"), (FreeSilhouette, "free"),
    };

    // ---- reading the frames ----

    // The frames of the open project in display order (the editor's, which holds the staged edits, else the
    // reader's). A 3D frame is read only for its name and its stored outline: it is listed, never edited.
    public static IReadOnlyList<SupportItem> Read(ProjectSession session)
    {
        var rows = new List<SupportItem>();
        if (!session.HasProject)
            return rows;
        foreach (string json in ItemJsons(session))
        {
            SupportItem? item = Parse(json);
            if (item != null)
                rows.Add(item);
        }

        // A zone shows the support it was copied from when a 2D support still has its shape.
        foreach (SupportItem host in rows)
        {
            foreach (ZoneItem zone in host.Zones)
            {
                string signature = ShapeJson(zone.Spec, zone.Polyline);
                foreach (SupportItem source in rows)
                {
                    if (!source.Is3D && ShapeJson(source.Spec, source.Polyline) == signature)
                    {
                        zone.Bind(source);
                        break;
                    }
                }
            }
        }
        return rows;
    }

    private static List<string> ItemJsons(ProjectSession session)
    {
        var jsons = new List<string>();
        nint editor = session.EditorHandle;
        if (editor != 0)
        {
            byte[]? bytes = ReadBytes((buffer, capacity) => Native.EditorItemsJson(editor, Native.KindFrame, buffer, capacity));
            if (bytes == null)
                return jsons;
            try
            {
                using JsonDocument document = JsonDocument.Parse(bytes);
                if (document.RootElement.ValueKind == JsonValueKind.Array)
                {
                    foreach (JsonElement item in document.RootElement.EnumerateArray())
                        jsons.Add(item.GetRawText());
                }
            }
            catch (JsonException)
            {
                // an unreadable list is shown as empty
            }
            return jsons;
        }

        nint reader = session.ReaderHandle;
        if (reader == 0)
            return jsons;
        foreach (uint id in session.Items(Native.KindFrame))
        {
            byte[]? bytes;
            lock (BlockSources.ReaderLock)
                bytes = ReadBytes((buffer, capacity) => Native.ProjectItemJson(reader, Native.KindFrame, id, buffer, capacity));
            if (bytes != null)
                jsons.Add(Encoding.UTF8.GetString(bytes));
        }
        return jsons;
    }

    private static SupportItem? Parse(string json)
    {
        try
        {
            using JsonDocument document = JsonDocument.Parse(json);
            JsonElement root = document.RootElement;
            if (root.ValueKind != JsonValueKind.Object)
                return null;
            uint id = root.TryGetProperty("id", out JsonElement idElement) && idElement.TryGetUInt32(out uint value) ? value : 0;
            string name = Text(root, "name") ?? string.Empty;
            bool is3D = Text(root, "kind") == "3d";
            string background = NormaliseColour(Text(root, "background")) ?? DefaultBackground;
            double width = 200, height = 200;
            if (root.TryGetProperty("dimensions", out JsonElement dimensions) && dimensions.ValueKind == JsonValueKind.Object)
            {
                width = Number(dimensions, "width_mm") ?? width;
                height = Number(dimensions, "height_mm") ?? height;
            }

            double[] stored = Array.Empty<double>();
            ShapeSpec spec = new ShapeSpec("Circle", width, height, new ShapeDetails());
            double[]? polyline = null;
            var zones = new List<ZoneItem>();
            if (root.TryGetProperty("outline", out JsonElement outline) && outline.ValueKind == JsonValueKind.Object)
            {
                stored = Polyline(outline, "polyline") ?? stored;
                if (!is3D)
                    spec = ReadShape(outline, stored, width, height, out polyline);
            }
            if (!is3D && root.TryGetProperty("exclusions", out JsonElement exclusions) && exclusions.ValueKind == JsonValueKind.Array)
            {
                foreach (JsonElement exclusion in exclusions.EnumerateArray())
                    zones.Add(ReadZone(exclusion));
            }
            return new SupportItem(id, name, is3D, spec, polyline, zones, json, background, stored);
        }
        catch (JsonException)
        {
            return null;
        }
    }

    // The shape of an outline or of an exclusion. The parameters this application stores carry a "shape" token and
    // are read back as they are; the parameters of a file made elsewhere are read by the type of the outline (the
    // sizes come from the parameters, else from the extents of the frame) and a type that has no shape of the panel
    // (svg, polygon) is a free silhouette that keeps the stored polyline.
    private static ShapeSpec ReadShape(JsonElement element, double[] stored, double width, double height, out double[]? polyline)
    {
        polyline = null;
        string type = Text(element, "type") ?? string.Empty;
        JsonElement parameters = element.TryGetProperty("params", out JsonElement p) && p.ValueKind == JsonValueKind.Object
            ? p : default;
        bool has = parameters.ValueKind == JsonValueKind.Object;
        double w = (has ? Number(parameters, "width_mm") : null) ?? width;
        double h = (has ? Number(parameters, "height_mm") : null) ?? height;

        string? token = has ? Text(parameters, "shape") : null;
        if (token != null)
        {
            string name = NameOf(token) ?? FreeSilhouette;
            ShapeDetails d = new ShapeDetails();
            d = new ShapeDetails(
                Sides: (int?)Number(parameters, "sides") ?? d.Sides,
                Points: (int?)Number(parameters, "points") ?? d.Points,
                InnerPercent: Number(parameters, "inner_percent") ?? d.InnerPercent,
                Petals: (int?)Number(parameters, "petals") ?? d.Petals,
                CrescentPercent: Number(parameters, "crescent_percent") ?? d.CrescentPercent,
                OffsetPercent: Number(parameters, "offset_percent") ?? d.OffsetPercent,
                CornerPercent: Number(parameters, "corner_percent") ?? d.CornerPercent,
                Exponent: Number(parameters, "exponent") ?? d.Exponent,
                PetalWidthPercent: Number(parameters, "petal_width_percent"));
            if (name == FreeSilhouette)
                polyline = Polyline(parameters, "polyline") ?? (stored.Length >= 6 ? stored : null);
            return new ShapeSpec(name, w, h, d);
        }

        switch (type)
        {
            case "circle":
                double diameter = (has ? Number(parameters, "diameter_mm") : null) ?? Math.Min(w, h);
                return new ShapeSpec("Circle", diameter, diameter, new ShapeDetails());
            case "ellipse":
                return new ShapeSpec("Ellipse", w, h, new ShapeDetails());
            case "rectangle":
                return new ShapeSpec("Rectangle", w, h, new ShapeDetails());
            case "heart":
                return new ShapeSpec("Heart", w, h, new ShapeDetails());
            case "star":
                double outer = (has ? Number(parameters, "outer_diameter_mm") : null) ?? Math.Min(w, h);
                double inner = (has ? Number(parameters, "inner_diameter_mm") : null) ?? outer / 2;
                ShapeDetails star = new ShapeDetails(Points: (int?)(has ? Number(parameters, "points") : null) ?? 5,
                    InnerPercent: outer > 0 ? Math.Round(inner / outer * 100, 6) : 50);
                return new ShapeSpec("Star", outer, outer, star);
            default:
                polyline = stored.Length >= 6 ? stored : null;
                return new ShapeSpec(FreeSilhouette, w, h, new ShapeDetails());
        }
    }

    private static ZoneItem ReadZone(JsonElement element)
    {
        double[] placed = Polyline(element, "polyline") ?? Array.Empty<double>();
        Windows.Foundation.Rect bounds = SupportPoints.Bounds(placed);
        JsonElement parameters = element.TryGetProperty("params", out JsonElement p) ? p : default;
        bool own = parameters.ValueKind == JsonValueKind.Object && Text(parameters, "shape") != null;

        // The position: stored in the parameters of a zone this application made, else the centre of the placed
        // polyline. The polyline a free silhouette keeps is the one around its centre.
        double x = own ? Number(parameters, "x_mm") ?? 0 : bounds.X + bounds.Width / 2;
        double y = own ? Number(parameters, "y_mm") ?? 0 : bounds.Y + bounds.Height / 2;
        double[] centred = new double[placed.Length];
        for (int i = 0; i + 1 < placed.Length; i += 2)
        {
            centred[i] = placed[i] - x;
            centred[i + 1] = placed[i + 1] - y;
        }
        ShapeSpec spec = ReadShape(element, centred, Math.Max(bounds.Width, 0.01), Math.Max(bounds.Height, 0.01), out double[]? polyline);
        return new ZoneItem(0, spec, polyline, x, y);
    }

    private static string? NameOf(string token)
    {
        foreach ((string name, string known) in Shapes)
        {
            if (known == token)
                return name;
        }
        return null;
    }

    private static string TokenOf(string name)
    {
        foreach ((string known, string token) in Shapes)
        {
            if (known == name)
                return token;
        }
        return "circle";
    }

    private static string? Text(JsonElement element, string name) =>
        element.TryGetProperty(name, out JsonElement value) && value.ValueKind == JsonValueKind.String ? value.GetString() : null;

    private static double? Number(JsonElement element, string name) =>
        element.ValueKind == JsonValueKind.Object && element.TryGetProperty(name, out JsonElement value)
        && value.ValueKind == JsonValueKind.Number && value.TryGetDouble(out double number) ? number : null;

    private static double[]? Polyline(JsonElement element, string name)
    {
        if (!element.TryGetProperty(name, out JsonElement list) || list.ValueKind != JsonValueKind.Array)
            return null;
        var flat = new List<double>();
        foreach (JsonElement point in list.EnumerateArray())
        {
            if (point.ValueKind != JsonValueKind.Array || point.GetArrayLength() != 2)
                return null;
            double x, y;
            if (!point[0].TryGetDouble(out x) || !point[1].TryGetDouble(out y))
                return null;
            flat.Add(x);
            flat.Add(y);
        }
        return flat.ToArray();
    }

    // ---- the JSON of the shape module ----

    // The parameters of one shape, with only the members that shape reads (the others are ignored by the module).
    public static string ShapeJson(ShapeSpec spec, double[]? polyline)
    {
        using var stream = new MemoryStream();
        using (var writer = new Utf8JsonWriter(stream))
        {
            writer.WriteStartObject();
            WriteShape(writer, spec, polyline);
            writer.WriteEndObject();
        }
        return Encoding.UTF8.GetString(stream.ToArray());
    }

    // The parameters of a frame: its name, background, shape and exclusions (the text the module validates and
    // turns into the frame JSON). `background` null leaves the module's default.
    public static string FrameParams(string name, string? background, ShapeSpec spec, double[]? polyline, IEnumerable<ZoneItem> zones)
    {
        using var stream = new MemoryStream();
        using (var writer = new Utf8JsonWriter(stream))
        {
            writer.WriteStartObject();
            writer.WriteString("name", name);
            if (background != null)
                writer.WriteString("background", background);
            WriteShape(writer, spec, polyline);
            writer.WriteStartArray("exclusions");
            foreach (ZoneItem zone in zones)
            {
                writer.WriteStartObject();
                WriteShape(writer, zone.Spec, zone.Polyline);
                writer.WriteNumber("x_mm", zone.X);
                writer.WriteNumber("y_mm", zone.Y);
                writer.WriteEndObject();
            }
            writer.WriteEndArray();
            writer.WriteEndObject();
        }
        return Encoding.UTF8.GetString(stream.ToArray());
    }

    // ---- the colour ----

    // The colour as the file stores it: "#rrggbb" in lower case, whatever the case typed. Null for any other text: the # sign
    // and exactly six hexadecimal digits are required (no space, no short form, no alpha).
    public static string? NormaliseColour(string? text)
    {
        if (text == null || text.Length != 7 || text[0] != '#')
            return null;
        for (int i = 1; i < text.Length; i++)
        {
            char c = text[i];
            bool hex = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
            if (!hex)
                return null;
        }
        return text.ToLowerInvariant();
    }

    // A line of colour `line` reads on a fill of colour `fill` when their contrast ratio is at least 3:1 (the WCAG threshold for
    // graphics). A line that does not read takes black or white instead, whichever reads better on the fill: only its colour
    // changes, never its style or its meaning.
    public static Windows.UI.Color LineOn(Windows.UI.Color fill, Windows.UI.Color line) => Reads(fill, line) ? line : Contrasting(fill);

    // True when a line of colour `line` reads on a fill of colour `fill` (a contrast ratio of at least 3:1).
    private static bool Reads(Windows.UI.Color fill, Windows.UI.Color line) => Contrast(Luminance(fill), Luminance(line)) >= 3;

    // Black or white, whichever contrasts more with `fill`.
    private static Windows.UI.Color Contrasting(Windows.UI.Color fill)
    {
        double background = Luminance(fill);
        return Contrast(background, 0) >= Contrast(background, 1) ? Microsoft.UI.Colors.Black : Microsoft.UI.Colors.White;
    }

    // The colour of the outline of a support of colour `fill`: the accent colour when it reads on the fill, else black or white.
    internal static Windows.UI.Color OutlineColour(Windows.UI.Color fill, Windows.UI.Color accent) =>
        Reads(fill, accent) ? accent : Contrasting(fill);

    // The brush of the outline of a support of colour `fill`: the accent brush of the theme when it is the outline colour, so that
    // it follows a change of theme, else a brush of black or white.
    public static Microsoft.UI.Xaml.Media.Brush OutlineBrush(Windows.UI.Color fill)
    {
        var accent = (Microsoft.UI.Xaml.Media.Brush)Microsoft.UI.Xaml.Application.Current.Resources["AccentFillColorDefaultBrush"];
        if (accent is not Microsoft.UI.Xaml.Media.SolidColorBrush solid)
            return new Microsoft.UI.Xaml.Media.SolidColorBrush(Contrasting(fill));
        Windows.UI.Color line = OutlineColour(fill, solid.Color);
        bool accentLine = line.R == solid.Color.R && line.G == solid.Color.G && line.B == solid.Color.B;
        return accentLine ? accent : new Microsoft.UI.Xaml.Media.SolidColorBrush(line);
    }

    // The relative luminance of a colour (WCAG 2), in 0 to 1.
    private static double Luminance(Windows.UI.Color colour)
    {
        return 0.2126 * Linear(colour.R) + 0.7152 * Linear(colour.G) + 0.0722 * Linear(colour.B);
    }

    private static double Linear(byte channel)
    {
        double value = channel / 255.0;
        return value <= 0.03928 ? value / 12.92 : Math.Pow((value + 0.055) / 1.055, 2.4);
    }

    private static double Contrast(double first, double second) => (Math.Max(first, second) + 0.05) / (Math.Min(first, second) + 0.05);

    // The shape of stored parameters (ShapeJson), with the polyline of a free silhouette; null when the text is not
    // a shape of the panel.
    internal static ShapeSpec? ShapeFromParamsJson(string json, out double[]? polyline)
    {
        polyline = null;
        try
        {
            using JsonDocument document = JsonDocument.Parse(json);
            if (document.RootElement.ValueKind != JsonValueKind.Object || Text(document.RootElement, "shape") == null)
                return null;
            using JsonDocument wrapper = JsonDocument.Parse("{\"type\":\"polygon\",\"params\":" + json + "}");
            return ReadShape(wrapper.RootElement, Array.Empty<double>(), 200, 200, out polyline);
        }
        catch (JsonException)
        {
            return null;
        }
    }

    private static void WriteShape(Utf8JsonWriter writer, ShapeSpec spec, double[]? polyline)
    {
        ShapeDetails d = spec.Details;
        writer.WriteString("shape", TokenOf(spec.Shape));
        writer.WriteNumber("width_mm", spec.WidthMm);
        writer.WriteNumber("height_mm", spec.HeightMm);
        switch (spec.Shape)
        {
            case "Regular polygon":
                writer.WriteNumber("sides", d.Sides);
                break;
            case "Star":
                writer.WriteNumber("points", d.Points);
                writer.WriteNumber("inner_percent", d.InnerPercent);
                break;
            case "Clover":
                writer.WriteNumber("petals", d.Petals);
                if (d.PetalWidthPercent is double petalWidth)
                    writer.WriteNumber("petal_width_percent", petalWidth);
                break;
            case "Crescent moon":
                writer.WriteNumber("crescent_percent", d.CrescentPercent);
                writer.WriteNumber("offset_percent", d.OffsetPercent);
                break;
            case "Rectangle":
            case "Square":
                writer.WriteNumber("corner_percent", d.CornerPercent);
                break;
            case "Drop":
                writer.WriteNumber("exponent", d.Exponent);
                break;
            case FreeSilhouette:
                if (polyline != null)
                {
                    writer.WriteStartArray("polyline");
                    for (int i = 0; i + 1 < polyline.Length; i += 2)
                    {
                        writer.WriteStartArray();
                        writer.WriteNumberValue(polyline[i]);
                        writer.WriteNumberValue(polyline[i + 1]);
                        writer.WriteEndArray();
                    }
                    writer.WriteEndArray();
                }
                break;
        }
    }

    // ---- the shape module ----

    // null when the parameters are valid, else the refusal of the module: the field name and the reason, for
    // example "sides: must be an integer from 3 to 12". Nothing is clamped or repaired.
    public static string? Validate(string json)
    {
        nint report = 0;
        int rc = Native.ShapeValidate(json, out report);
        try
        {
            if (rc == 0)
                return null;
            string? message = FirstError(report);
            return message ?? "The shape is not valid (error " + rc.ToString(CultureInfo.InvariantCulture) + ").";
        }
        finally
        {
            if (report != 0)
                Native.ReportFree(report);
        }
    }

    private static string? FirstError(nint report)
    {
        if (report == 0)
            return null;
        long count = Native.ReportCount(report);
        for (long i = 0; i < count; i++)
        {
            if (Native.ReportIssue(report, (nuint)i, out int severity, out _, out _) != 0 || severity != 2)
                continue;
            byte[]? text = ReadBytes((buffer, capacity) => Native.ReportText(report, (nuint)i, 3, buffer, capacity));
            if (text != null && text.Length > 0)
                return Encoding.UTF8.GetString(text);
        }
        return null;
    }

    // The closed polyline of one shape (flat x, y pairs in mm, origin at the centre of the bounding box), or null with
    // the refusal of the module in `problem`.
    public static double[]? Resolve(ShapeSpec spec, double[]? polyline, out string? problem)
    {
        string json = ShapeJson(spec, polyline);
        problem = Validate(json);
        if (problem != null)
            return null;
        nuint count = 0;
        int rc = Native.ShapeResolve(json, null, 0, &count);
        if (rc != 0 && rc != ErrCapacity)
        {
            problem = "The outline could not be computed (error " + rc.ToString(CultureInfo.InvariantCulture) + ").";
            return null;
        }
        var points = new double[checked((int)count * 2)];
        fixed (double* pointer = points)
            rc = Native.ShapeResolve(json, pointer, count, &count);
        if (rc != 0)
        {
            problem = "The outline could not be computed (error " + rc.ToString(CultureInfo.InvariantCulture) + ").";
            return null;
        }
        return points;
    }

    // The frame JSON of the module for the parameters (validated first), or null with the refusal in `problem`.
    public static string? FrameJson(string frameParams, out string? problem)
    {
        problem = Validate(frameParams);
        if (problem != null)
            return null;
        byte[]? bytes = ReadBytes((buffer, capacity) => Native.ShapeFrameJson(frameParams, buffer, capacity));
        if (bytes == null)
        {
            problem = "The frame could not be built.";
            return null;
        }
        return Encoding.UTF8.GetString(bytes);
    }

    // The stored frame with the members of the new frame JSON: every member the module does not produce (and
    // every member of the file this version does not know) stays as it was.
    public static string Merge(string original, string frame)
    {
        JsonObject target = JsonNode.Parse(original)!.AsObject();
        foreach (KeyValuePair<string, JsonNode?> member in JsonNode.Parse(frame)!.AsObject())
            target[member.Key] = member.Value?.DeepClone();
        return target.ToJsonString();
    }

    // The stored frame with a new name and nothing else changed.
    public static string WithName(string original, string name)
    {
        JsonObject target = JsonNode.Parse(original)!.AsObject();
        target["name"] = name;
        return target.ToJsonString();
    }

    // ---- the editor calls (run through ProjectSession.EditAsync / EditWithDependentsAsync) ----

    public static int Add(nint editor, string json, out uint id) => Native.EditorAddFrame(editor, json, out id);

    public static int Replace(nint editor, uint id, string json, int confirmDependents) =>
        Native.EditorReplaceItem(editor, Native.KindFrame, id, json, confirmDependents);

    public static int Remove(nint editor, uint id, int confirmDependents) =>
        Native.EditorRemoveItem(editor, Native.KindFrame, id, confirmDependents);

    // The display order of the frames: `ids` is a permutation of all the frames of the project.
    public static int SetOrder(nint editor, IReadOnlyList<uint> ids)
    {
        uint[] array = new uint[ids.Count];
        for (int i = 0; i < array.Length; i++)
            array[i] = ids[i];
        fixed (uint* pointer = array)
            return Native.EditorSetOrder(editor, Native.KindFrame, pointer, (nuint)array.Length);
    }

    // The two-call convention of the C API: the length needed, then the bytes. Null on an error.
    private delegate long ByteReader(byte* buffer, nuint capacity);

    private static byte[]? ReadBytes(ByteReader read)
    {
        long needed = read(null, 0);
        if (needed < 0)
            return null;
        var bytes = new byte[needed];
        if (needed == 0)
            return bytes;
        fixed (byte* pointer = bytes)
        {
            long written = read(pointer, (nuint)bytes.Length);
            return written == needed ? bytes : null;
        }
    }
}
