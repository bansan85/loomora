// The checks of the Images page: the sub-tabs of the editor and the tab it opens on, the anchored fill list (the fill checks
// read the core), the options group of a fill, the groups of the anchored nails (on a page built without a window), the range of
// the maximum number of nails, the reset of the customisation, the threshold of the image, the step and the rounding of the gamma, the notice of a fill reset on an image
// type change, and the pure parts of the anchored nails preview (the luminance, the size cap, the frame of the image box and the
// fit of the box on the stage), the nail colour, the outline of the frame of the image, the reason that disables the Import button, the empty stage once the list is
// shown, the hint under the Width (cm) field, the row of the Width (cm) label, its field and the height, the nails shown only on their own frame, and the anchored nail sets of an image (their default names, their owner, the
// duplicate-name message, the note of a set that Strings use, and their controls). The defaults and the layout of the anchored
// nails are checked too: the 10 mm minimum distance, the accent + button, the Fill placeholder, the width block under the stage,
// the state of the set dropdown, the label of the set, the four motif patterns with their parameters, their motif objects and their readback, the minimum of the motif step and of the grid spacing, the order of the anchored groups
// the reason that turns the editor fields off, and the warning button of a row.
// Called by Settings.SelfTest. Each failing check is added to the list as a sentence.
using System;
using System.Collections.Generic;
using System.Linq;
using System.Text.Json.Nodes;
using Loomora.WinUI.Services;
using Loomora.WinUI.Session;

namespace Loomora.WinUI.Prototype.Pages;

internal static class ImagesPageSelfTest
{
    internal static void Run(List<string> failures)
    {
        CheckTabs(failures);
        CheckStartTab(failures);
        CheckAnchoredOrder(failures);
        CheckPhotographFills(failures);
        CheckSolidShapesFills(failures);
        CheckFillOptionsHeader(failures);
        CheckAnchoredGroups(failures);
        CheckEdgeThresholds(failures);
        CheckFillOptionsMapping(failures);
        CheckDensityOptions(failures);
        CheckMaxNails(failures);
        CheckResetEdits(failures);
        CheckFillResetNotice(failures);
        CheckResetNotices(failures);
        CheckSetNames(failures);
        CheckOwnSets(failures);
        CheckSetNameMessage(failures);
        CheckSetUsersNote(failures);
        CheckSetControls(failures);
        CheckThreshold(failures);
        CheckGammaSlider(failures);
        CheckGammaRounding(failures);
        CheckWidth(failures);
        CheckImageJsonWidth(failures);
        CheckAnchoredPreview(failures);
        CheckAnchoredNailsOneFrame(failures);
        CheckNailsOnOwnFrameChanges(failures);
        CheckNailColour(failures);
        CheckImportBlockReason(failures);
        CheckStageImageOnList(failures);
        CheckAnchoredWidthHint(failures);
        CheckAnchoredNailsDefaults(failures);
        CheckFillKeepsRules(failures);
        CheckAnchoredObjectsKept(failures);
        CheckRunCarriesChosenPattern(failures);
        CheckRotationAsTyped(failures);
        CheckAddSetButtonAccent(failures);
        CheckFillPlaceholder(failures);
        CheckWidthUnderStage(failures);
        CheckWidthRow(failures);
        CheckSetBoxEnabled(failures);
        CheckSetLabel(failures);
        CheckStepMinimums(failures);
        CheckMotifPatterns(failures);
        CheckMotifObjects(failures);
        CheckNailsGroupLast(failures);
        CheckEditOffReason(failures);
        CheckWarningRow(failures);
        CheckViewOptions(failures);
        CheckImportedName(failures);
        CheckFrameOutline(failures);
    }

    // The frame of the image and its outline are drawn whenever the image has a frame, whatever the view options of the stage. Without a
    // frame, the frame is hidden.
    private static void CheckFrameOutline(List<string> failures)
    {
        var stage = new ImageStage();
        if (stage.FindName("FrameBorder") is not Microsoft.UI.Xaml.Controls.Border frame)
        {
            failures.Add("images page, the frame of the image on the stage must exist");
            return;
        }
        stage.ShowNails = false;
        stage.EnlargeNails = false;
        stage.SetFrame(100, 50);
        Expect(failures, frame.Visibility == Microsoft.UI.Xaml.Visibility.Visible && frame.BorderBrush != null,
               "with a frame, the frame of the image and its outline must be drawn whatever the view options");
        stage.SetFrame(0, 0);
        Expect(failures, frame.Visibility == Microsoft.UI.Xaml.Visibility.Collapsed,
               "without a frame, the frame of the image must be hidden");
    }

    // The view options under the stage: Show nails and Enlarge nails are check boxes under the stage, above the width block. They are
    // checked by default, and the stage starts with both on. They are hidden until the Anchored nails sub-tab is shown, and they are
    // not stored. The Show image area check box is gone: the frame of the image is always shown.
    private static void CheckViewOptions(List<string> failures)
    {
        var page = new ImagesPage();
        if (page.FindName("ShowNailsBox") is not Microsoft.UI.Xaml.Controls.CheckBox nails
            || page.FindName("EnlargeNailsBox") is not Microsoft.UI.Xaml.Controls.CheckBox enlarge
            || page.FindName("ViewOptionsPanel") is not Microsoft.UI.Xaml.Controls.StackPanel panel
            || page.FindName("PreviewStage") is not ImageStage stage)
        {
            failures.Add("images page, the Show nails and Enlarge nails check boxes, their panel and the stage must exist");
            return;
        }
        Expect(failures, page.FindName("ShowImageAreaBox") is null,
               "the Show image area check box must be gone, since the frame of the image is always shown");
        Expect(failures, nails.IsChecked == true && enlarge.IsChecked == true,
               "the Show nails and Enlarge nails check boxes must be checked by default");
        Expect(failures, stage.ShowNails && stage.EnlargeNails,
               "the stage must start with both view options on, as its check boxes show");
        Expect(failures, panel.Visibility == Microsoft.UI.Xaml.Visibility.Collapsed,
               "the view options must be hidden until the Anchored nails sub-tab is shown");
        Expect(failures, (string?)nails.Content == "Show nails"
                         && Microsoft.UI.Xaml.Automation.AutomationProperties.GetName(nails) == "Show nails"
                         && Microsoft.UI.Xaml.Automation.AutomationProperties.GetAutomationId(nails) == "images.anchored-show-nails-check",
               "the Show nails check box must be labelled and named Show nails, with the id images.anchored-show-nails-check");
        Expect(failures, (string?)enlarge.Content == "Enlarge nails"
                         && Microsoft.UI.Xaml.Automation.AutomationProperties.GetName(enlarge) == "Enlarge nails"
                         && Microsoft.UI.Xaml.Automation.AutomationProperties.GetAutomationId(enlarge) == "images.anchored-enlarge-nails-check",
               "the Enlarge nails check box must be labelled and named Enlarge nails, with the id images.anchored-enlarge-nails-check");
        if (page.FindName("Workbench") is not Microsoft.UI.Xaml.Controls.Grid workbench
            || page.FindName("StageHost") is not Microsoft.UI.Xaml.Controls.Border host
            || page.FindName("WidthPanel") is not Microsoft.UI.Xaml.Controls.StackPanel width
            || ChildOf(workbench, host) is not Microsoft.UI.Xaml.Controls.Panel column)
        {
            failures.Add("images page, the stage, the width block and the column of the stage must exist on the page");
            return;
        }
        List<Microsoft.UI.Xaml.UIElement> children = column.Children.ToList();
        int stageIndex = children.IndexOf(host);
        int viewIndex = children.IndexOf(panel);
        int widthIndex = children.IndexOf(width);
        Expect(failures, stageIndex >= 0 && stageIndex < viewIndex && viewIndex < widthIndex,
               "the view options must sit under the stage and above the width block, in the same left column");
    }

    // A row shows its warning button only while its image has an issue. The button is named after the image, and its id is in the
    // images pattern (tests/ui/automation-ids.md).
    private static void CheckWarningRow(List<string> failures)
    {
        var clean = new ImageItem(3, "Shape", "Solid shapes");
        var flagged = new ImageItem(4, "Shape", "Solid shapes") { Issues = new[] { ImageSetRules.NoSetIssue } };
        Expect(failures, clean.WarningVisibility == Microsoft.UI.Xaml.Visibility.Collapsed,
            "a row with no issue must hide its warning button");
        Expect(failures, flagged.WarningVisibility == Microsoft.UI.Xaml.Visibility.Visible && flagged.WarningText == ImageSetRules.NoSetIssue,
            "a row with an issue must show its warning button, with the issue as its text");
        Expect(failures, flagged.WarningName == "Warning for Shape" && flagged.WarningId == "images.image4-warning-button",
            "the warning button of a row must be named after its image, with the id images.image<N>-warning-button");
    }

