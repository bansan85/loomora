// The checks of the Supports editor that need no UI: the Shape and Fixed nails sub-tabs share one layout (the rail beside the
// stage on a wide page, under it on a narrow one), the stage of Shape names the size of the support, and the outline of a support
// is the accent colour where it reads on the fill, else black or white (SupportStore.OutlineColour), and it is drawn 2 px wide
// (DrawingStyle.SupportThickness). The Shape and Fixed nails sub-tabs, the ranges and the reasons of the fixed nail sets, the
// shapes and the default specs of a nailing area, and the stage orientation are checked here too. The editor stores its
// changes in order (SerialWork), a new support starts on the defaults of its tile, and Enter is the key that commits a value.
// The view options of Fixed nails (the check boxes of the stage) are checked too. The page listens to the session only while
// it is loaded. The nail sets of a support on its list thumbnail (the dots of one set, the badge of two or more sets) and the
// placement of their dots are checked too.
// Called by Settings.SelfTest. Each failing check is added to the list as a sentence.
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Threading.Tasks;
using Loomora.WinUI.Session;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media.Animation;
using Microsoft.UI.Xaml.Shapes;
using Windows.Foundation;
using Windows.System;
using ShapePath = Microsoft.UI.Xaml.Shapes.Path;

namespace Loomora.WinUI.Prototype.Pages;

internal static class SupportsPageSelfTest
{
    internal static void Run(List<string> failures)
    {
        CheckWorkbench(failures);
        CheckShapeReadout(failures);
        CheckFieldFrameAlignment(failures);
        CheckCornerSpinRange(failures);
        CheckRefusedInput(failures);
        CheckAccordion(failures);
        CheckRunStarts(failures);
        CheckRunOutcome(failures);
        CheckRunEnds(failures);
        CheckGridSpacingRule(failures);
        CheckAreaHandles(failures);
        CheckOutlineColour(failures);
        CheckOutlineThickness(failures);
        CheckExplodedViewsShipped(failures);
        CheckIntroBlink(failures);
        CheckSubTabs(failures);
        CheckFixedFills(failures);
        CheckFillLabels(failures);
        CheckInteriorOptions(failures);
        CheckPlacementLabels(failures);
        CheckNailCount(failures);
        CheckAnchoredUseKeepsFixedSet(failures);
        CheckStoredSetReadOnly(failures);
        CheckNailingAreaKeys(failures);
        CheckNailingAreaThumbnails(failures);
        CheckShapeBoxes(failures);
        CheckDefaultSpecs(failures);
        CheckFillIcons(failures);
        CheckIconNails(failures);
        CheckFixedSetFill(failures);
        CheckMinDistanceDefault(failures);
        CheckMinDistanceLabel(failures);
        CheckGridSpacingDefault(failures);
        CheckSetDescription(failures);
        CheckSetNameTyping(failures);
        CheckSetNameEditable(failures);
        CheckFixedSetBoxEnabled(failures);
        CheckNameMessage(failures);
        CheckFit(failures);
        CheckStarTipAtTop(failures);
        CheckStageOrientation(failures);
        CheckCommitKey(failures);
        CheckNewSupportSpecs(failures);
        CheckSerialStores(failures);
        CheckFixedBlocks(failures);
        CheckViewOptions(failures);
        CheckSupportNameFollows(failures);
        CheckEnlargedNails(failures);
        CheckColourCase(failures);
        CheckFixedSetNames(failures);
        CheckSessionListenerFollowsLoad(failures);
        CheckNailSetMarks(failures);
        CheckNailSetCount(failures);
        CheckNailDotPlacement(failures);
    }

    // A support with no nail set shows no mark, one set shows its dots, and two or more sets show a badge with their count. The badge
    // is black or white, whichever reads on the fill, and its text is the other one.
    private static void CheckNailSetMarks(List<string> failures)
    {
        SupportItem none = ListRow(0);
        SupportItem one = ListRow(1);
        SupportItem two = ListRow(2);
        SupportItem five = ListRow(5);
        Expect(failures, none.DotsVisibility == Visibility.Collapsed && none.BadgeVisibility == Visibility.Collapsed,
            "a support with no nail set must show neither dots nor a badge");
        Expect(failures, one.DotsVisibility == Visibility.Visible && one.BadgeVisibility == Visibility.Collapsed,
            "a support with one nail set must show its dots and no badge");
        Expect(failures, two.DotsVisibility == Visibility.Collapsed && two.BadgeVisibility == Visibility.Visible && two.BadgeText == "2",
            "a support with two nail sets must show a badge with the count 2 and no dots");
        Expect(failures, five.BadgeVisibility == Visibility.Visible && five.BadgeText == "5",
            "a support with five nail sets must show a badge with the count 5");
        Expect(failures, SameRgb(((Microsoft.UI.Xaml.Media.SolidColorBrush)two.BadgeFill).Color, Microsoft.UI.Colors.Black)
            && SameRgb(((Microsoft.UI.Xaml.Media.SolidColorBrush)two.BadgeForeground).Color, Microsoft.UI.Colors.White),
            "on a white support the badge must be black, with white text");
    }

    // A 2D support as the list shows it, with a number of nail sets and no outline: only its marks are read.
    private static SupportItem ListRow(int sets) =>
        new SupportItem(1, "Support", false, new ShapeSpec("Circle", 200, 200, new ShapeDetails()), null,
            Array.Empty<ZoneItem>(), "{}", "#ffffff", Array.Empty<double>())
        { NailSets = new SupportNailSets(sets) };

    // A support counts the 2D layouts of its own frame as its nail sets. A layout of another frame, or a 3D one, is not counted.
    private static void CheckNailSetCount(List<string> failures)
    {
        var layouts = new List<LayoutInfo>
        {
            new LayoutInfo(1, "Top", 7, false, 10, "{}"),
            new LayoutInfo(2, "Bottom", 7, false, 3, "{}"),
            new LayoutInfo(3, "Other", 8, false, 3, "{}"),
            new LayoutInfo(4, "Model", 7, true, 3, "{}"),
        };
        Expect(failures, SupportStore.NailSetsOf(7, layouts) == 2,
            "a support must count the 2D layouts of its own frame as its nail sets");
        Expect(failures, SupportStore.NailSetsOf(9, layouts) == 0,
            "a support with no layout must count no nail set");
    }

