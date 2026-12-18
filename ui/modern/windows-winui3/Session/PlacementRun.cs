// The computation of the nails (loomora_placement_run, contracts/c-api-placement.md "Run", spec 005 T041 and T042). The
// page gives the parameters, the box and the outline of the support and its exclusion polygons (the polylines the frame
// stores, in mm from the centre); the backend checks them, computes the nails and reports. This file only marshals the
// call and reads its answer: no rule of placement is written here (principle II). The run is blocking and is called on a
// worker thread by ProjectSession.RunPlacementAsync, with the progress bridge of the session.
using System;
using System.Collections.Generic;
using System.Globalization;
using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;

namespace Loomora.WinUI.Session;

// What a run is given: the JSON of the parameters (JobsEntry.PlacementJson: the fill of the composition with the minimum
// distance and the nail diameter of the chosen nailing area), the box of the support in mm, its outline and its exclusion
// polygons, as x, y pairs, and the picture of the run (null for the outline placement, which reads none).
internal sealed record PlacementRequest(string ParamsJson, double WidthMm, double HeightMm, double[] Outline,
                                        IReadOnlyList<double[]> Exclusions, PlacementPicture? Picture = null);

// The picture of a run: the adjusted picture as 8-bit luminance, row 0 at the top, Width * Height bytes, each side at most
// 4096 (loomora_placement_input.gray). Type is the picture type saved with the picture (images.<id>.adjustments.type), null
// when it cannot be read: the run then gives no picture_type member.
internal sealed record PlacementPicture(byte[] Luminance, int Width, int Height, string? Type = null);

// The report of a run (data-model.md, section 4): the nails requested, the nails placed and the first cause of a
// shortfall (`none` when every nail was placed).
internal sealed record PlacementReport(long Requested, long Placed, string Reason, long DroppedConstraintSides = 0)
{
    // The text of FR-015 (contracts/ui-generate-nails.md): every nail placed, or how many were and why not. The contour mode
    // (ADR 0036) adds how many sides of the shape the triangulation could not keep, when there are some.
    public string Text(string name)
    {
        string text = Placed == Requested
            ? Placed.ToString(CultureInfo.InvariantCulture) + " nails created in \"" + name + "\"."
            : Placed.ToString(CultureInfo.InvariantCulture) + " of " + Requested.ToString(CultureInfo.InvariantCulture) +
              " nails created: " + ReasonText(Reason) + ".";
        return DroppedConstraintSides > 0 ? text + " " + ConstraintText(DroppedConstraintSides) : text;
    }

    // The sentence of the sides left out of the triangulation: they touch another side, or lie within 0.001 mm of it.
    internal static string ConstraintText(long count) => count == 1
        ? "1 side of the shape was left out of the triangulation: it touches another side or lies within 0.001 mm of it."
        : count.ToString(CultureInfo.InvariantCulture) + " sides of the shape were left out of the triangulation: each touches " +
          "another side or lies within 0.001 mm of it.";

    // The reason texts of contracts/ui-generate-nails.md.
    internal static string ReasonText(string reason) => reason switch
    {
        "no_room" => "there is no room left at the minimum distance",
        "min_distance" => "some nails would have been closer than the minimum distance",
        "no_edge" => "the picture has no edge in the chosen nailing areas",
        "no_detail" => "the picture has no detail, the nails are spread evenly",
        "no_nailing_area" => "the chosen nailing areas are empty",
        "outside_nailing_area" => "some nails would have been outside the nailing area of the layout",
        _ => "the computation stopped before every nail was placed",
    };
}

// The outcome of a run. Succeeded: Nails holds the placed nails (the caller disposes them) and Report the report.
// Otherwise Code is the status; Field is the JSON name the backend refused (LOOMORA_ERR_INVALID_ITEM) and Reason a text
// the backend did not give (a refusal by the session, for example).
internal sealed record PlacementRunOutcome(int Code, string Field, string Reason, NailSet? Nails, PlacementReport? Report)
{
    public bool Succeeded => Code == 0 && Nails != null && Report != null;
}

// The geometry of a support for a run, read from the frame the session holds.
internal static class PlacementGeometry
{
    // The box of the support in mm: its dimensions, else the extent of its outline.
    internal static (double Width, double Height) BoxOf(FrameInfo frame)
    {
        if (frame.WidthMm > 0 && frame.HeightMm > 0)
            return (frame.WidthMm, frame.HeightMm);
        return (Extent(frame.Outline, 0), Extent(frame.Outline, 1));
    }