    // The stage shows the image of the editor only. Once the list is shown, the stage holds no image: the image of an earlier editor
    // must not show while another image is opened, until its own preview is decoded.
    private static void CheckStageImageOnList(List<string> failures)
    {
        var page = new ImagesPage();
        if (page.FindName("PreviewStage") is not ImageStage stage)
        {
            failures.Add("images page, the stage must exist on the page");
            return;
        }
        stage.SetPicture(new Microsoft.UI.Xaml.Media.Imaging.BitmapImage());
        page.ShowList();
        Expect(failures, !stage.HasPicture,
               "the stage must hold no image once the list is shown, so that an earlier image never shows while another one is opened");
    }

    // The width is indicative until the image is placed on the support: a hint under the Width (cm) field says so. The field keeps
    // its automation name.
    private static void CheckAnchoredWidthHint(List<string> failures)
    {
        const string hint = "Indicative only, for a first estimate of the nail positions. The final size is set when the image is placed on the support.";
        var page = new ImagesPage();
        Expect(failures, page.FindName("WidthHintText") is Microsoft.UI.Xaml.Controls.TextBlock { Text: hint },
               "the Anchored nails tab must show, under the Width (cm) field, the hint that the width is indicative only");
        Expect(failures, page.FindName("WidthCmBox") is Microsoft.UI.Xaml.Controls.NumberBox width
                         && Microsoft.UI.Xaml.Automation.AutomationProperties.GetName(width) == "Width of the image in centimetres",
               "the Width (cm) field must keep its automation name");
    }

    // The Import button is enabled with no project open and no other operation running: the import creates the project, as a save
    // on the Supports tab does. A light project (read-only) and a running operation disable it, and the read-only reason comes first.
    // Without a project the read-only reason is null (ProjectSession.ReadOnlyReason), so the reason is null here.
    private static void CheckImportBlockReason(List<string> failures)
    {
        Expect(failures, ImagesPage.ImportBlockReason(null, false) is null,
               "the Import button must be enabled with no project open and no operation running");
        Expect(failures, ImagesPage.ImportBlockReason(null, true) is not null,
               "the Import button must be disabled while another operation runs");
        Expect(failures, ImagesPage.ImportBlockReason("This project is read-only.", false) == "This project is read-only.",
               "the Import button of a light project must show its read-only reason");
        Expect(failures, ImagesPage.ImportBlockReason("This project is read-only.", true) == "This project is read-only.",
               "the read-only reason of a light project must come before the busy reason");
    }

    // The anchored nails preview. The luminance of a pixel is Rec. 601 over white for its alpha. A transparent pixel reads as white
    // (no solid). The image sent to the placement keeps at most 4096 px a side (nearest sampling). The box of the image is its width
    // in mm and the height of the image as customised. The stage draws the box at the base scale of the support stage.
    private static void CheckAnchoredPreview(List<string> failures)
    {
        Expect(failures, ImagesPage.LumaOf(255, 0, 0, 255) == 76, "a pure red opaque pixel must have the luminance 76");
        Expect(failures, ImagesPage.LumaOf(255, 255, 255, 255) == 255, "a white opaque pixel must have the luminance 255");
        Expect(failures, ImagesPage.LumaOf(0, 0, 0, 255) == 0, "a black opaque pixel must have the luminance 0");
        Expect(failures, ImagesPage.LumaOf(255, 0, 0, 0) == 255, "a transparent pixel must read as white whatever its colour");
        Expect(failures, ImagesPage.LumaOf(255, 0, 0, 128) == 165, "a half transparent red pixel must blend over white to 165");

        Expect(failures, ImagesPage.CapSize(300, 200, 4096) == (300, 200), "an image within the cap must keep its size");
        Expect(failures, ImagesPage.CapSize(5000, 2500, 4096) == (4096, 2048), "a 5000 by 2500 image must be capped to 4096 by 2048");
        Expect(failures, ImagesPage.CapSize(8192, 1, 4096) == (4096, 1), "a side of 1 px must stay 1 px when the other side is capped");
        Expect(failures, ImagesPage.CapSize(4097, 4097, 4096) == (4096, 4096), "a square one pixel over the cap must be capped to it");

        Expect(failures, ImagesPage.PreviewFrameMm(10, 400, 200) == (100, 50),
               "a 10 cm image of 400 by 200 px must frame a box of 100 by 50 mm");
        Expect(failures, ImagesPage.PreviewFrameMm(10, 200, 400) == (100, 200),
               "a 10 cm image of 200 by 400 px must frame a box of 100 by 200 mm");

        Expect(failures, ImageStage.BaseScale(100, 50) == 2.8,
               "a 100 by 50 mm frame must show its longer side at 280 px, so 2.8 px per mm, as the support stage does");
        Expect(failures, ImageStage.BaseScale(50, 100) == 2.8,
               "a 50 by 100 mm frame must give the same base scale, whatever its direction");
        Expect(failures, ImageStage.BaseScale(200, 100) == 1.4,
               "a 200 by 100 mm frame must show its longer side at 280 px, so 1.4 px per mm");
        Expect(failures, ImageStage.BaseScale(0, 0) == 2.8,
               "without a frame the base scale must use the default side of 100 mm");

        var nailStage = new ImageStage();
        Expect(failures, nailStage.DrawnRadiusMm(4, 2) == 2,
               "with Enlarge nails, a nail of 4 mm at 2 px per mm must keep its real radius of 2 mm, as it is over 5 px across");
        Expect(failures, nailStage.DrawnRadiusMm(0.2, 10) == 0.25,
               "with Enlarge nails, a nail of 0.2 mm at 10 px per mm must be drawn 5 px across, a radius of 0.25 mm");
        Expect(failures, nailStage.DrawnRadiusMm(0.2, 1) == 2.5,
               "with Enlarge nails, a nail at 1 px per mm must be drawn 5 px across, a radius of 2.5 mm");
        Expect(failures, nailStage.DrawnRadiusMm(0.2, 4) * 4 == 2.5,
               "with Enlarge nails, a nail at 4 px per mm must still be 5 px across, whatever the zoom");
        nailStage.EnlargeNails = false;
        Expect(failures, nailStage.DrawnRadiusMm(0.2, 10) == 0.1,
               "with Enlarge nails cleared, a nail of 0.2 mm at 10 px per mm must keep its real radius of 0.1 mm");
        Expect(failures, nailStage.DrawnRadiusMm(0.2, 1) == 0.1,
               "with Enlarge nails cleared, a nail under a pixel must keep its real radius, even below a pixel");

        var pixels = new byte[] { 255, 0, 0, 255, 0, 0, 0, 0 };
        PlacementGray pair = ImagesPage.PlacementGrayOf(new RgbaImage(pixels, 2, 1), 4096);
        Expect(failures, pair.Width == 2 && pair.Height == 1 && pair.Luma.SequenceEqual(new byte[] { 76, 255 }),
               "a red pixel and a transparent pixel must give the luminances 76 and 255");

        var row = new byte[] { 0, 0, 0, 255, 0, 0, 0, 255, 255, 255, 255, 255, 255, 255, 255, 255 };
        PlacementGray capped = ImagesPage.PlacementGrayOf(new RgbaImage(row, 4, 1), 2);
        Expect(failures, capped.Width == 2 && capped.Height == 1 && capped.Luma.SequenceEqual(new byte[] { 0, 255 }),
               "an image of 4 by 1 px capped to 2 px must keep the pixels 0 and 2 of its row");
    }

    // The nails shown on the stage belong to the frame they were placed for. A frame of another size shows none of them, so no nail of
    // one size is drawn at another size. A refused state keeps the nails of its own frame, and no state shows nails without a run.
    private static void CheckAnchoredNailsOneFrame(List<string> failures)
    {
        var nail = new Native.LoomoraNail { X = 10, Y = 5, Diameter = 1 };
        var tenCm = new AnchoredPreviewShown(new[] { nail }, (100, 50), "1 of 1 nails created.", Refused: false);
        Expect(failures, ImagesPage.NailsOnFrame(tenCm, (100, 50)).Count == 1,
               "the nails placed for a frame must show on that frame");
        Expect(failures, ImagesPage.NailsOnFrame(tenCm, (200, 100)).Count == 0,
               "the nails placed for a 10 cm frame must not show on a 20 cm frame");
        Expect(failures, ImagesPage.NailsOnFrame(tenCm, (0, 0)).Count == 0,
               "the nails must not show without a frame");
        AnchoredPreviewShown refused = tenCm with { Message = "The minimum distance is too large.", Refused = true };
        Expect(failures, ImagesPage.NailsOnFrame(refused, (100, 50)).Count == 1,
               "a refused state on the same frame must keep the nails of that frame, under its reason");
        Expect(failures, ImagesPage.NailsOnFrame(null, (100, 50)).Count == 0,
               "with no state shown, no nail must show");
    }