    // The dots of a set are placed as the outline is in the list thumbnail: a nail at the centre of the support lies at the centre of the
    // 48 px square, and a nail on the outline lies where the outline draws that point.
    private static void CheckNailDotPlacement(List<string> failures)
    {
        double[] rectangle = { -100, -50, 100, -50, 100, 50, -100, 50 };
        List<Point>? dots = SupportPoints.FitNails(rectangle, new[] { (0.0, 0.0), (100.0, 50.0) }, 48);
        Microsoft.UI.Xaml.Media.PointCollection outline = SupportPoints.Fit(rectangle, 48)!;
        Expect(failures, dots != null && dots.Count == 2, "every nail of a set must get a dot position");
        Expect(failures, dots != null && NearExact(dots[0].X, 24) && NearExact(dots[0].Y, 24),
            "a nail at the centre of the support must lie at the centre of the 48 px square");
        Expect(failures, dots != null && NearExact(dots[1].X, outline[2].X) && NearExact(dots[1].Y, outline[2].Y),
            "a nail on the outline must lie where the outline draws its point");
        Expect(failures, SupportPoints.FitNails(new double[] { 0, 0, 0, 0 }, new[] { (0.0, 0.0) }, 48) == null,
            "a support with no extent must get no dot position");
    }

    // A new fixed nail set takes its description, numbered from 2 while a set of the support holds that name.
    private static void CheckFixedSetNames(List<string> failures)
    {
        Expect(failures, SupportsPage.FixedSetNameFor("Rectangle", new[] { "Top" }) == "Rectangle",
            "a new fixed nail set takes its description when no set holds it");
        Expect(failures, SupportsPage.FixedSetNameFor("Rectangle", new[] { "Rectangle" }) == "Rectangle 2",
            "a new fixed nail set takes the number 2 after a set that holds its description");
        Expect(failures, SupportsPage.FixedSetNameFor("Rectangle", new[] { "Rectangle", "Rectangle 2" }) == "Rectangle 3",
            "a new fixed nail set takes the lowest free number after its description");
    }

    // A colour is stored as typed: its letter case is kept, and the other text is refused.
    private static void CheckColourCase(List<string> failures)
    {
        Expect(failures, SupportStore.NormaliseColour("#1A2B3C") == "#1A2B3C",
            "a colour typed in upper case must be stored in upper case");
        Expect(failures, SupportStore.NormaliseColour("#1a2b3c") == "#1a2b3c",
            "a colour typed in lower case must be stored in lower case");
        Expect(failures, SupportStore.NormaliseColour("#1A2b3C") == "#1A2b3C",
            "a colour with mixed case must keep its case");
        Expect(failures, SupportStore.NormaliseColour("#12345") == null,
            "a colour with five digits must be refused");
    }

    // The sub-tabs of the support editor are Shape, then Fixed nails. The SelectorBar items of the XAML follow this order.
    private static void CheckSubTabs(List<string> failures)
    {
        Expect(failures, Enum.GetValues<SupportTab>().SequenceEqual(new[] { SupportTab.Shape, SupportTab.FixedNails }),
            "the sub-tabs of the support editor must be Shape, then Fixed nails");
    }

    // The Fill dropdown of Fixed nails lists Outline and Interior only, in that order.
    private static void CheckFixedFills(List<string> failures)
    {
        Expect(failures, SupportsPage.FixedFills.SequenceEqual(new[] { "outline", "interior" }),
            "the Fill list of Fixed nails must be Outline and Interior only");
    }

    // The interior fill is shown as Interior, the antonym of Outline. Its value is interior in the core and in the stored sets.
    private static void CheckFillLabels(List<string> failures)
    {
        Expect(failures, SupportsPage.FillLabel("outline") == "Outline" && SupportsPage.FillLabel("interior") == "Interior",
            "the Fill list of Fixed nails must show Outline and Interior (the interior fill)");
    }

    // The check box Combine with outline and the placement choice are shown for the Interior fill only. A new set is checked and Delaunay.
    // A stored set without the members reads unchecked and grid (FixedNailsSelfTest).
    private static void CheckInteriorOptions(List<string> failures)
    {
        Expect(failures, SupportsPage.DefaultOutline,
            "the Combine with outline check box of a new fixed nail set must be checked");
        Expect(failures, SupportsPage.DefaultMethod == "delaunay",
            "the placement of a new fixed nail set must be Delaunay");
        Expect(failures, SupportsPage.InteriorOptionsShown("interior") && !SupportsPage.InteriorOptionsShown("outline"),
            "the Combine with outline check box and the placement must be shown for the Interior fill only");
    }

    // The placement of the Interior fill lists Delaunay, then Grid, and shows them as their names.
    private static void CheckPlacementLabels(List<string> failures)
    {
        Expect(failures, SupportsPage.FixedPlacements.SequenceEqual(new[] { "delaunay", "grid" }),
            "the placement list of Fixed nails must be Delaunay, then Grid");
        Expect(failures, SupportsPage.PlacementLabel("delaunay") == "Delaunay" && SupportsPage.PlacementLabel("grid") == "Grid",
            "the placement of Fixed nails must show Delaunay and Grid");
    }

    // The maximum number of nails of a fixed nail set is a whole number from 5 to 100,000, and 500 by default.
    private static void CheckNailCount(List<string> failures)
    {
        Expect(failures, SupportsPage.NailCountMin == 5 && SupportsPage.NailCountMax == 100000 && SupportsPage.NailCountDefault == 500,
            "the maximum number of nails must range from 5 to 100,000, with 500 by default");
        Expect(failures, SupportsPage.NailCountRange == "5 to 100,000, default 500",
            "the maximum number of nails must be described as 5 to 100,000, default 500");
        Expect(failures, SupportsPage.NailCountRule.Problem(500) == null && SupportsPage.NailCountRule.Problem(12.5) != null,
            "the maximum number of nails must refuse a decimal and take a whole number");
    }

    // A String that uses its support with an image that has anchored nails does not block the fixed nail sets of the support. The
    // fields of a set follow the set alone: a set that a String names is read only, any other set is editable and its run starts.
    private static void CheckAnchoredUseKeepsFixedSet(List<string> failures)
    {
        var used = new FixedSetSummary(5, "Ring", 2, 0, 0, new[] { "Logo" });
        var unused = new FixedSetSummary(6, "Spare", 2, 0, 0, Array.Empty<string>());
        bool editable = SupportsPage.FixedFieldsEditable(unused, lightProject: false, working: false);
        Expect(failures, editable,
            "a fixed nail set that no String names must stay editable when a String uses its support with an anchored set");
        Expect(failures, SupportsPage.RunStarts(setShown: true, editable: editable, problem: null),
            "a run of a fixed nail set that no String names must start when a String uses its support with an anchored set");
        Expect(failures, !SupportsPage.FixedFieldsEditable(used, lightProject: false, working: false),
            "a fixed nail set that a String names must stay read only");
    }

