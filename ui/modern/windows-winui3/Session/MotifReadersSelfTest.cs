// The checks of the readers of a motif object (ImagesPage.MotifPatternOf, MotifStepOf, MotifAngleOf, MotifCellOf and MotifShapeOf):
// the stored motif of each pattern, the reading of each pattern's own object, a motif that holds no object, and an unknown pattern.
// Called by Settings.SelfTest. Each failing check is added to the list as a sentence.
using System.Collections.Generic;
using System.Text.Json.Nodes;
using Loomora.WinUI.Prototype.Pages;

namespace Loomora.WinUI.Session;

internal static class MotifReadersSelfTest
{
    // What the readers give for one motif: its pattern, its step (null for polygonal patterns), its hatching angle, its cell size
    // and its shape.
    private sealed record Readings(string Pattern, double? Step, double Angle, double Cell, string Shape);

    internal static void Run(List<string> failures)
    {
        CheckStoredMotifs(failures);
        CheckOwnObjects(failures);
        CheckMissingMotif(failures);
        CheckUnknownPattern(failures);
    }

    // The motif objects that JobsEntry.MotifObject writes, read back from their JSON text.
    private static void CheckStoredMotifs(List<string> failures)
    {
        Expect(failures, ReadingsOf(Stored(JobsEntry.MotifObject(new MotifParams("hatching", 30, 12, JobsEntry.SquaresShape, 10))))
                         == new Readings("hatching", 12, 30, 10, "squares"),
               "the stored hatching motif must read back its pattern, its step and its angle");
        Expect(failures, ReadingsOf(Stored(JobsEntry.MotifObject(new MotifParams("triangulation", 45, 8, JobsEntry.SquaresShape, 10))))
                         == new Readings("triangulation", 8, 45, 10, "squares"),
               "the stored triangulation motif must read back its pattern and its spacing as its step");
        Expect(failures, ReadingsOf(Stored(JobsEntry.MotifObject(new MotifParams("polygonal_patterns", 45, 10, "honeycomb", 12))))
                         == new Readings("polygonal_patterns", null, 45, 12, "honeycomb"),
               "the stored polygonal motif must read back its shape and its cell size, and no step");
        Expect(failures, ReadingsOf(Stored(JobsEntry.MotifObject(new MotifParams("eulerian_path", 45, 25, JobsEntry.SquaresShape, 10))))
                         == new Readings("eulerian_path", 25, 45, 10, "squares"),
               "the stored Eulerian path motif must read back its pattern and its spacing as its step");
    }

    // Each reader takes the member of its own pattern. A member a motif lacks reads as its default. The hatching angle is the one
    // member read whatever the pattern is.
    private static void CheckOwnObjects(List<string> failures)
    {
        Expect(failures, ReadingsOf(Motif("{\"pattern\":\"hatching\",\"hatching\":{\"step_mm\":12}}"))
                         == new Readings("hatching", 12, 45, 10, "squares"),
               "a hatching motif without angle_deg must read the default angle of 45 degrees");
        Expect(failures, ReadingsOf(Motif("{\"pattern\":\"triangulation\",\"triangulation\":{\"spacing_mm\":8},\"hatching\":{\"angle_deg\":30}}"))
                         == new Readings("triangulation", 8, 30, 10, "squares"),
               "the hatching angle must be read from the hatching object, whatever the pattern is");
        Expect(failures, ReadingsOf(Motif("{\"pattern\":\"polygonal_patterns\",\"polygonal_patterns\":{\"shape\":\"honeycomb\",\"cell_size_mm\":12}}"))
                         == new Readings("polygonal_patterns", null, 45, 12, "honeycomb"),
               "a polygonal motif must read its shape and its cell size, and no step");
        Expect(failures, ReadingsOf(Motif("{\"pattern\":\"polygonal_patterns\",\"polygonal_patterns\":{}}"))
                         == new Readings("polygonal_patterns", null, 45, 10, "squares"),
               "a polygonal motif without its members must read Squares and 10 mm");
        Expect(failures, ReadingsOf(Motif("{\"pattern\":\"eulerian_path\",\"eulerian_path\":{\"spacing_mm\":25}}"))
                         == new Readings("eulerian_path", 25, 45, 10, "squares"),
               "an Eulerian path motif must read its spacing as its step");
    }

    // A motif that holds no object reads as hatching with the defaults. A pattern that is not text is no pattern.
    private static void CheckMissingMotif(List<string> failures)
    {
        var missing = new Readings("hatching", null, 45, 10, "squares");
        Expect(failures, ReadingsOf(null) == missing,
               "a missing motif must read as hatching, with 45 degrees, 10 mm and Squares");
        Expect(failures, ReadingsOf(Motif("{}")) == missing,
               "a motif with no pattern must read as hatching, with the defaults");
        Expect(failures, ReadingsOf(Motif("{\"pattern\":5}")) == missing,
               "a pattern that is not text must read as hatching, with the defaults");
    }

    // An unknown pattern reads back as it is, with no step, and the defaults of the other readers.
    private static void CheckUnknownPattern(List<string> failures)
    {
        Expect(failures, ReadingsOf(Motif("{\"pattern\":\"spiral\",\"spiral\":{\"step_mm\":5}}"))
                         == new Readings("spiral", null, 45, 10, "squares"),
               "an unknown pattern must read back as it is, with no step and the defaults of the other readers");
    }

    // What the readers give for `motif`.
    private static Readings ReadingsOf(JsonObject? motif) => new(
        ImagesPage.MotifPatternOf(motif), ImagesPage.MotifStepOf(motif), ImagesPage.MotifAngleOf(motif),
        ImagesPage.MotifCellOf(motif), ImagesPage.MotifShapeOf(motif));

    // The motif object of a JSON text, or null for a text that is not an object.
    private static JsonObject? Motif(string json) => JsonNode.Parse(json)?.AsObject();

    // The JSON text of a motif object, read back as a new object.
    private static JsonObject Stored(JsonObject motif) => JsonNode.Parse(motif.ToJsonString())!.AsObject();

    private static void Expect(List<string> failures, bool condition, string what)
    {
        if (!condition)
            failures.Add(what);
    }
}