    // Through quick successive width changes and a rotation, the nails shown on the stage are drawn only on the frame they were placed
    // for. A frame set by a change without a run has no nails of an earlier frame.
    private static void CheckNailsOnOwnFrameChanges(List<string> failures)
    {
        var nail = new Native.LoomoraNail { X = 10, Y = 5, Diameter = 1 };
        var tenCm = new AnchoredPreviewShown(new[] { nail }, ImagesPage.StageFrameOf(10, (400, 200)), "1 of 1 nails created.", Refused: false);
        Expect(failures, ImagesPage.StageFrameOf(20, (400, 200)) == (200, 100),
               "a 20 cm image of 400 by 200 px must frame a box of 200 by 100 mm");
        Expect(failures, ImagesPage.NailsOnFrame(tenCm, ImagesPage.StageFrameOf(20, (400, 200))).Count == 0,
               "after a change to 20 cm, the nails placed for 10 cm must not show on the 20 cm frame");
        Expect(failures, ImagesPage.NailsOnFrame(tenCm, ImagesPage.StageFrameOf(25, (400, 200))).Count == 0,
               "after a second change to 25 cm before the run ends, the nails placed for 10 cm must not show on the 25 cm frame");
        var twentyFiveCm = new AnchoredPreviewShown(new[] { nail }, ImagesPage.StageFrameOf(25, (400, 200)), "1 of 1 nails created.",
                                                    Refused: false);
        Expect(failures, ImagesPage.NailsOnFrame(twentyFiveCm, ImagesPage.StageFrameOf(25, (400, 200))).Count == 1,
               "the nails placed for 25 cm must show on the 25 cm frame");
        Expect(failures, ImagesPage.NailsOnFrame(twentyFiveCm, ImagesPage.StageFrameOf(20, (400, 200))).Count == 0,
               "the nails placed for 25 cm must not show on the 20 cm frame");

        Expect(failures, ImagesPage.StageFrameOf(10, (200, 400)) == (100, 200),
               "a 10 cm image turned a quarter turn, 200 by 400 px, must frame a box of 100 by 200 mm");
        Expect(failures, ImagesPage.NailsOnFrame(tenCm, ImagesPage.StageFrameOf(10, (200, 400))).Count == 0,
               "after a rotation, the nails placed for the unturned frame must not show on the turned frame");

        Expect(failures, ImagesPage.StageFrameOf(10, null) == (0, 0),
               "with no image on the stage, the frame must be none");
        Expect(failures, ImagesPage.NailsOnFrame(tenCm, ImagesPage.StageFrameOf(10, null)).Count == 0,
               "with no frame, no nail must show");
    }

    // The nails of the Images tab (the anchored preview dots and the fill icons, shared with the Supports page) take the nail colour
    // of the Supports stage: the one constant DrawingStyle.NailColor, which JobStage gives its nails too.
    private static void CheckNailColour(List<string> failures)
    {
        Expect(failures, SameColour(new ImageStage().NailFill, DrawingStyle.NailColor),
               "the anchored preview dots must take the nail colour of the Supports stage");
        var fillIcon = new Microsoft.UI.Xaml.Controls.Canvas();
        PlacementIcons.Fill(fillIcon, 0);
        Expect(failures, SameColour(fillIcon.Children.OfType<Microsoft.UI.Xaml.Shapes.Path>().LastOrDefault()?.Fill, DrawingStyle.NailColor),
               "the nails of an anchored fill icon must take the nail colour of the Supports stage");
        var fixedIcon = new Microsoft.UI.Xaml.Controls.Canvas();
        PlacementIcons.FixedSetFill(fixedIcon, 0);
        Expect(failures, SameColour(fixedIcon.Children.OfType<Microsoft.UI.Xaml.Shapes.Path>().LastOrDefault()?.Fill, DrawingStyle.NailColor),
               "the nails of a fixed nail fill icon must take the nail colour of the Supports stage");
    }

    // True when the brush is a solid brush of the colour `expected`, alpha included.
    private static bool SameColour(Microsoft.UI.Xaml.Media.Brush? brush, Windows.UI.Color expected) =>
        brush is Microsoft.UI.Xaml.Media.SolidColorBrush solid && solid.Color.A == expected.A && solid.Color.R == expected.R
        && solid.Color.G == expected.G && solid.Color.B == expected.B;

    // The width of an image is 10 cm when it holds none. A width is valid when it is a finite number above 0 and at most 1000 cm.
    // The height follows the pixel ratio of the image, and a refused width or an image with no pixel width has no height.
    private static void CheckWidth(List<string> failures)
    {
        Expect(failures, ImagesPage.WidthCmOf(null) == 10, "an image with no width must show 10 cm");
        Expect(failures, ImagesPage.WidthCmOf(12.5) == 12.5, "an image with a width must show that width");
        Expect(failures, ImagesPage.WidthProblem(0.001) is null && ImagesPage.WidthProblem(10) is null && ImagesPage.WidthProblem(1000) is null,
               "a width from 0.001 to 1000 cm must be accepted");
        Expect(failures, ImagesPage.WidthProblem(0) is not null && ImagesPage.WidthProblem(-1) is not null,
               "a width of 0 cm or less must be refused");
        Expect(failures, ImagesPage.WidthProblem(1000.5) is not null, "a width above 1000 cm must be refused");
        Expect(failures, ImagesPage.WidthProblem(double.NaN) is not null && ImagesPage.WidthProblem(double.PositiveInfinity) is not null,
               "a width that is not a finite number must be refused");
        Expect(failures, ImagesPage.HeightCmOf(10, 16, 32) == 20, "a 16 by 32 px image 10 cm wide must be 20 cm high");
        Expect(failures, ImagesPage.HeightCmOf(12, 4000, 3000) == 9, "the height must keep the pixel ratio of the image");
        Expect(failures, ImagesPage.HeightCmOf(10, 0, 32) is null, "an image with no pixel width must show no height");
        Expect(failures, ImagesPage.HeightCmOf(0, 16, 32) is null, "a refused width must show no height");
        // The height is taken from the size of the image as customised: a 16 by 32 px image turned a quarter turn is 32 by 16 px,
        // so it is 5 cm high at 10 cm wide, not 20 cm.
        Expect(failures, ImagesPage.HeightCmOf(10, 32, 16) == 5,
            "an image of 16 by 32 px turned a quarter turn (32 by 16 px) must be 5 cm high at 10 cm wide");
        Expect(failures, ImagesPage.HeightLabel(20) == "Height 20 cm" && ImagesPage.HeightLabel(null) == string.Empty,
               "the height must read Height 20 cm, and nothing when there is none");
    }

    // The image JSON writes the width of the image (width_cm) when it has one and omits it when it has none. A rename, a
    // replacement or a colour change sends the current width, so the core keeps it.
    private static void CheckImageJsonWidth(List<string> failures)
    {
        System.Text.Json.Nodes.JsonObject? withWidth = ParsedObject(ImagesPage.ImageJson("Logo", "bw", 32, 16, 12.5));
        Expect(failures, withWidth?["width_cm"]?.GetValue<double>() == 12.5, "an image JSON must write a width that the image has");
        Expect(failures, withWidth?["width_px"]?.GetValue<int>() == 32, "an image JSON must keep the pixel width next to the width");
        System.Text.Json.Nodes.JsonObject? withoutWidth = ParsedObject(ImagesPage.ImageJson("Logo", "bw", 32, 16, null));
        Expect(failures, withoutWidth != null && !withoutWidth.ContainsKey("width_cm"),
               "an image JSON must omit width_cm when the image has no width");
    }

    private static System.Text.Json.Nodes.JsonObject? ParsedObject(string json) =>
        System.Text.Json.Nodes.JsonNode.Parse(json)?.AsObject();

    // The name of an imported image is trimmed, and a blank file name gives "Image".
    private static void CheckImportedName(List<string> failures)
    {
        Expect(failures, ImagesPage.ImportedName("C:\\a\\  padded  text  .jpg") == "padded  text",
            "an imported name must be trimmed");
        Expect(failures, ImagesPage.ImportedName("C:\\a\\   .png") == "Image", "a blank file name must give the name Image");
    }

    // The sub-tabs of the image editor are Source, Customisation and Anchored nails, in this order.
    private static void CheckTabs(List<string> failures)
    {
        Expect(failures,
               Enum.GetValues<ImagesPage.Tab>().SequenceEqual(new[] { ImagesPage.Tab.Source, ImagesPage.Tab.Customisation, ImagesPage.Tab.Anchored }),
               "the sub-tabs of the image editor must be Source, Customisation and Anchored nails, in this order");
    }

    // The editor of an image opens on Source, a new one as a listed one.
    private static void CheckStartTab(List<string> failures)
    {
        Expect(failures, ImagesPage.StartTab() == ImagesPage.Tab.Source, "the editor of an image must open on Source");
    }

    // The Fill dropdown lists Edge, Density, Motif and Grid following the contours, in this order, whatever the order of the
    // availability list. It has no entry that removes the rules: a set with no fill shows the placeholder instead.
    private static void CheckAnchoredOrder(List<string> failures)
    {
        var fills = new[]
        {
            new FillAvailability("mesh", true, string.Empty, true),
            new FillAvailability("motif", true, string.Empty, true),
            new FillAvailability("density", true, string.Empty, true),
            new FillAvailability("edge", true, string.Empty, true),
        };
        IReadOnlyList<AnchoredChoice> choices = ImagesPage.AnchoredChoices(fills);
        Expect(failures, choices.Count == 4, "the anchored fill list must hold the four fills");
        if (choices.Count != 4)
            return;
        Expect(failures, choices[0].Fill == "edge" && choices[0].Text == "Edge",
               "Edge must come first in the Fill list, named Edge");
        Expect(failures, choices.Select(choice => choice.Fill).SequenceEqual(new[] { "edge", "density", "motif", "mesh" }),
               "the anchored fills must follow the order Edge, Density, Motif, Grid following the contours");
        Expect(failures,
               choices.Select(choice => choice.Text).SequenceEqual(new[] { "Edge", "Density", "Motif", "Grid following the contours" }),
               "the anchored fills must show the names Edge, Density, Motif and Grid following the contours");
        Expect(failures, choices.All(choice => choice.Fill != "none"),
               "the Fill list must have no entry that removes the rules, since a set with no fill shows the placeholder");
    }