    // A fixed nail set is read only while a String uses it, and every set of a light project is. A new set and a stored set that no
    // String uses are editable. The note of a set in use says it is read only and names the Strings. A set in no use has no note.
    private static void CheckStoredSetReadOnly(List<string> failures)
    {
        var used = new FixedSetSummary(5, "Ring", 2, 0, 0, new[] { "Logo" });
        var unused = new FixedSetSummary(6, "Spare", 2, 0, 0, Array.Empty<string>());
        Expect(failures, SupportsPage.FixedSetIsEditable(null, lightProject: false), "a new fixed nail set must be editable");
        Expect(failures, SupportsPage.FixedSetIsEditable(unused, lightProject: false),
            "a stored fixed nail set that no String uses must be editable");
        Expect(failures, !SupportsPage.FixedSetIsEditable(used, lightProject: false),
            "a stored fixed nail set that a String uses must be read only");
        Expect(failures, !SupportsPage.FixedSetIsEditable(null, lightProject: true) && !SupportsPage.FixedSetIsEditable(unused, lightProject: true),
            "a fixed nail set of a light project must be read only");
        string note = SupportsPage.StoredSetNote(used);
        Expect(failures, note.Contains("read only") && note.Contains("Logo"),
            "the note of a fixed nail set in use must say it is read only and name the Strings that use it");
        Expect(failures, SupportsPage.StoredSetNote(unused).Length == 0, "a fixed nail set that no String uses must have no note");
    }

    // The Nailing area dropdown of Fixed nails lists the eleven shapes of the support picker, in its order, CSV coordinates last.
    private static void CheckNailingAreaKeys(List<string> failures)
    {
        Expect(failures, SupportsPage.NailingAreaKeys.Count == 11, "the Nailing area dropdown must list the eleven shapes");
        Expect(failures, SupportsPage.NailingAreaKeys[0] == "circle", "the first shape of the Nailing area dropdown must be the circle");
        Expect(failures, SupportsPage.NailingAreaKeys[^1] == "free",
            "CSV coordinates must be the last shape of the Nailing area dropdown, where it is disabled");
    }

    // The thumbnails of the Nailing area dropdown draw the nailing area as the stage does: its outline only, dashed, in the one
    // nailing area colour of the app (DrawingStyle.NailingAreaColor).
    private static void CheckNailingAreaThumbnails(List<string> failures)
    {
        foreach (string token in SupportsPage.NailingAreaKeys.Where(token => token != "free"))
        {
            Polygon? outline = SupportsPage.ShapeThumbnail(token) is Canvas canvas && canvas.Children.Count == 1
                ? canvas.Children[0] as Polygon
                : null;
            Expect(failures, outline != null, "the thumbnail of the " + token + " nailing area must draw its outline");
            if (outline == null)
                continue;
            Expect(failures, outline.Stroke is Microsoft.UI.Xaml.Media.SolidColorBrush stroke && SameArgb(stroke.Color, DrawingStyle.NailingAreaColor),
                "the outline of the " + token + " thumbnail must take the nailing area colour");
            Expect(failures, outline.StrokeDashArray.Count > 0, "the outline of the " + token + " thumbnail must be dashed");
            Expect(failures, outline.Fill == null, "the " + token + " thumbnail must draw the outline only, with no fill");
        }
    }

    private static bool SameArgb(Windows.UI.Color colour, Windows.UI.Color expected) => colour.A == expected.A && SameRgb(colour, expected);

    // A shape thumbnail takes the nailing area defaults: 200 by 150 mm, and a 200 mm square for the circle and the square.
    private static void CheckShapeBoxes(List<string> failures)
    {
        Expect(failures, SupportsPage.ShapeBoxOf("circle") == (200, 200), "a circle must be drawn in a 200 mm square");
        Expect(failures, SupportsPage.ShapeBoxOf("square") == (200, 200), "a square must be drawn in a 200 mm square");
        Expect(failures, SupportsPage.ShapeBoxOf("rectangle") == (200, 150), "a rectangle must be drawn in 200 by 150 mm");
        Expect(failures, SupportsPage.ShapeBoxOf("ellipse") == (200, 150), "an ellipse must be drawn in 200 by 150 mm");
    }

    // A new fixed nail set starts on the box of its shape and on the default details of the support picker, as a new support does.
    private static void CheckDefaultSpecs(List<string> failures)
    {
        Expect(failures, SupportsPage.DefaultSpecOf("circle") == new ShapeSpec("Circle", 200, 200, new ShapeDetails()),
            "a new circle fixed nail set must start with a 200 mm diameter and the default details");
        Expect(failures, SupportsPage.DefaultSpecOf("drop") == new ShapeSpec("Drop", 200, 150, new ShapeDetails()),
            "a new drop fixed nail set must start in a 200 by 150 mm box with the default exponent m");
        Expect(failures, SupportsPage.DefaultSpecOf("clover") == new ShapeSpec("Clover", 200, 150, new ShapeDetails()),
            "a new clover fixed nail set must start with the default number of petals");
    }

    // The icon of each Fixed nails fill, in the order of PlacementIcons: Outline 0, Interior 3.
    private static void CheckFillIcons(List<string> failures)
    {
        Expect(failures, SupportsPage.IconIndexOf("outline") == 0, "the Outline fill must use icon 0");
        Expect(failures, SupportsPage.IconIndexOf("interior") == 3, "the Interior fill must use icon 3");
    }

    // The icons of the Fixed nails fills draw nails.
    private static void CheckIconNails(List<string> failures)
    {
        foreach (string fill in SupportsPage.FixedFills)
            Expect(failures, PlacementIcons.NailPoints(SupportsPage.IconIndexOf(fill)).Count > 0,
                "the icon of the " + fill + " fill must draw nails");
    }

    // The Fill miniature of Fixed nails draws the support and its nails only: no black shape, and every nail twice as large as in
    // the placement icons, so that the nails on the outline stay visible.
    private static void CheckFixedSetFill(List<string> failures)
    {
        Expect(failures, PlacementIcons.FixedSetNailRadius == 2 * PlacementIcons.NailRadius,
            "the nails of the Fixed nails fill miniatures must be twice as large as the nails of the placement icons");
        foreach (string fill in SupportsPage.FixedFills)
        {
            int placement = SupportsPage.IconIndexOf(fill);
            var icon = new Canvas();
            PlacementIcons.FixedSetFill(icon, placement);
            var paths = icon.Children.OfType<ShapePath>().ToList();
            Expect(failures, icon.Children.Count == 2 && paths.Count == 2,
                "the " + fill + " fill miniature must draw the support and its nails only");
            Expect(failures, paths.All(path => !IsBlack(path.Fill)),
                "the " + fill + " fill miniature must draw no black shape");
            var nails = paths.Count == 2 ? paths[1].Data as Microsoft.UI.Xaml.Media.GeometryGroup : null;
            Expect(failures, nails != null && nails.Children.Count == PlacementIcons.NailPoints(placement).Count,
                "the " + fill + " fill miniature must draw every nail");
            Expect(failures, nails != null && nails.Children.OfType<Microsoft.UI.Xaml.Media.EllipseGeometry>()
                    .All(nail => XamlChecks.SameSingle(nail.RadiusX, PlacementIcons.FixedSetNailRadius)
                        && XamlChecks.SameSingle(nail.RadiusY, PlacementIcons.FixedSetNailRadius)),
                "the nails of the " + fill + " fill miniature must have the doubled radius");
        }
    }