    // The exclusion polygons of a frame (the polyline of each exclusion, as stored), as x, y pairs in mm from the centre.
    internal static IReadOnlyList<double[]> ExclusionsOf(string frameJson)
    {
        var polygons = new List<double[]>();
        try
        {
            using JsonDocument document = JsonDocument.Parse(frameJson);
            if (!document.RootElement.TryGetProperty("exclusions", out JsonElement exclusions) ||
                exclusions.ValueKind != JsonValueKind.Array)
                return polygons;
            foreach (JsonElement zone in exclusions.EnumerateArray())
            {
                if (zone.ValueKind != JsonValueKind.Object ||
                    !zone.TryGetProperty("polyline", out JsonElement polyline) || polyline.ValueKind != JsonValueKind.Array)
                    continue;
                var flat = new List<double>();
                bool whole = true;
                foreach (JsonElement point in polyline.EnumerateArray())
                {
                    if (point.ValueKind == JsonValueKind.Array && point.GetArrayLength() == 2 &&
                        point[0].TryGetDouble(out double x) && point[1].TryGetDouble(out double y))
                    {
                        flat.Add(x);
                        flat.Add(y);
                    }
                    else
                    {
                        whole = false;
                    }
                }
                if (whole && flat.Count >= 6)
                    polygons.Add(flat.ToArray());
            }
        }
        catch (JsonException)
        {
            // an unreadable frame gives no exclusion: the backend checks the outline it is given
        }
        return polygons;
    }

    private static double Extent(double[] outline, int axis)
    {
        if (outline.Length < 2)
            return 0;
        double min = double.MaxValue;
        double max = double.MinValue;
        for (int i = axis; i < outline.Length; i += 2)
        {
            min = Math.Min(min, outline[i]);
            max = Math.Max(max, outline[i]);
        }
        return max - min;
    }
}

// The calls into Native.cs of a run: unsafe code kept out of the async methods of the session. Every method here is plain
// and synchronous, and runs on the worker thread.
internal static unsafe class PlacementRunBackend
{
    private const int FieldCapacity = 128;

    // Runs the placement on `editor`, then reads the nails and the report and frees the handle. The arrays of the input
    // are pinned for the call only.
    internal static PlacementRunOutcome Run(nint editor, PlacementRequest request, ProjectBackend.Bridge bridge)
    {
        Marshalled data = MarshalRequest(request);
        byte* field = stackalloc byte[FieldCapacity];

        int code;
        nint handle = 0;
        fixed (byte* paramsPointer = data.Parameters)
        fixed (Native.LoomoraPoint* outlinePointer = data.Outline)
        fixed (Native.LoomoraPoint* exclusionPointer = data.Exclusions)
        fixed (nuint* countPointer = data.Counts)
        fixed (byte* grayPointer = data.Picture?.Luminance)
        {
            Native.LoomoraPlacementInput input = Describe(data, paramsPointer, outlinePointer, exclusionPointer,
                                                          countPointer, grayPointer);
            code = Native.PlacementRun(editor, &input, bridge.Pointer, 0, out handle, field, (nuint)FieldCapacity);
            bridge.KeepAlive();
        }

        if (code != 0)
        {
            string refused = code == Native.ErrInvalidItem ? Decode(field, FieldCapacity) : string.Empty;
            return new PlacementRunOutcome(code, refused, string.Empty, null, null);
        }
        try
        {
            NailSet? nails = NailSet.FromPlacement(handle);
            PlacementReport? report = ParseReport(ReportText(handle));
            if (nails == null || report == null)
            {
                nails?.Dispose();
                return new PlacementRunOutcome(Native.ErrInternal, string.Empty, string.Empty, null, null);
            }
            return new PlacementRunOutcome(0, string.Empty, string.Empty, nails, report);
        }
        finally
        {
            Native.PlacementFree(handle);
        }
    }

    // Checks the whole input of the run of `request` before its computation (loomora_placement_validate): the same input as
    // Run builds, so that the check refuses exactly what the run refuses. Returns the code (0 when every rule holds); the
    // refusal is written to field and message, as PlacementBackend.Check does.
    internal static int Validate(nint editor, PlacementRequest request, byte[] field, byte[] message)
    {
        Marshalled data = MarshalRequest(request);
        int code;
        fixed (byte* paramsPointer = data.Parameters)
        fixed (Native.LoomoraPoint* outlinePointer = data.Outline)
        fixed (Native.LoomoraPoint* exclusionPointer = data.Exclusions)
        fixed (nuint* countPointer = data.Counts)
        fixed (byte* grayPointer = data.Picture?.Luminance)
        fixed (byte* fieldPointer = field)
        fixed (byte* messagePointer = message)
        {
            Native.LoomoraPlacementInput input = Describe(data, paramsPointer, outlinePointer, exclusionPointer,
                                                          countPointer, grayPointer);
            code = Native.PlacementValidate(editor, &input, fieldPointer, (nuint)field.Length, messagePointer,
                                            (nuint)message.Length);
        }
        return code;
    }