    // A photograph allows Edge and Density: the list has no Motif or Grid following the contours entry.
    private static void CheckPhotographFills(List<string> failures)
    {
        IReadOnlyList<AnchoredChoice> choices = ImagesPage.AnchoredChoices(JobsEntry.AnchoredFillsFor("photograph"));
        Expect(failures, choices.Select(choice => choice.Fill).SequenceEqual(new[] { "edge", "density" }),
               "a photograph must list Edge and Density, in this order, and no other fill");
        Expect(failures, Choice(choices, "motif") is null, "a photograph must not list Motif");
        Expect(failures, Choice(choices, "mesh") is null, "a photograph must not list Grid following the contours");
    }

    // Solid shapes allow Edge, Motif and Grid following the contours, not Density: the list has no Density entry.
    private static void CheckSolidShapesFills(List<string> failures)
    {
        IReadOnlyList<AnchoredChoice> choices = ImagesPage.AnchoredChoices(JobsEntry.AnchoredFillsFor("solid_shapes"));
        Expect(failures, choices.Select(choice => choice.Fill).SequenceEqual(
                   new[] { JobsEntry.PlacementEdge, JobsEntry.PlacementMotif, JobsEntry.PlacementMesh }),
               "solid shapes must list Edge, Motif and Grid following the contours, in this order, and no Density");
    }

    // The options of a fill form their own group, named after the fill. Edge, Density, Motif and Grid following the contours have
    // options. No fill chosen shows no options group.
    private static void CheckFillOptionsHeader(List<string> failures)
    {
        Expect(failures, ImagesPage.FillOptionsHeader(null) is null, "no fill chosen must show no options group");
        Expect(failures, ImagesPage.FillOptionsHeader(JobsEntry.PlacementEdge) == "Edge",
               "the options group of Edge must be named Edge");
        Expect(failures, ImagesPage.FillOptionsHeader(JobsEntry.PlacementDensity) == "Density",
               "the options group of Density must be named Density");
        Expect(failures, ImagesPage.FillOptionsHeader(JobsEntry.PlacementMotif) == "Motif",
               "the options group of Motif must be named Motif");
        Expect(failures, ImagesPage.FillOptionsHeader(JobsEntry.PlacementMesh) == "Grid following the contours",
               "the options group of Grid following the contours must be named Grid following the contours");
    }

    // The groups of the anchored nails keep their expanded state on a value change: the Nails group and the options group of the
    // fill stay as the person left them. A fill pick or the opening of an image lays them out: Nails opens, the options group closes.
    private static void CheckAnchoredGroups(List<string> failures)
    {
        var page = new ImagesPage();
        if (page.FindName("NailsSection") is not Microsoft.UI.Xaml.Controls.Expander nails
            || page.FindName("FillOptionsSection") is not Microsoft.UI.Xaml.Controls.Expander options
            || page.FindName("AnchoredFillBox") is not Microsoft.UI.Xaml.Controls.ComboBox fills)
        {
            failures.Add("images page, the Nails group, the fill options group and the Fill list must exist on the page");
            return;
        }
        nails.IsExpanded = false;
        options.IsExpanded = true;
        page.ShowAnchoredValues();
        Expect(failures, !nails.IsExpanded && options.IsExpanded,
               "a value change must keep the expanded state of the Nails group and of the fill options group");
        fills.Items.Add(new Microsoft.UI.Xaml.Controls.ComboBoxItem { Tag = JobsEntry.PlacementEdge });
        fills.SelectedIndex = 0;
        page.ShowAnchoredFields();
        Expect(failures, nails.IsExpanded && !options.IsExpanded,
               "a fill pick must open the Nails group and close the fill options group");
    }

    // The thresholds of Edge are whole numbers from 0 to 255, and the high one is at least the low one (the core checks the same).
    private static void CheckEdgeThresholds(List<string> failures)
    {
        Expect(failures, ImagesPage.EdgeThresholdsProblem(50, 150) is null, "the default Edge thresholds 50 and 150 must be accepted");
        Expect(failures, ImagesPage.EdgeThresholdsProblem(100, 100) is null, "equal Edge thresholds must be accepted");
        Expect(failures, ImagesPage.EdgeThresholdsProblem(0, 255) is null && ImagesPage.EdgeThresholdsProblem(255, 255) is null,
               "the bounds 0 and 255 of the Edge thresholds must be accepted");
        Expect(failures, ImagesPage.EdgeThresholdsProblem(150, 50) is not null,
               "a high threshold below the low threshold must be refused");
        Expect(failures, ImagesPage.EdgeThresholdsProblem(50, 49) is not null,
               "a high threshold one below the low threshold must be refused");
        Expect(failures, ImagesPage.EdgeThresholdsProblem(-1, 150) is not null && ImagesPage.EdgeThresholdsProblem(50, 256) is not null,
               "an Edge threshold out of 0 to 255 must be refused");
        Expect(failures, ImagesPage.EdgeThresholdsProblem(50.5, 150) is not null && ImagesPage.EdgeThresholdsProblem(50, double.NaN) is not null,
               "an Edge threshold that is not a whole number must be refused");
    }

    // The Edge and Density values of a fill come from its controls. The members the controls do not show are kept, and the
    // thresholds are stored as whole numbers.
    private static void CheckFillOptionsMapping(List<string> failures)
    {
        var basis = ComputeNailsParams.Default with
        {
            Placement = JobsEntry.PlacementEdge, BlackWhiteThreshold = 120, Seed = "0123456789abcdef", Count = 300,
        };
        ComputeNailsParams edge = ImagesPage.WithEdge(basis, "sobel", 20, 80);
        Expect(failures, edge.Detector == "sobel" && edge.LowThreshold == 20 && edge.HighThreshold == 80,
               "the Edge controls must set the detector and the thresholds of the fill");
        Expect(failures, edge.BlackWhiteThreshold == 120 && edge.Seed == "0123456789abcdef" && edge.Count == 300,
               "the Edge controls must keep the black and white threshold, the seed and the count of the fill");
        ComputeNailsParams rounded = ImagesPage.WithEdge(basis, "canny", 19.6, 80.4);
        Expect(failures, rounded.LowThreshold == 20 && rounded.HighThreshold == 80,
               "the Edge thresholds must be stored as whole numbers");
    }

    // The percent of Density is a number from 0 to 100, 50 by default. The Density values of a fill come from its controls, and
    // the other members of the fill are kept.
    private static void CheckDensityOptions(List<string> failures)
    {
        Expect(failures, ImagesPage.PercentProblem(0) is null && ImagesPage.PercentProblem(100) is null,
               "the bounds 0 and 100 of the Density percent must be accepted");
        Expect(failures, ImagesPage.PercentProblem(-1) is not null && ImagesPage.PercentProblem(101) is not null,
               "a Density percent below 0 or above 100 must be refused");
        Expect(failures, ImagesPage.PercentProblem(37.5) is null, "a fractional Density percent must be accepted");
        Expect(failures, ImagesPage.PercentProblem(double.NaN) is not null,
               "a Density percent that is not a number must be refused");
        Expect(failures, ComputeNailsParams.Default.DensityPercent == 50, "the Density percent must default to 50");

        var basis = ComputeNailsParams.Default with
        {
            Placement = JobsEntry.PlacementDensity, Seed = "0123456789abcdef", Count = 300,
        };
        ComputeNailsParams density = ImagesPage.WithDensity(basis, "poisson_disk_sampling", 37.5);
        Expect(failures, density.DensityMethod == "poisson_disk_sampling" && density.DensityPercent == 37.5,
               "the Density controls must set the method and the percent of the fill");
        Expect(failures, density.Seed == "0123456789abcdef" && density.Count == 300,
               "the Density controls must keep the seed and the count of the fill");
    }