    private static bool IsBlack(Microsoft.UI.Xaml.Media.Brush? brush) =>
        brush is Microsoft.UI.Xaml.Media.SolidColorBrush solid && SameRgb(solid.Color, Microsoft.UI.Colors.Black);

    // The minimum distance of a new fixed nail set is 1 cm (10 mm).
    private static void CheckMinDistanceDefault(List<string> failures)
    {
        Expect(failures, SupportsPage.DefaultMinDistanceMm == 10,
            "the minimum distance of a new fixed nail set must be 10 mm (1 cm)");
    }

    // The minimum distance is labelled Minimum distance. Its help text keeps the meaning: nail centres, and the support edge.
    private static void CheckMinDistanceLabel(List<string> failures)
    {
        Expect(failures, SupportsPage.FixedMinDistanceLabel == "Minimum distance (mm)",
            "the minimum distance of Fixed nails must be labelled Minimum distance (mm)");
        Expect(failures, SupportsPage.FixedMinDistanceName == "Minimum distance in millimetres",
            "the minimum distance of Fixed nails must be named Minimum distance in millimetres");
        Expect(failures,
            SupportsPage.FixedMinDistanceHelp == "The smallest distance between the centres of two nails, and between a nail centre and the edge of the support, in millimetres.",
            "the help text of the minimum distance must say that it applies between nail centres and between a nail centre and the support edge");
    }

    // A new fixed nail set takes a grid spacing of 1 cm, a multiple of its default minimum distance, so its Grid placement is valid.
    private static void CheckGridSpacingDefault(List<string> failures)
    {
        Expect(failures, SupportsPage.DefaultGridSpacingMm == 10,
            "the grid spacing of a new fixed nail set must be 10 mm (1 cm)");
        Expect(failures, SupportsPage.GridSpacingReason("interior", LayoutStore.MethodGrid,
                SupportsPage.DefaultGridSpacingMm, SupportsPage.DefaultMinDistanceMm) == null,
            "a new fixed nail set with the default grid spacing and minimum distance must be valid on Grid");
    }

    // The grid spacing of the Interior fill: a whole multiple of the minimum distance on Grid, at least the minimum distance on Delaunay.
    // Values are rounded to 1 um. The Outline fill ignores the grid spacing, and a non-positive value is left to the number checks.
    private static void CheckGridSpacingRule(List<string> failures)
    {
        const string interior = "interior";
        const string outline = "outline";
        const string grid = LayoutStore.MethodGrid;
        const string delaunay = LayoutStore.MethodDelaunay;
        Expect(failures, SupportsPage.GridSpacingReason(interior, grid, 10, 10) == null,
            "a Grid spacing of 10 mm with a minimum distance of 10 mm must be accepted");
        Expect(failures, SupportsPage.GridSpacingReason(interior, grid, 20, 10) == null,
            "a Grid spacing of 20 mm with a minimum distance of 10 mm must be accepted");
        Expect(failures, SupportsPage.GridSpacingReason(interior, grid, 10.0004, 10) == null,
            "a Grid spacing that rounds to 10 mm at 1 um must be accepted");
        Expect(failures, SupportsPage.GridSpacingReason(interior, grid, 10.0006, 10) is { } above
            && above.Contains("10 mm", StringComparison.Ordinal),
            "a Grid spacing of 10.0006 mm rounds to 10.001 mm and must be refused, naming the minimum distance of 10 mm");
        Expect(failures, SupportsPage.GridSpacingReason(interior, grid, 15, 10) is { } between
            && between.Contains("10 mm", StringComparison.Ordinal),
            "a Grid spacing of 15 mm with a minimum distance of 10 mm must be refused, naming the minimum distance of 10 mm");
        Expect(failures, SupportsPage.GridSpacingReason(interior, grid, 5, 10) != null,
            "a Grid spacing of 5 mm with a minimum distance of 10 mm must be refused");
        Expect(failures, SupportsPage.GridSpacingReason(interior, delaunay, 5, 10) != null,
            "a Delaunay grid spacing of 5 mm with a minimum distance of 10 mm must be refused");
        Expect(failures, SupportsPage.GridSpacingReason(interior, delaunay, 10, 10) == null,
            "a Delaunay grid spacing of 10 mm with a minimum distance of 10 mm must be accepted");
        Expect(failures, SupportsPage.GridSpacingReason(interior, delaunay, 12.5, 10) == null,
            "a Delaunay grid spacing of 12.5 mm with a minimum distance of 10 mm must be accepted (no multiple)");
        Expect(failures, SupportsPage.GridSpacingReason(outline, grid, 5, 10) == null,
            "the Outline fill must accept any grid spacing on Grid");
        Expect(failures, SupportsPage.GridSpacingReason(outline, delaunay, 5, 10) == null,
            "the Outline fill must accept any grid spacing on Delaunay");
        Expect(failures, SupportsPage.GridSpacingReason(interior, grid, 0, 10) == null,
            "a non-positive grid spacing is left to the number checks, not judged by the rule");
    }

    // The description of a shape is its name and its size in mm, with no offset: the default name of a support and of a fixed nail set.
    // A circle or a square has one size, the other shapes have width x height.
    private static void CheckSetDescription(List<string> failures)
    {
        Expect(failures, new ShapeSpec("Circle", 70, 70, new ShapeDetails()).Description == "Circle 70 mm",
            "the description of a circle must read Circle 70 mm, with no offset");
        Expect(failures, new ShapeSpec("Crescent moon", 80, 80, new ShapeDetails()).Description == "Crescent moon 80 mm",
            "the description of a crescent moon must read Crescent moon 80 mm");
        Expect(failures, new ShapeSpec("Rectangle", 200, 150, new ShapeDetails()).Description == "Rectangle 200 × 150 mm",
            "the description of a rectangle must give its width and its height");
    }

    // The name of a stored support follows its shape while the person has not typed it: the name is then the description of the shape.
    private static void CheckSupportNameFollows(List<string> failures)
    {
        var circle = new ShapeSpec("Circle", 200, 200, new ShapeDetails());
        Expect(failures, SupportsPage.NameFollowsShape("Circle 200 mm", circle),
            "a stored name equal to the description of its shape must follow the shape");
        Expect(failures, !SupportsPage.NameFollowsShape("Garden wheel", circle),
            "a name typed by the person must not follow the shape");
    }

    // Enlarge nails draws a nail at least 5 px across, whatever the zoom: its radius is at least 2.5 px, in mm at the scale of the stage.
    // A nail larger than that keeps its real radius, and without a scale the real radius is kept.
    private static void CheckEnlargedNails(List<string> failures)
    {
        Expect(failures, Math.Abs(JobStage.EnlargedRadiusMm(0.1, 2) - 1.25) < 1e-9,
            "a nail smaller than 5 px must be drawn with a radius of 2.5 px at 2 px per mm");
        Expect(failures, Math.Abs(JobStage.EnlargedRadiusMm(0.1, 0.5) - 5) < 1e-9,
            "the minimum radius must follow the zoom: 5 mm at 0.5 px per mm");
        Expect(failures, JobStage.EnlargedRadiusMm(10, 2) == 5,
            "a nail larger than 5 px must keep its real radius");
        Expect(failures, JobStage.EnlargedRadiusMm(0.1, 0) == 0.05,
            "without a scale the real radius must be kept");
    }