    // The arrays of a request as the native input holds them: the parameters UTF-8 and NUL-terminated, the outline and the
    // exclusion polygons as points (the polygons one after the other), and the vertex count of each exclusion polygon.
    private static Marshalled MarshalRequest(PlacementRequest request)
    {
        var zones = new List<Native.LoomoraPoint>();
        var counts = new nuint[request.Exclusions.Count];
        for (int i = 0; i < counts.Length; i++)
        {
            counts[i] = (nuint)(request.Exclusions[i].Length / 2);
            zones.AddRange(Points(request.Exclusions[i]));
        }
        return new Marshalled(Encoding.UTF8.GetBytes(ParamsOf(request) + "\0"), Points(request.Outline), zones.ToArray(),
                              counts, request.WidthMm, request.HeightMm, request.Picture);
    }

    // The parameters text of a run: the request's text, with the member picture_type added when the run reads a picture
    // whose type is known. It is a run-time value only: the fill stored in the project never holds it. An
    // outline-only run, or a picture with no known type, gets the text as it is.
    private static string ParamsOf(PlacementRequest request)
    {
        if (request.Picture?.Type is not string type)
            return request.ParamsJson;
        JsonObject json = JsonNode.Parse(request.ParamsJson) as JsonObject ?? new JsonObject();
        json["picture_type"] = type;
        return json.ToJsonString();
    }

    // The managed arrays behind a native input; the caller pins them for the call only.
    private sealed record Marshalled(byte[] Parameters, Native.LoomoraPoint[] Outline, Native.LoomoraPoint[] Exclusions,
                                     nuint[] Counts, double WidthMm, double HeightMm, PlacementPicture? Picture);

    // The native input over the pinned arrays. Gray and its sides are those of the picture of the request; with no picture
    // (the outline placement) Gray is NULL and the sides are 0.
    private static Native.LoomoraPlacementInput Describe(Marshalled data, byte* parameters, Native.LoomoraPoint* outline,
                                                         Native.LoomoraPoint* exclusions, nuint* counts, byte* gray)
    {
        return new Native.LoomoraPlacementInput
        {
            ParamsJson = parameters,
            WidthMm = data.WidthMm,
            HeightMm = data.HeightMm,
            Outline = outline,
            OutlineCount = (nuint)data.Outline.Length,
            Exclusions = exclusions,
            ExclusionCounts = counts,
            ExclusionTotal = (nuint)data.Counts.Length,
            Gray = gray,
            GrayWidth = data.Picture == null ? 0u : (uint)data.Picture.Width,
            GrayHeight = data.Picture == null ? 0u : (uint)data.Picture.Height,
        };
    }

    // The flat x, y pairs as loomora_point records.
    private static Native.LoomoraPoint[] Points(double[] flat)
    {
        var points = new Native.LoomoraPoint[flat.Length / 2];
        for (int i = 0; i < points.Length; i++)
            points[i] = new Native.LoomoraPoint { X = flat[2 * i], Y = flat[2 * i + 1] };
        return points;
    }

    // The JSON report of the run (loomora_placement_report: its length first, then the bytes).
    private static string? ReportText(nint handle)
    {
        long needed = Native.PlacementReport(handle, null, 0);
        if (needed <= 0)
            return null;
        var buffer = new byte[needed];
        fixed (byte* pointer = buffer)
        {
            if (Native.PlacementReport(handle, pointer, (nuint)buffer.Length) != needed)
                return null;
        }
        return Encoding.UTF8.GetString(buffer);
    }

    private static PlacementReport? ParseReport(string? json)
    {
        if (json == null)
            return null;
        try
        {
            using JsonDocument document = JsonDocument.Parse(json);
            JsonElement root = document.RootElement;
            if (root.ValueKind != JsonValueKind.Object ||
                !root.TryGetProperty("requested", out JsonElement requested) || !requested.TryGetInt64(out long asked) ||
                !root.TryGetProperty("placed", out JsonElement placed) || !placed.TryGetInt64(out long made) ||
                !root.TryGetProperty("reason", out JsonElement reason) || reason.ValueKind != JsonValueKind.String)
                return null;
            // dropped_constraint_sides is written by the contour mode of a mesh only (ADR 0036); absent means none.
            long dropped = root.TryGetProperty("dropped_constraint_sides", out JsonElement sides) &&
                           sides.TryGetInt64(out long count) ? count : 0;
            return new PlacementReport(asked, made, reason.GetString() ?? "none", dropped);
        }
        catch (JsonException)
        {
            return null;
        }
    }

    // The NUL-terminated UTF-8 text of a buffer of `capacity` bytes.
    private static string Decode(byte* buffer, int capacity)
    {
        int length = 0;
        while (length < capacity && buffer[length] != 0)
            length++;
        return Encoding.UTF8.GetString(buffer, length);
    }
}