    // The maximum number of nails is required, a whole number from 5 to 100,000, with 500 by default (spec FR-015). A decimal is
    // refused with its reason, as on Fixed nails of Supports.
    private static void CheckMaxNails(List<string> failures)
    {
        Expect(failures, ImagesPage.MaxNailsHint == "Required, whole number from 5 to 100,000, default 500",
               "the maximum number of nails must read Required, whole number from 5 to 100,000, default 500");
        Expect(failures, ImagesPage.MaxNailsMinimum == 5 && ImagesPage.MaxNailsMaximum == 100000 && ImagesPage.MaxNailsDefault == 500,
               "the maximum number of nails must range from 5 to 100,000 with 500 by default");
        Expect(failures, ImagesPage.MaxNailsRule.Problem(5) == null && ImagesPage.MaxNailsRule.Problem(500) == null
                         && ImagesPage.MaxNailsRule.Problem(100000) == null,
               "a whole maximum number of nails from 5 to 100,000 must be stored");
        Expect(failures,
               ImagesPage.MaxNailsRule.Problem(12.5) is { } reason && reason.Contains("whole number", StringComparison.Ordinal),
               "a decimal maximum number of nails must be refused with its reason");
        Expect(failures, ImagesPage.MaxNailsRule.Problem(4) != null && ImagesPage.MaxNailsRule.Problem(100001) != null,
               "a maximum number of nails outside 5 to 100,000 must be refused");
    }

    // Reset all edits returns the rotation, the mirrors, the tones and the filters to their defaults, and leaves the other
    // values alone. Resetting a reset image changes nothing.
    private static void CheckResetEdits(List<string> failures)
    {
        var geometry = new ImageGeometry(-90, true, false);
        var adjustments = new ImageAdjustments(40, -10, 2.2, 3, 128, true, true, "manual");
        (ImageGeometry reset, ImageAdjustments tones) = ImagesPage.ResetEdits(geometry, adjustments);
        Expect(failures, reset == new ImageGeometry(0, false, false), "reset must turn the image back to 0 degrees with no mirror");
        Expect(failures, tones == new ImageAdjustments(0, 0, 1, 0, null, false, false, "auto"),
               "reset must return the tones and the filters to their defaults");
        (ImageGeometry again, ImageAdjustments kept) = ImagesPage.ResetEdits(reset, tones);
        Expect(failures, again == reset && kept == tones, "a reset of a reset image must change nothing");
    }

    // A type change that resets an anchored set shows "Fill of "<set>" set to <stored fill>. <previous fill> <reason>.". The stored
    // fill is read back from the rules, so the notice names what they hold (spec FR-016).
    private static void CheckFillResetNotice(List<string> failures)
    {
        Expect(failures, ImagesPage.ResetNoticeOf(new[] { new FillReset("Top", "motif", "edge", "needs solid shapes") })
                         == "Fill of \"Top\" set to Edge. Motif needs solid shapes.",
               "a reset of the set Top from Motif must show the notice Fill of \"Top\" set to Edge. Motif needs solid shapes.");
        Expect(failures, ImagesPage.ResetNoticeOf(new[] { new FillReset("Top", "mesh", "density", "needs solid shapes") })
                         == "Fill of \"Top\" set to Density. Grid following the contours needs solid shapes.",
               "the notice must name the fill that the stored rules hold, not a fixed one");
        Expect(failures, ImagesPage.ResetNoticeOf(new[] { new FillReset("Top", "motif", "edge", "needs solid shapes.") })
                         == "Fill of \"Top\" set to Edge. Motif needs solid shapes.",
               "the notice must end with one full stop");
    }

    // A type change that resets sets shows one line per set, in the order of the resets. No reset, no notice.
    private static void CheckResetNotices(List<string> failures)
    {
        Expect(failures, ImagesPage.ResetNoticeOf(Array.Empty<FillReset>()) is null,
               "a type change that resets no set must show no notice");
        var resets = new[]
        {
            new FillReset("Top", "motif", "edge", "needs solid shapes"),
            new FillReset("Side", "density", "edge", "needs solid shapes."),
        };
        Expect(failures, ImagesPage.ResetNoticeOf(resets)
                         == "Fill of \"Top\" set to Edge. Motif needs solid shapes.\nFill of \"Side\" set to Edge. Density needs solid shapes.",
               "a type change that resets two sets must show one line per set, in order");
    }

    // A new anchored set takes "Anchored nails" with the lowest free number of its image: 1 first, then the first number that no set
    // of the image holds. A set with another name takes no number.
    private static void CheckSetNames(List<string> failures)
    {
        Expect(failures, ImagesPage.DefaultSetName(Array.Empty<string>()) == "Anchored nails 1",
               "a new anchored set in an image with no set must be named Anchored nails 1");
        Expect(failures, ImagesPage.DefaultSetName(new[] { "Anchored nails 1" }) == "Anchored nails 2",
               "a new anchored set must take the number after the set Anchored nails 1");
        Expect(failures, ImagesPage.DefaultSetName(new[] { "Anchored nails 2" }) == "Anchored nails 1",
               "a new anchored set must take the lowest free number, here 1");
        Expect(failures, ImagesPage.DefaultSetName(new[] { "Anchored nails 1", "Anchored nails 3" }) == "Anchored nails 2",
               "a new anchored set must fill the gap in the numbers");
        Expect(failures, ImagesPage.DefaultSetName(new[] { "Border" }) == "Anchored nails 1",
               "a set with another name must not take a number of the default name");
    }

    // The sets of an image are its own: the sets of the other images are left out, and the order of the list is kept.
    private static void CheckOwnSets(List<string> failures)
    {
        var sets = new[] { new AnchoredSet(1, "Top", 1), new AnchoredSet(2, "Other", 2), new AnchoredSet(3, "Edge set", 1) };
        Expect(failures, ImagesPage.OwnSets(sets, 1).Select(set => set.Id).SequenceEqual(new uint[] { 1, 3 }),
               "the sets of an image must be the sets of that image only, in their order");
        Expect(failures, ImagesPage.OwnSets(sets, 4).Count == 0, "an image with no set must hold no set");
    }

    // The core refuses a name another set of the same image uses: that refusal shows the page's text. Other refusals pass through.
    private static void CheckSetNameMessage(List<string> failures)
    {
        Expect(failures, ImagesPage.SetNameMessage("name \"Top\" is already used by another set of image 3")
                         == "The name is already used by another set of this image.",
               "a duplicate set name must show the page's text for a name used in this image");
        Expect(failures, ImagesPage.SetNameMessage("the image is missing") == "the image is missing",
               "another refusal must pass through unchanged");
    }

    // The note of a set that Strings use: the set is read only and the note names those Strings. No note when no String uses it.
    private static void CheckSetUsersNote(List<string> failures)
    {
        Expect(failures, ImagesPage.SetUsersNote("Top", Array.Empty<string>()) == string.Empty,
               "a set that no String uses must show no note");
        Expect(failures, ImagesPage.SetUsersNote("Top", new[] { "Portrait" }) == "\"Top\" is read only: the String \"Portrait\" uses it.",
               "a set used by one String must be read only, with the String named");
        Expect(failures, ImagesPage.SetUsersNote("Top", new[] { "Portrait", "Ring" })
                         == "\"Top\" is read only: the Strings \"Portrait\" and \"Ring\" use it.",
               "a set used by two Strings must name both");
    }

    // The sets of the image sit above the Width (cm) field: a dropdown with + and - beside it, and the note under it. Each control
    // keeps its automation name and has its automation id.
    private static void CheckSetControls(List<string> failures)
    {
        var page = new ImagesPage();
        Expect(failures, page.FindName("AnchoredSetBox") is Microsoft.UI.Xaml.Controls.ComboBox set
                         && Microsoft.UI.Xaml.Automation.AutomationProperties.GetAutomationId(set) == "images.anchored-set-combo"
                         && Microsoft.UI.Xaml.Automation.AutomationProperties.GetName(set) == "Anchored nail set",
               "the anchored nail sets must be a dropdown named Anchored nail set, with the automation id images.anchored-set-combo");
        Expect(failures, page.FindName("AnchoredAddSetButton") is Microsoft.UI.Xaml.Controls.Button add
                         && Microsoft.UI.Xaml.Automation.AutomationProperties.GetAutomationId(add) == "images.anchored-add-set-button"
                         && Microsoft.UI.Xaml.Automation.AutomationProperties.GetName(add) == "New anchored nail set",
               "the + of the anchored nail sets must be named New anchored nail set, with the automation id images.anchored-add-set-button");
        Expect(failures, page.FindName("AnchoredRemoveSetButton") is Microsoft.UI.Xaml.Controls.Button remove
                         && Microsoft.UI.Xaml.Automation.AutomationProperties.GetAutomationId(remove) == "images.anchored-remove-set-button"
                         && Microsoft.UI.Xaml.Automation.AutomationProperties.GetName(remove) == "Delete anchored nail set",
               "the - of the anchored nail sets must be named Delete anchored nail set, with the automation id images.anchored-remove-set-button");
        Expect(failures, page.FindName("AnchoredSetNoteText") is Microsoft.UI.Xaml.Controls.TextBlock note
                         && Microsoft.UI.Xaml.Automation.AutomationProperties.GetAutomationId(note) == "images.anchored-set-note-text",
               "the note of a read-only anchored nail set must have the automation id images.anchored-set-note-text");
    }