    // The name of a new set follows its shape until a name is typed: a typed name is kept when the shape changes, a stored name is
    // kept too, and a blank name falls back to the description.
    private static void CheckSetNameTyping(List<string> failures)
    {
        const string before = "Circle 70 mm at X 0 Y 0";
        const string after = "Circle 80 mm at X 0 Y 0";
        Expect(failures, SupportsPage.NameAfterShapeChange(before, before, after) == after,
            "the name of a new set must follow the shape while no name is typed");
        Expect(failures, SupportsPage.NameAfterShapeChange("Dog", before, after) == "Dog",
            "a typed name must be kept when the shape changes");
        Expect(failures, SupportsPage.NameAfterShapeChange(before, null, after) == before,
            "a stored name must be kept when the shape changes");
        Expect(failures, SupportsPage.NameOrDescription(string.Empty, after) == after,
            "an empty name must fall back to the description");
        Expect(failures, SupportsPage.NameOrDescription("   ", after) == after,
            "a name of spaces must fall back to the description");
        Expect(failures, SupportsPage.NameOrDescription("Dog", after) == "Dog",
            "a typed name must be the name of the set");
    }

    // The name is typed in the dropdown of the sets: it is editable on a new set and on a stored set, but not with no set shown or on
    // a light project.
    private static void CheckSetNameEditable(List<string> failures)
    {
        Expect(failures, SupportsPage.SetNameEditable(setShown: true, lightProject: false),
            "the dropdown of the sets must be editable on a new set");
        Expect(failures, !SupportsPage.SetNameEditable(setShown: false, lightProject: false),
            "the dropdown of the sets must not be editable with no set shown");
        Expect(failures, !SupportsPage.SetNameEditable(setShown: true, lightProject: true),
            "the dropdown of the sets must not be editable on a light project");
    }

    // The dropdown of the fixed nail sets is enabled with a set to choose: a stored set, or the new set being made. It is off while an
    // operation is pending.
    private static void CheckFixedSetBoxEnabled(List<string> failures)
    {
        Expect(failures, !SupportsPage.FixedSetBoxEnabled(working: false, supportHasSets: false, newSetOpen: false),
            "the dropdown of the fixed nail sets must be disabled with no fixed nail set and no new set");
        Expect(failures, SupportsPage.FixedSetBoxEnabled(working: false, supportHasSets: true, newSetOpen: false),
            "the dropdown of the fixed nail sets must be enabled when the support has a fixed nail set");
        Expect(failures, SupportsPage.FixedSetBoxEnabled(working: false, supportHasSets: false, newSetOpen: true),
            "the dropdown of the fixed nail sets must be enabled while a new fixed nail set is made");
        Expect(failures, !SupportsPage.FixedSetBoxEnabled(working: true, supportHasSets: true, newSetOpen: false),
            "the dropdown of the fixed nail sets must be disabled while an operation is pending");
        Expect(failures, !SupportsPage.FixedSetBoxEnabled(working: true, supportHasSets: false, newSetOpen: true),
            "the dropdown of the fixed nail sets must be disabled while an operation is pending on a new set");
    }

    // A name that another fixed nail set of the project uses is refused with the page's reason. Any other refusal keeps its text.
    private static void CheckNameMessage(List<string> failures)
    {
        Expect(failures, FixedNailsSession.NameMessage("a layout of the project already has this name") == "The name is already used in the project.",
            "a name that another fixed nail set uses must be refused with The name is already used in the project.");
        Expect(failures, FixedNailsSession.NameMessage("the frame is missing") == "the frame is missing",
            "a refusal of a name that is not a duplicate must keep the text of the core");
    }

    // A 200 by 150 mm outline in a 40 px square with a 2 px margin: 36 by 27 px (the proportions kept), centred on both axes.
    private static void CheckFit(List<string> failures)
    {
        var rectangle = new (double X, double Y)[] { (-100, -75), (100, -75), (100, 75), (-100, 75) };
        List<Point> fitted = ShapeThumbnails.FitPoints(rectangle, 40, 2);
        Expect(failures, fitted.Count == 4, "the fit must keep every point of the outline");
        Expect(failures, NearExact(fitted[0].X, 2) && NearExact(fitted[0].Y, 33.5),
               "the fit must place the bottom left corner (y = -75) at (2, 33.5)");
        Expect(failures, NearExact(fitted[2].X, 38) && NearExact(fitted[2].Y, 6.5),
               "the fit must place the top right corner (y = +75) at (38, 6.5)");
        Expect(failures, NearExact(fitted[2].X - fitted[0].X, 36) && NearExact(fitted[0].Y - fitted[2].Y, 27),
               "the fit must draw a 200 by 150 outline as 36 by 27 px");
    }

    private static bool NearExact(double read, double expected) => Math.Abs(read - expected) < 1e-9;

    // The top tip of a star is the point highest on the support picker: the core is y up, so the tip has the greatest y, lies
    // above the centre, and the picker draws it above the centre too (centre - y * scale).
    private static void CheckStarTipAtTop(List<string> failures)
    {
        double[] star = SupportStore.Resolve(new ShapeSpec("Star", 200, 200, new ShapeDetails()), null, out _) ?? Array.Empty<double>();
        int top = 0;
        for (int i = 0; i + 1 < star.Length; i += 2)
        {
            if (star[i + 1] > star[2 * top + 1])
                top = i / 2;
        }
        Expect(failures, star[2 * top + 1] > 0, "the top tip of a star must lie above the centre in the core (y up)");
        var drawn = LayoutDrawing.PolylinePoints(star, 1, 100);
        Expect(failures, drawn[top].Y < 100, "the picker must draw the top tip of a star above the centre");
    }

    // The tip of a heart (the point lowest on the support picker) is drawn below the centre in the core (y up): the tip has the
    // least y. The stage takes y up, as the nails do, so the stage outline is the core outline.
    private static void CheckStageOrientation(List<string> failures)
    {
        double[] heart = SupportStore.Resolve(new ShapeSpec("Heart", 200, 200, new ShapeDetails()), null, out _) ?? Array.Empty<double>();
        int tip = 0;
        for (int i = 0; i + 1 < heart.Length; i += 2)
        {
            if (heart[i + 1] < heart[2 * tip + 1])
                tip = i / 2;
        }
        double lowest = heart[2 * tip + 1];
        Expect(failures, lowest < 0, "the tip of the heart must lie below the centre in the core (y up)");
        SupportOutlineMm stage = SupportsPage.StagePointsOf(heart);
        Expect(failures, Near(stage.Points[tip].Y, lowest), "the Fixed nails stage outline must be the core outline");
        Expect(failures, Near(0 - stage.Points[tip].Y, -lowest), "the Fixed nails stage must draw the heart tip below the centre");
    }

    // The exploded views (ExplodedView) are shown from Assets, next to the executable. The build copies them from ui/assets/exploded-view.
    private static void CheckExplodedViewsShipped(List<string> failures)
    {
        string[] fileNames = { ExplodedView.SupportFile, ExplodedView.ImageFile, ExplodedView.StringsFile, ExplodedView.SpoolFile, ExplodedView.PlainFile };
        foreach (string fileName in fileNames)
        {
            Expect(failures, File.Exists(ExplodedView.FilePath(fileName)),
                "the exploded view is not next to the executable (Assets/" + fileName + ")");
        }
    }

    // The intro images blink when their tab opens (ExplodedView.PlanBlink): the highlighted overlay turns off and on, BlinkCount
    // times, over the plain picture, which is not animated. Nothing blinks when the system animations are off.
    private static void CheckIntroBlink(List<string> failures)
    {
        var highlighted = new Image();
        var plain = new Image();
        Expect(failures, ExplodedView.PlanBlink(highlighted, plain, animationsEnabled: false) == null,
            "the intro image must not blink when the system animations are off");
        Storyboard? blink = ExplodedView.PlanBlink(highlighted, plain, animationsEnabled: true);
        if (blink == null)
        {
            Expect(failures, false, "the intro image must blink when the system animations are on");
            return;
        }
        Expect(failures, blink.Children.Count == 1, "a blink must animate only the highlighted picture");
        if (blink.Children.Count != 1 || blink.Children[0] is not DoubleAnimationUsingKeyFrames highlightedOpacity)
            return;
        CheckBlinkAnimation(failures, highlightedOpacity, new double[] { 1, 0, 1 }, "the highlighted picture");
    }

    // One animation of a blink: the Opacity of a picture, repeated BlinkCount times over BlinkPeriod, with its values at 0, 0.25 s
    // and 0.5 s.
    private static void CheckBlinkAnimation(List<string> failures, DoubleAnimationUsingKeyFrames animation, double[] values, string picture)
    {
        Expect(failures, Storyboard.GetTargetProperty(animation) == "Opacity", "the blink must animate the Opacity of " + picture);
        Expect(failures, animation.RepeatBehavior.Type == RepeatBehaviorType.Count && animation.RepeatBehavior.Count == 3,
            "the blink must repeat 3 times");
        Expect(failures, animation.Duration.TimeSpan == TimeSpan.FromMilliseconds(500), "a blink must last 0.5 s");
        Expect(failures, HasKeyValues(animation, values), "the blink of " + picture + " must take the values " + string.Join(", ", values));
        TimeSpan[] times = animation.KeyFrames.Select(frame => frame.KeyTime.TimeSpan).ToArray();
        Expect(failures, times.SequenceEqual(new[] { TimeSpan.Zero, TimeSpan.FromMilliseconds(250), TimeSpan.FromMilliseconds(500) }),
            "the key frames of a blink must be at 0, 0.25 s and 0.5 s");
    }

    private static bool HasKeyValues(DoubleAnimationUsingKeyFrames animation, double[] expected) =>
        animation.KeyFrames.Select(frame => frame.Value).SequenceEqual(expected);

    // The one support outline (DrawingStyle) is 2 px wide. The drawings of a support take that constant: NailImage and JobStage
    // read it in their code. A check without UI cannot read the stroke of a control, so it checks the constant itself.
    private static void CheckOutlineThickness(List<string> failures)
    {
        Expect(failures, DrawingStyle.SupportThickness == 2, "the support outline must be 2 px thick (DrawingStyle.SupportThickness)");
    }

    // The accent is passed in, so the checks hold whatever the theme accent of the user is. On white the accent reads and is the
    // outline. On pure blue the accent does not read (contrast under 3:1), so the outline is white, the colour that contrasts most.
    private static void CheckOutlineColour(List<string> failures)
    {
        Windows.UI.Color accent = Windows.UI.Color.FromArgb(255, 0x00, 0x78, 0xD4);
        Expect(failures, SameRgb(SupportStore.OutlineColour(Microsoft.UI.Colors.White, accent), accent),
            "the outline of a support on white must be the accent colour");
        Expect(failures, SameRgb(SupportStore.OutlineColour(Windows.UI.Color.FromArgb(255, 0x00, 0x00, 0xFF), accent), Microsoft.UI.Colors.White),
            "the outline of a support on pure blue must be white, as the accent does not read on it");
    }

    private static bool SameRgb(Windows.UI.Color colour, Windows.UI.Color expected) =>
        colour.R == expected.R && colour.G == expected.G && colour.B == expected.B;

    // The Shape and Fixed nails sub-tabs are laid out alike: the stage, then a rail of RailWidth px beside it from a page of
    // 960 px, or under it on a narrower page.
    private static void CheckWorkbench(List<string> failures)
    {
        Expect(failures, SupportsPage.RailWidth == 340, "the rail of the editor must be 340 px wide");
        Expect(failures, SupportsPage.RailBesideStageAt(960), "the rail must stand beside the stage on a page of 960 px");
        Expect(failures, !SupportsPage.RailBesideStageAt(959.5), "the rail must go under the stage on a page narrower than 960 px");
        Expect(failures, SupportsPage.RailBesideStageAt(ShellWindow.DefaultWidth - ShellWindow.NavPaneOpenWidth),
            "the default window must leave a page of 960 px beside the open navigation pane, so that the rail stands beside the stage");
    }

    // The stage of Shape names the width and the height of the support it draws, in mm, with one decimal.
    private static void CheckShapeReadout(List<string> failures)
    {
        Expect(failures, JobStage.SupportSizeText((200, 150)) == "Support 200.0 \u00d7 150.0 mm",
            "the stage must name a 200 by 150 mm support as Support 200.0 \u00d7 150.0 mm");
        Expect(failures, JobStage.SupportSizeText((12.34, 500)) == "Support 12.3 \u00d7 500.0 mm",
            "the stage must round the size of the support to one decimal");
    }

    // A number field of the rail has its frame (the outline of a refused value) outside the field: the margin of the frame takes
    // back the thickness of its border on each side, so the field lines up with the name box and the other fields of the rail.
    private static void CheckFieldFrameAlignment(List<string> failures)
    {
        var frame = new Border { Style = (Style)Application.Current.Resources["RailFieldFrame"] };
        Thickness border = frame.BorderThickness;
        Thickness margin = frame.Margin;
        Expect(failures, border.Left > 0, "the frame of a rail field must have a border");
        Expect(failures, margin.Left == -border.Left && margin.Top == -border.Top && margin.Right == -border.Right
                         && margin.Bottom == -border.Bottom,
            "the frame of a rail field must lie outside the field, so that the field lines up with the fields that have no frame");
    }