    // The threshold is off (null) while its check is off, whatever the slider shows. While the check is on, it is the slider
    // value rounded to a whole number (Math.Round rounds a half to the even neighbour: 127.5 gives 128).
    private static void CheckThreshold(List<string> failures)
    {
        Expect(failures, ImagesPage.ThresholdOf(true, 128) == 128, "an enabled threshold at 128 must be 128");
        Expect(failures, ImagesPage.ThresholdOf(true, 127.5) == 128, "an enabled threshold at 127.5 must round to 128");
        Expect(failures, ImagesPage.ThresholdOf(true, 0) == 0, "an enabled threshold at the bottom of the slider must be 0");
        Expect(failures, ImagesPage.ThresholdOf(true, 255) == 255, "an enabled threshold at the top of the slider must be 255");
        Expect(failures, ImagesPage.ThresholdOf(false, 128) == null, "a disabled threshold must be off whatever the slider");
        Expect(failures, ImagesPage.ThresholdOf(false, 0) == null, "a disabled threshold must be off at 0");
        Expect(failures, ImagesPage.ThresholdOf(false, 255) == null, "a disabled threshold must be off at 255");
    }

    // The Gamma slider moves by 0.1 with the keyboard (SmallChange) and snaps to 0.1 steps (StepFrequency).
    private static void CheckGammaSlider(List<string> failures)
    {
        var page = new ImagesPage();
        Expect(failures, page.FindName("GammaSlider") is Microsoft.UI.Xaml.Controls.Slider gamma
                         && XamlChecks.SameSingle(gamma.StepFrequency, 0.1) && XamlChecks.SameSingle(gamma.SmallChange, 0.1),
               "the Gamma slider must move by 0.1 with the keyboard and snap to 0.1 steps");
    }

    // The gamma that the Customisation stores has one decimal: a step of 0.1 can leave a binary rounding error (1.0000000000000002
    // becomes 1), and the rounding is half away from zero.
    private static void CheckGammaRounding(List<string> failures)
    {
        Expect(failures, ImagesPage.GammaOf(0.1 + 0.2) == 0.3, "a gamma of 0.1 + 0.2 must be stored as 0.3");
        Expect(failures, ImagesPage.GammaOf(1.0000000000000002) == 1.0, "a gamma of 1.0000000000000002 must be stored as 1");
        Expect(failures, ImagesPage.GammaOf(1.25) == 1.3, "a gamma of 1.25 must be stored as 1.3, a half rounds away from zero");
        Expect(failures, ImagesPage.GammaOf(0.1) == 0.1 && ImagesPage.GammaOf(3) == 3,
               "the bounds 0.1 and 3 of the gamma must be kept as they are");
    }

    // The default minimum distance between two anchored nails is 10 mm: the constant, the rules of a fill picked on the page, and the
    // Minimum distance box that shows them.
    private static void CheckAnchoredNailsDefaults(List<string> failures)
    {
        var page = new ImagesPage();
        Expect(failures, ImagesPage.DefaultMinDistanceMm == 10 && ImagesPage.DefaultRules("edge").MinDistanceMm == 10
                         && page.FindName("MinDistanceBox") is Microsoft.UI.Xaml.Controls.NumberBox { Value: 10 },
               "the default minimum distance of an anchored set is 10 mm");
    }

    // A fill picked on a set with no rules takes the defaults of the fill. A set that has rules keeps its maximum number of nails,
    // its minimum distance, its diameter and its seed when the fill changes: only the placement changes.
    private static void CheckFillKeepsRules(List<string> failures)
    {
        AnchoredRules first = ImagesPage.RulesForFill(null, "edge");
        Expect(failures, first.Fill.Count == 500 && first.MinDistanceMm == 10 && first.NailDiameterMm == 1 && first.Fill.Seed != null
                         && first.Fill.Placement == "edge",
               "the first fill of a set must take the defaults: 500 nails, 10 mm, 1 mm and a seed");
        var typed = new AnchoredRules(ComputeNailsParams.Default with { Placement = "edge", Count = 40, Seed = "0123456789abcdef" }, 12, 2);
        AnchoredRules later = ImagesPage.RulesForFill(typed, "density");
        Expect(failures, later.Fill.Placement == "density" && later.Fill.Count == 40 && later.MinDistanceMm == 12 && later.NailDiameterMm == 2
                         && later.Fill.Seed == "0123456789abcdef",
               "a fill change must keep the maximum number of nails, the minimum distance, the diameter and the seed");
    }

    // The + of the anchored nail sets takes the accent style, as the + of Import image does.
    private static void CheckAddSetButtonAccent(List<string> failures)
    {
        var page = new ImagesPage();
        Expect(failures, page.FindName("AnchoredAddSetButton") is Microsoft.UI.Xaml.Controls.Button add
                         && add.Style == (Microsoft.UI.Xaml.Style)Microsoft.UI.Xaml.Application.Current.Resources["AccentButtonStyle"],
               "the + of the anchored nail sets is blue (the accent style), as Import image is");
    }

    // A set with no fill shows the placeholder Choose a fill in the Fill list.
    private static void CheckFillPlaceholder(List<string> failures)
    {
        var page = new ImagesPage();
        Expect(failures, page.FindName("AnchoredFillBox") is Microsoft.UI.Xaml.Controls.ComboBox { PlaceholderText: "Choose a fill" },
               "a set with no fill must show the placeholder Choose a fill in the Fill list");
    }

    // The width block sits under the stage in the left column of the Workbench: the stage and the width block share one container,
    // the stage first, and that column is column 0. The rail stays in column 1.
    private static void CheckWidthUnderStage(List<string> failures)
    {
        var page = new ImagesPage();
        if (page.FindName("Workbench") is not Microsoft.UI.Xaml.Controls.Grid workbench
            || page.FindName("StageHost") is not Microsoft.UI.Xaml.Controls.Border stage
            || page.FindName("WidthPanel") is not Microsoft.UI.Xaml.Controls.StackPanel width
            || page.FindName("WidthCmBox") is not Microsoft.UI.Xaml.Controls.NumberBox widthBox)
        {
            failures.Add("images page, the Workbench, the stage, the width block and its Width (cm) field must exist on the page");
            return;
        }
        Microsoft.UI.Xaml.UIElement? column = ChildOf(workbench, stage);
        Expect(failures, column != null && column == ChildOf(workbench, width) && column == ChildOf(workbench, widthBox),
               "the width block and its Width (cm) field must sit in the same left column as the stage");
        Expect(failures, column is Microsoft.UI.Xaml.FrameworkElement left && Microsoft.UI.Xaml.Controls.Grid.GetColumn(left) == 0,
               "the left column of the stage and the width block must be column 0 of the Workbench");
        if (column is not Microsoft.UI.Xaml.Controls.Panel holder)
        {
            failures.Add("images page, the left column of the Workbench must be a panel that holds the stage and the width block");
            return;
        }
        List<Microsoft.UI.Xaml.UIElement> children = holder.Children.ToList();
        Microsoft.UI.Xaml.UIElement? stageChild = ChildOf(holder, stage);
        Microsoft.UI.Xaml.UIElement? widthChild = ChildOf(holder, width);
        int stageIndex = stageChild == null ? -1 : children.IndexOf(stageChild);
        int widthIndex = widthChild == null ? -1 : children.IndexOf(widthChild);
        Expect(failures, stageIndex >= 0 && widthIndex > stageIndex,
               "the width block must sit under the stage, after it in the left column");
    }

    // The label Width (cm), its field and the height share one row. The label is a text beside the field, so the field has no header
    // above it. The field and the height keep their automation names and ids.
    private static void CheckWidthRow(List<string> failures)
    {
        var page = new ImagesPage();
        if (page.FindName("WidthRow") is not Microsoft.UI.Xaml.Controls.StackPanel row
            || page.FindName("WidthLabelText") is not Microsoft.UI.Xaml.Controls.TextBlock label
            || page.FindName("WidthCmBox") is not Microsoft.UI.Xaml.Controls.NumberBox widthBox
            || page.FindName("HeightCmText") is not Microsoft.UI.Xaml.Controls.TextBlock height)
        {
            failures.Add("images page, the width row, its Width (cm) label, its field and the height text must exist on the page");
            return;
        }
        Expect(failures, row.Orientation == Microsoft.UI.Xaml.Controls.Orientation.Horizontal,
               "the Width (cm) label, its field and the height must sit on one row");
        List<Microsoft.UI.Xaml.UIElement> children = row.Children.ToList();
        Expect(failures, label.Text == "Width (cm)" && children.IndexOf(label) == 0
                         && children.IndexOf(widthBox) == 1 && children.IndexOf(height) == 2,
               "the row must hold the Width (cm) label, then its field, then the height, in this order");
        Expect(failures, widthBox.Header == null,
               "the Width (cm) field must have no header above it, since its label sits on its row");
        Expect(failures, Microsoft.UI.Xaml.Automation.AutomationProperties.GetName(widthBox) == "Width of the image in centimetres"
                         && Microsoft.UI.Xaml.Automation.AutomationProperties.GetAutomationId(widthBox) == "images.anchored-width-number"
                         && Microsoft.UI.Xaml.Automation.AutomationProperties.GetName(height) == "Height of the image in centimetres"
                         && Microsoft.UI.Xaml.Automation.AutomationProperties.GetAutomationId(height) == "images.anchored-height-text",
               "the Width (cm) field and the height text must keep their automation names and ids");
    }