    // The corner radius spinner runs from 0 to 50, so that its arrows stop at the bounds of its rule.
    private static void CheckCornerSpinRange(List<string> failures)
    {
        var panel = new ShapeConfigPanel();
        var corner = panel.FindName("CornerBox") as NumberBox;
        Expect(failures, corner != null && corner.Minimum == 0 && corner.Maximum == 50,
            "the corner radius spinner must run from 0 to 50");
    }

    // A refused value typed in a field is input that cannot be saved. A refused value that was loaded is not.
    private static void CheckRefusedInput(List<string> failures)
    {
        var panel = new ShapeConfigPanel();
        panel.SetSpec(new ShapeSpec("Rectangle", 200, 200, new ShapeDetails()));
        Expect(failures, !panel.HasRefusedInput, "a loaded valid shape must not count as refused input");
        if (panel.FindName("WidthBox") is NumberBox width)
            width.Value = 0;
        Expect(failures, panel.HasRefusedInput, "a typed width out of range must count as refused input");
        panel.SetSpec(new ShapeSpec("Rectangle", 0, 200, new ShapeDetails()));
        Expect(failures, panel.Problem != null && !panel.HasRefusedInput,
            "a width out of range that was loaded must not count as refused input");
    }

    // The blocks of Fixed nails open one at a time: opening a block closes the others, and OpenFirst opens the first block alone.
    private static void CheckAccordion(List<string> failures)
    {
        var first = new Expander();
        var second = new Expander();
        var third = new Expander();
        var blocks = new Accordion(first, second, third);
        blocks.OpenFirst();
        Expect(failures, first.IsExpanded && !second.IsExpanded && !third.IsExpanded, "only the first block must be open at first");
        second.IsExpanded = true;
        Expect(failures, !first.IsExpanded && second.IsExpanded && !third.IsExpanded, "opening a block must close the others");
        blocks.OpenFirst();
        Expect(failures, first.IsExpanded && !second.IsExpanded && !third.IsExpanded, "OpenFirst must open the first block alone");
    }

    // The fields of a set stand in two blocks of the Fixed nails rail. Layout holds the shape, the fill, the placement and Combine
    // with outline. Size and position holds the grid spacing, the shape panel (with the diameter and the other shape sizes) and X
    // and Y. The page is built without a window, so the check reads the XAML tree from each block down (XamlChecks.Holds).
    private static void CheckFixedBlocks(List<string> failures)
    {
        var page = new SupportsPage();
        if (page.FindName("FixedLayoutBlock") is not Expander { Content: StackPanel layoutRows }
            || page.FindName("FixedSizeBlock") is not Expander { Content: StackPanel sizeRows })
        {
            failures.Add("supports editor, the Layout and Size and position blocks must be expanders that hold a stack of fields");
            return;
        }
        foreach (string name in new[] { "FixedAreaBox", "FixedFillBox", "FixedPlacementBox", "FixedOutlineBox" })
            Expect(failures, XamlChecks.Holds(layoutRows, page.FindName(name)), name + " must be in the Layout block");
        foreach (string name in new[] { "FixedGridSpacingBox", "FixedAreaShape", "FixedOffsetXBox", "FixedOffsetYBox" })
            Expect(failures, XamlChecks.Holds(sizeRows, page.FindName(name)), name + " must be in the Size and position block");
        Expect(failures, page.FindName("FixedAreaShape") is ShapeConfigPanel shape
                         && FindById(shape, "supports.fixed-area-diameter-number") != null,
            "the Diameter field must be in the shape panel of the Size and position block");
    }

    // The view options of Fixed nails are check boxes under the stage: Show fixed nail area and Show nails, which show or hide the nailing
    // area and the nails, and Enlarge nails, which draws each nail at least 5 px across. All three are checked by default.
    // They are shown on Fixed nails only (ViewOptionsShown), and they are not stored: the set shown has the same draft whatever their state.
    private static void CheckViewOptions(List<string> failures)
    {
        var page = new SupportsPage();
        if (page.FindName("ShowFixedAreaBox") is not CheckBox area || page.FindName("ShowNailsBox") is not CheckBox nails
            || page.FindName("EnlargeNailsBox") is not CheckBox enlarge)
        {
            failures.Add("supports editor, the Show fixed nail area, Show nails and Enlarge nails check boxes must exist");
            return;
        }
        Expect(failures, area.IsChecked == true && nails.IsChecked == true,
            "the Show fixed nail area and Show nails check boxes must be checked by default");
        Expect(failures, enlarge.IsChecked == true,
            "the Enlarge nails check box must be checked by default, so that each nail is drawn at least 5 px across");
        Expect(failures, page.FindName("SupportStage") is JobStage { EnlargeNails: true },
            "the stage must start with Enlarge nails on, as its check box shows");
        Expect(failures, (string?)enlarge.Content == "Enlarge nails"
                         && Microsoft.UI.Xaml.Automation.AutomationProperties.GetName(enlarge) == "Enlarge nails",
            "the Enlarge nails check box must be labelled and named Enlarge nails");
        Expect(failures, (string?)area.Content == "Show fixed nail area"
                         && Microsoft.UI.Xaml.Automation.AutomationProperties.GetName(area) == "Show fixed nail area",
            "the Show fixed nail area check box must be labelled and named Show fixed nail area");
        Expect(failures, (string?)nails.Content == "Show nails"
                         && Microsoft.UI.Xaml.Automation.AutomationProperties.GetName(nails) == "Show nails",
            "the Show nails check box must be labelled and named Show nails");
        Expect(failures, !SupportsPage.ViewOptionsShown(SupportTab.Shape) && SupportsPage.ViewOptionsShown(SupportTab.FixedNails),
            "the view options must be shown on the Fixed nails sub-tab only");
        Expect(failures, page.FindName("ViewOptionsPanel") is StackPanel { Visibility: Visibility.Collapsed },
            "the view options must be hidden while the editor shows the Shape sub-tab");
        var support = new SupportItem(1, "Support", false, new ShapeSpec("Rectangle", 200, 150, new ShapeDetails()), null,
            Array.Empty<ZoneItem>(), string.Empty, "#ffffff", Array.Empty<double>());
        FixedSetDraft shown = page.DraftOf(support);
        area.IsChecked = false;
        nails.IsChecked = false;
        Expect(failures, page.DraftOf(support) == shown,
            "the view options must not change the draft of the fixed nail set, so they are not stored");
    }

    // The element of the visual tree under the root that has the automation id, or null.
    private static DependencyObject? FindById(DependencyObject root, string id)
    {
        for (int i = 0; i < Microsoft.UI.Xaml.Media.VisualTreeHelper.GetChildrenCount(root); i++)
        {
            DependencyObject child = Microsoft.UI.Xaml.Media.VisualTreeHelper.GetChild(root, i);
            if (child is FrameworkElement element && Microsoft.UI.Xaml.Automation.AutomationProperties.GetAutomationId(element) == id)
                return element;
            if (FindById(child, id) is { } found)
                return found;
        }
        return null;
    }