    // The anchored set dropdown is enabled only with a set in the image and no reason to keep the editor off.
    private static void CheckSetBoxEnabled(List<string> failures)
    {
        Expect(failures, !ImagesPage.SetBoxEnabled(0, null) && ImagesPage.SetBoxEnabled(1, null)
                         && !ImagesPage.SetBoxEnabled(1, "Another operation is in progress.") && !ImagesPage.SetBoxEnabled(0, "x"),
               "the anchored set dropdown is enabled only with a set and with no reason to be off");
    }

    // With no set yet, the label Anchored nail set stays readable and the dropdown is off. The label is a text block of its own, so
    // a disabled dropdown cannot dim it: the dropdown has no header of its own.
    private static void CheckSetLabel(List<string> failures)
    {
        var page = new ImagesPage();
        Expect(failures, page.FindName("AnchoredSetLabel") is Microsoft.UI.Xaml.Controls.TextBlock { Text: "Anchored nail set" },
               "the label Anchored nail set must be a text block of its own above the dropdown");
        Expect(failures, page.FindName("AnchoredSetBox") is Microsoft.UI.Xaml.Controls.ComboBox { Header: null, IsEnabled: false },
               "the anchored set dropdown must have no header and be off by default, while the image has no set");
    }

    // The motif step and the grid spacing are at least the minimum distance, and at most 100 mm (the core range). The defaults are
    // 10 mm, the default minimum distance, so the default rules hold. A minimum distance change moves no box: a step below it is
    // refused with its reason, and the value stays as it is.
    private static void CheckStepMinimums(List<string> failures)
    {
        Expect(failures, ImagesPage.StepMinimumOf(10) == 10 && ImagesPage.StepMinimumOf(25) == 25,
               "the smallest motif step and grid spacing must be the minimum distance");
        Expect(failures, ImagesPage.StepMinimumOf(0.5) == 1 && ImagesPage.StepMinimumOf(double.NaN) == 1,
               "a minimum distance below 1 mm, or not a number, must leave the smallest step at 1 mm");
        Expect(failures, ImagesPage.StepMinimumOf(150) == 100,
               "a minimum distance above 100 mm must leave the smallest step at the largest, 100 mm");
        Expect(failures, ImagesPage.DefaultMotifStepMm == 10 && ImagesPage.DefaultGridSpacingMm == 10,
               "the default motif step and grid spacing must be 10 mm, as the default minimum distance is");
        Expect(failures, ImagesPage.StepProblem("Motif step (mm)", ImagesPage.DefaultMotifStepMm, ImagesPage.DefaultMinDistanceMm) is null,
               "the default motif step must be accepted with the default minimum distance");
        Expect(failures, ImagesPage.StepProblem("Motif step (mm)", 10, 10) is null && ImagesPage.StepProblem("Motif step (mm)", 100, 10) is null,
               "a motif step equal to the minimum distance, or 100 mm, must be accepted");
        Expect(failures, ImagesPage.StepProblem("Motif step (mm)", 5, 10) is { } shortReason
                         && shortReason.Contains("at least the minimum distance", StringComparison.Ordinal)
                         && shortReason.Contains("10 mm", StringComparison.Ordinal),
               "a motif step below the minimum distance must be refused, with the minimum distance named");
        Expect(failures, ImagesPage.StepProblem("Motif step (mm)", 101, 10) is not null && ImagesPage.StepProblem("Motif step (mm)", 0.5, 0.5) is not null,
               "a motif step outside 1 to 100 mm must be refused");
        Expect(failures, ImagesPage.StepProblem("Grid spacing (mm)", 5, 10) is not null,
               "a grid spacing below the minimum distance must be refused");

        var page = new ImagesPage();
        if (page.FindName("MotifStepBox") is not Microsoft.UI.Xaml.Controls.NumberBox motif
            || page.FindName("GridSpacingBox") is not Microsoft.UI.Xaml.Controls.NumberBox grid
            || page.FindName("MinDistanceBox") is not Microsoft.UI.Xaml.Controls.NumberBox minDistance)
        {
            failures.Add("images page, the motif step, the grid spacing and the minimum distance must exist on the page");
            return;
        }
        Expect(failures, motif.Minimum == 1 && motif.Maximum == 100 && grid.Minimum == 1 && grid.Maximum == 100,
               "the motif step and the grid spacing must range from 1 to 100 mm");
        motif.Value = 10;
        grid.Value = 10;
        minDistance.Value = 25;
        Expect(failures, motif.Value == 10 && motif.Minimum == 1 && grid.Value == 10 && grid.Minimum == 1,
               "a minimum distance above the step must not raise the motif step or the grid spacing");
        Expect(failures, ImagesPage.StepProblem("Motif step (mm)", motif.Value, minDistance.Value) is not null
                         && ImagesPage.StepProblem("Grid spacing (mm)", grid.Value, minDistance.Value) is not null,
               "a motif step or a grid spacing of 10 mm must be refused under a minimum distance of 25 mm");
        page.ShowAnchoredValues();
        Expect(failures, motif.Value == 10 && motif.Minimum == 1,
               "the motif step shown must be its stored value (10 mm by default), and the range must stay 1 to 100 mm");
    }

    // The Motif pattern group lists Hatching, Triangulation, Polygonal patterns and Eulerian path, in this order. Each pattern shows
    // its own parameters: hatching the angle and the step, triangulation and Eulerian path the step (their spacing), polygonal patterns
    // the shape and the cell size. Eulerian path starts from the minimum distance, and each size is at least the minimum distance.
    private static void CheckMotifPatterns(List<string> failures)
    {
        var page = new ImagesPage();
        if (page.FindName("MotifRadio") is not Microsoft.UI.Xaml.Controls.RadioButtons radios
            || page.FindName("MotifAngleBox") is not Microsoft.UI.Xaml.Controls.NumberBox angle
            || page.FindName("MotifStepBox") is not Microsoft.UI.Xaml.Controls.NumberBox step
            || page.FindName("PolygonShapeBox") is not Microsoft.UI.Xaml.Controls.ComboBox shape
            || page.FindName("CellSizeBox") is not Microsoft.UI.Xaml.Controls.NumberBox cell
            || page.FindName("MinDistanceBox") is not Microsoft.UI.Xaml.Controls.NumberBox minDistance)
        {
            failures.Add("images page, the motif pattern, angle, step, shape, cell size and minimum distance must exist on the page");
            return;
        }
        string[] patterns = radios.Items.OfType<Microsoft.UI.Xaml.Controls.RadioButton>()
            .Select(radio => radio.Tag as string ?? string.Empty).ToArray();
        Expect(failures, patterns.SequenceEqual(new[] { "hatching", "triangulation", "polygonal_patterns", "eulerian_path" }),
               "the motif pattern group must list Hatching, Triangulation, Polygonal patterns and Eulerian path, in this order");
        string[] shapes = shape.Items.OfType<Microsoft.UI.Xaml.Controls.ComboBoxItem>()
            .Select(item => item.Tag as string ?? string.Empty).ToArray();
        Expect(failures, shapes.SequenceEqual(new[] { "squares", "diamonds", "honeycomb" }),
               "the polygon shape must list Squares, Diamonds and Honeycomb, in this order");
        Expect(failures, angle.Minimum == 0 && angle.Maximum == 180 && angle.Value == 45,
               "the hatching angle must range from 0 to 180 degrees, and default to 45");
        Expect(failures, ImagesPage.AngleProblem(45) is null && ImagesPage.AngleProblem(180) is null
                         && ImagesPage.AngleProblem(181) is not null && ImagesPage.AngleProblem(-1) is not null,
               "a hatching angle from 0 to 180 degrees must be accepted, and any other angle refused");

        // Each pattern shows its own parameters only.
        var shown = new (string Pattern, bool Angle, bool Step, bool Shape, bool Cell)[]
        {
            ("hatching", true, true, false, false),
            ("triangulation", false, true, false, false),
            ("polygonal_patterns", false, false, true, true),
            ("eulerian_path", false, true, false, false),
        };
        foreach ((string pattern, bool hasAngle, bool hasStep, bool hasShape, bool hasCell) in shown)
        {
            radios.SelectedIndex = Array.IndexOf(patterns, pattern);
            page.ShowMotifFields();
            Expect(failures, Shown(angle) == hasAngle && Shown(step) == hasStep && Shown(shape) == hasShape && Shown(cell) == hasCell,
                   "the motif " + pattern + " must show its own parameters only");
        }

        // Eulerian path starts from the minimum distance, and each size of the motif is at least the minimum distance.
        Expect(failures, ImagesPage.DefaultEulerianSpacingMm(25) == 25 && ImagesPage.DefaultEulerianSpacingMm(0.5) == 1,
               "the default spacing of Eulerian path must be the minimum distance, and at least 1 mm");
        minDistance.Value = 25;
        Expect(failures, step.Minimum == 1 && cell.Minimum == 1,
               "the step, the spacing and the cell size of a motif keep the range of 1 to 100 mm: a minimum distance does not move them");
        Expect(failures, ImagesPage.StepProblem("Motif step (mm)", 20, 25) is not null
                         && ImagesPage.StepProblem("Motif step (mm)", ImagesPage.DefaultEulerianSpacingMm(25), 25) is null,
               "a spacing of Eulerian path below the minimum distance must be refused, and the minimum distance accepted");
    }

    // The motif object of each pattern holds the pattern and the object named after it, with the member names the core parser reads
    // (core/src/placement/motif.cpp), and no other member.
    // Every option of an anchored set is written, and a value typed for one pattern or placement is kept when another is chosen. The
    // motif keeps the object of each pattern, the set keeps the edge, density and mesh objects, and the set reads back its rules.
    private static void CheckAnchoredObjectsKept(List<string> failures)
    {
        JsonObject hatching = JobsEntry.MotifObject(new MotifParams("hatching", 30, 12, JobsEntry.SquaresShape, 10));
        JsonObject motif = JobsEntry.MotifObject(new MotifParams("triangulation", 45, 7, JobsEntry.SquaresShape, 10), hatching);
        Expect(failures, motif["pattern"]?.GetValue<string>() == "triangulation" && motif["hatching"]?["step_mm"]?.GetValue<double>() == 12
                         && motif["triangulation"]?["spacing_mm"]?.GetValue<double>() == 7,
               "a motif written over a stored motif must keep the hatching object and write the chosen triangulation object");
        Expect(failures, ImagesPage.MotifStepShown(new JsonObject { ["pattern"] = "eulerian_path" }, 25) == 25
                         && ImagesPage.MotifStepShown(JobsEntry.MotifObject(new MotifParams("eulerian_path", 45, 9, JobsEntry.SquaresShape, 10)), 25) == 9,
               "an Eulerian path with no stored spacing must show the minimum distance, and a stored spacing must be shown");
        var rules = new AnchoredRules(ComputeNailsParams.Default with
        {
            Placement = "triangulation", Count = 40, Seed = "0123456789abcdef", Motif = motif,
        }, 10, 1);
        JsonObject stored = JobsEntry.AnchoredSetObject(new AnchoredSet(3, "Set", 2), rules);
        Expect(failures, stored["edge"] is JsonObject && stored["density"] is JsonObject && stored["mesh"] is JsonObject,
               "a set must write its edge, density and mesh objects, not only the chosen placement");
        AnchoredRules? read = JobsEntry.ReadAnchoredRules(stored);
        Expect(failures, read is { } back && back.Fill.Count == 40 && back.Fill.Motif?["hatching"]?["step_mm"]?.GetValue<double>() == 12,
               "a set read back must keep its count and the hatching object of its motif");
    }

    // The rotation is kept in [-180, 180] as typed: -90, 180 and -180 stay. A left turn from 0 is -90, and a turn outside the range
    // wraps into it.
    private static void CheckRotationAsTyped(List<string> failures)
    {
        Expect(failures, ImagesPage.NormalizedDegrees(-90) == -90 && ImagesPage.NormalizedDegrees(180) == 180
                         && ImagesPage.NormalizedDegrees(-180) == -180,
               "a rotation in [-180, 180] must be kept as typed: -90, 180 and -180 stay");
        double fromZero = 0;
        Expect(failures, ImagesPage.NormalizedDegrees(fromZero - 90) == -90, "a left turn from 0 must give -90");
        Expect(failures, ImagesPage.NormalizedDegrees(270) == -90 && ImagesPage.NormalizedDegrees(-270) == 90
                         && ImagesPage.NormalizedDegrees(190) == -170,
               "a turn outside [-180, 180] must wrap into the range");
    }

    // A run takes the object of the chosen pattern only: the request of a motif fill holds that object, and none of the other patterns.
    private static void CheckRunCarriesChosenPattern(List<string> failures)
    {
        JsonObject stored = JobsEntry.MotifObject(new MotifParams("triangulation", 45, 7, JobsEntry.SquaresShape, 10),
                                                  JobsEntry.MotifObject(new MotifParams("hatching", 30, 12, JobsEntry.SquaresShape, 10)));
        var fill = ComputeNailsParams.Default with
        {
            Placement = JobsEntry.PlacementMotif, Count = 40, Seed = "0123456789abcdef", Motif = stored,
        };
        JsonObject? request = JobsEntry.FillObject(fill)["motif"] as JsonObject;
        Expect(failures, request?["pattern"]?.GetValue<string>() == "triangulation" && request["triangulation"]?["spacing_mm"]?.GetValue<double>() == 7,
               "the run of a motif must name the chosen pattern and hold its object");
        Expect(failures, request != null && !request.ContainsKey("hatching"),
               "the run of a motif must hold the object of the chosen pattern only, not the objects of the other patterns");
    }

    private static void CheckMotifObjects(List<string> failures)
    {
        Expect(failures, JobsEntry.MotifObject(new MotifParams("hatching", 45, 10, JobsEntry.SquaresShape, 10)).ToJsonString()
                         == "{\"pattern\":\"hatching\",\"hatching\":{\"angle_deg\":45,\"step_mm\":10}}",
               "the hatching motif must hold the angle_deg and step_mm members of its object");
        Expect(failures, JobsEntry.MotifObject(new MotifParams("triangulation", 45, 10, JobsEntry.SquaresShape, 10)).ToJsonString()
                         == "{\"pattern\":\"triangulation\",\"triangulation\":{\"spacing_mm\":10}}",
               "the triangulation motif must hold the spacing_mm member of its object");
        Expect(failures, JobsEntry.MotifObject(new MotifParams("polygonal_patterns", 45, 10, "diamonds", 12)).ToJsonString()
                         == "{\"pattern\":\"polygonal_patterns\",\"polygonal_patterns\":{\"shape\":\"diamonds\",\"cell_size_mm\":12}}",
               "the polygonal motif must hold the shape and cell_size_mm members of its object");
        Expect(failures, JobsEntry.MotifObject(new MotifParams("eulerian_path", 45, 25, JobsEntry.SquaresShape, 10)).ToJsonString()
                         == "{\"pattern\":\"eulerian_path\",\"eulerian_path\":{\"spacing_mm\":25}}",
               "the Eulerian path motif must hold the spacing_mm member of its object");
        Expect(failures, Throws(() => JobsEntry.MotifObject(new MotifParams("spiral", 45, 10, JobsEntry.SquaresShape, 10))),
               "a motif pattern the page does not offer must be refused");
    }

    // Whether a motif control is shown.
    private static bool Shown(Microsoft.UI.Xaml.UIElement element) => element.Visibility == Microsoft.UI.Xaml.Visibility.Visible;

    // Whether `action` throws an ArgumentOutOfRangeException.
    private static bool Throws(Action action)
    {
        try
        {
            action();
        }
        catch (ArgumentOutOfRangeException)
        {
            return true;
        }
        return false;
    }

    // The Nails group is the last group of the anchored fields, for every fill, and the options group of the fill sits above it.
    // The order is the XAML order of AnchoredFields: the layout of a fill never moves the groups.
    private static void CheckNailsGroupLast(List<string> failures)
    {
        var page = new ImagesPage();
        if (page.FindName("AnchoredFields") is not Microsoft.UI.Xaml.Controls.StackPanel fields
            || page.FindName("NailsSection") is not Microsoft.UI.Xaml.Controls.Expander nails
            || page.FindName("FillOptionsSection") is not Microsoft.UI.Xaml.Controls.Expander options)
        {
            failures.Add("images page, the anchored fields, the Nails group and the fill options group must exist on the page");
            return;
        }
        List<Microsoft.UI.Xaml.UIElement> children = fields.Children.ToList();
        int nailsAt = children.IndexOf(nails);
        Expect(failures, nailsAt >= 0 && nailsAt == children.Count - 1,
               "the Nails group must be the last group of the anchored fields, after the options group of the fill");
        Expect(failures, children.IndexOf(options) >= 0 && children.IndexOf(options) < nailsAt,
               "the options group of the fill must sit above the Nails group");
    }

    // The reason that turns the editor fields off is a read-only project, an operation of the page or no project. A placement preview
    // marks the session busy, but it does not turn the fields off.
    private static void CheckEditOffReason(List<string> failures)
    {
        Expect(failures, ImagesPage.EditOffReason(true, null, false) is null
                         && ImagesPage.EditOffReason(true, "This project is read-only.", false) == "This project is read-only."
                         && ImagesPage.EditOffReason(true, null, true) == "Another operation is in progress."
                         && ImagesPage.EditOffReason(false, null, false) is not null,
               "a placement preview marks the session busy, but it must not turn the fields off: "
               + "only a read-only project, an operation of the page or no project does");
    }

    private static AnchoredChoice? Choice(IReadOnlyList<AnchoredChoice> choices, string fill) =>
        choices.FirstOrDefault(choice => choice.Fill == fill);

    // The child of `parent` that is `element` or holds it, or null when `element` is not under `parent`.
    private static Microsoft.UI.Xaml.UIElement? ChildOf(Microsoft.UI.Xaml.Controls.Panel parent, object element) =>
        parent.Children.FirstOrDefault(child => XamlChecks.Holds(child, element));

    private static void Expect(List<string> failures, bool condition, string what)
    {
        if (!condition)
            failures.Add("images page, " + what);
    }
}