    // A run of the set shown starts only when a set is shown, the set is editable (a set that a String uses is not), and no reason
    // blocks it. The checks of the values are the reasons of the run (FixedProblem), so a refused value starts no run.
    private static void CheckRunStarts(List<string> failures)
    {
        Expect(failures, !SupportsPage.RunStarts(setShown: false, editable: true, problem: null),
            "no run must start with no fixed nail set shown");
        Expect(failures, !SupportsPage.RunStarts(setShown: true, editable: false, problem: null),
            "no run must start for a fixed nail set that a String uses");
        Expect(failures, !SupportsPage.RunStarts(setShown: true, editable: true, problem: "The name is missing."),
            "no run must start while a reason blocks it");
        Expect(failures, SupportsPage.RunStarts(setShown: true, editable: true, problem: null),
            "a run must start for an editable set with valid values");
    }

    // A run that a newer change made stale is dropped, whatever its result. A refused latest run shows its reason and stores nothing,
    // and a successful latest run is stored.
    private static void CheckRunOutcome(List<string> failures)
    {
        Expect(failures, SupportsPage.ActionOf(superseded: true, succeeded: true) == RunOutcomeAction.Drop,
            "a successful run that a newer change made stale must be dropped");
        Expect(failures, SupportsPage.ActionOf(superseded: true, succeeded: false) == RunOutcomeAction.Drop,
            "a refused run that a newer change made stale must be dropped");
        Expect(failures, SupportsPage.ActionOf(superseded: false, succeeded: false) == RunOutcomeAction.Refuse,
            "a refused latest run must show its reason and store nothing");
        Expect(failures, SupportsPage.ActionOf(superseded: false, succeeded: true) == RunOutcomeAction.Store,
            "a successful latest run must be stored");
    }

    // Leaving the page does not end a fixed nail run, so its nails are stored. Removing its set and closing its project do.
    private static void CheckRunEnds(List<string> failures)
    {
        Expect(failures, !SupportsPage.CancelsFixedRun(FixedRunEnd.PageLeft),
            "leaving the Supports page must not cancel a fixed nail run");
        Expect(failures, SupportsPage.CancelsFixedRun(FixedRunEnd.SetRemoved),
            "removing the set of a fixed nail run must cancel the run");
        Expect(failures, SupportsPage.CancelsFixedRun(FixedRunEnd.ProjectClosed),
            "closing the project of a fixed nail run must cancel the run");
    }

    private static bool Near(double value, double expected) => Math.Abs(value - expected) <= 0.01;

    // The stage lets the pointer move and resize the nailing area of an editable set only. A shape with one size keeps its ratio,
    // a shape with a width and a height takes each edge on its own.
    private static void CheckAreaHandles(List<string> failures)
    {
        Expect(failures, SupportsPage.AreaHandlesOf(false, "Rectangle") == NailingAreaHandles.None,
            "the nailing area of a set that is not editable must take no pointer edit");
        Expect(failures, SupportsPage.AreaHandlesOf(true, "Circle") == NailingAreaHandles.KeepRatio,
            "a circular nailing area must keep its ratio when its handles resize it");
        Expect(failures, SupportsPage.AreaHandlesOf(true, "Rectangle") == NailingAreaHandles.Free,
            "a rectangular nailing area must take its width and its height from its handles on their own");
    }

    // A value is committed when its field loses focus or Enter is pressed, not on each keystroke: Enter is the commit key.
    private static void CheckCommitKey(List<string> failures)
    {
        Expect(failures, FieldGate.IsCommitKey(VirtualKey.Enter), "Enter must commit the value of a field");
        Expect(failures, !FieldGate.IsCommitKey(VirtualKey.A) && !FieldGate.IsCommitKey(VirtualKey.Number1),
            "a typed character must not commit the value of a field: only Enter or the loss of focus does");
    }

    // A new support starts on the defaults of its picker tile: 200 by 200 mm with the default details, named after its description.
    private static void CheckNewSupportSpecs(List<string> failures)
    {
        foreach (string shape in new[] { "Circle", "Ellipse", "Rectangle", "Square", "Regular polygon", "Heart", "Drop", "Star", "Clover", "Crescent moon" })
        {
            ShapeSpec spec = SupportsPage.NewSupportSpec(shape);
            Expect(failures, spec == new ShapeSpec(shape, 200, 200, new ShapeDetails()),
                "a new " + shape + " support must start at 200 by 200 mm with the default details");
            Expect(failures, spec.Description == shape + " 200 mm", "a new " + shape + " support must be named " + shape + " 200 mm");
        }
    }

    // The stores of the editor run one after the other: a store starts when the store before it has ended, and each store returns
    // its own result. The check runs on a worker thread, as the async checks of StringsSelfTest do.
    private static void CheckSerialStores(List<string> failures) =>
        Task.Run(() => CheckSerialStoresAsync(failures)).GetAwaiter().GetResult();

    private static async Task CheckSerialStoresAsync(List<string> failures)
    {
        var stores = new SerialWork();
        var release = new TaskCompletionSource<bool>();
        var order = new List<string>();
        Task<bool> first = stores.Run(async () =>
        {
            order.Add("first starts");
            await release.Task;
            order.Add("first ends");
            return false;
        });
        Task<bool> second = stores.Run(() =>
        {
            order.Add("second starts");
            return Task.FromResult(true);
        });
        Expect(failures, order.SequenceEqual(new[] { "first starts" }), "a store must start at once when no store is in progress");
        release.SetResult(true);
        bool[] results = await Task.WhenAll(first, second);
        Expect(failures, order.SequenceEqual(new[] { "first starts", "first ends", "second starts" }),
            "a store must start only when the store before it has ended");
        Expect(failures, !results[0] && results[1], "each store must return its own result");
    }

    // The page listens to the session between its Loaded and Unloaded events only. A page that is not shown is not refreshed by a
    // change of the project, so a page that was shown and left does not keep a refresh alive.
    private static void CheckSessionListenerFollowsLoad(List<string> failures)
    {
        var page = new SupportsPage();
        Expect(failures, !page.IsListeningToSession, "a Supports page that is not loaded must not listen to the session");
        page.SupportsPage_Loaded(page, new RoutedEventArgs());
        Expect(failures, page.IsListeningToSession, "a loaded Supports page must listen to the session");
        page.SupportsPage_Unloaded(page, new RoutedEventArgs());
        Expect(failures, !page.IsListeningToSession, "an unloaded Supports page must stop listening to the session");
    }

    private static void Expect(List<string> failures, bool condition, string what)
    {
        if (!condition)
            failures.Add("supports editor, " + what);
    }
}
