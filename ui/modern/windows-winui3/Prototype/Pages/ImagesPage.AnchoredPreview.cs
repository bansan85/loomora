// The preview of the anchored nails on the stage (Anchored nails sub-tab, spec 014). The placement run computes the nails of the
// image as customised, on the box of its width in cm and of the height that follows its pixel ratio, and the stage draws them as
// dots of their diameter. Nothing is stored: the run reads the editor and writes nothing. The preview is asked again on each
// change, with no debounce. A newer request cancels the run in progress, and the runs go on the store queue (_stores), so a run
// never overlaps a store of the page. A run that cannot start, or that is refused, shows its reason on the stage, under the last
// nails shown.
// The pure functions (LumaOf, CapSize, PlacementGrayOf, PreviewFrameMm, StageFit) hold no rule of placement: they prepare the image
// the run receives and place its box on the stage. The run and the drawing are not pure.
using System;
using System.Collections.Generic;
using System.Text.Json.Nodes;
using System.Threading;
using System.Threading.Tasks;
using Loomora.WinUI.Services;
using Loomora.WinUI.Session;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Media;
using Windows.Foundation;

namespace Loomora.WinUI.Prototype.Pages;

// What the stage shows of the anchored nails: the box of the image in mm, the nails of the last run that placed them, and the line
// under the stage. Refused tells that the line is a reason (not the report of a run).
internal sealed record AnchoredPreviewShown(double WidthMm, double HeightMm, IReadOnlyList<Native.LoomoraNail> Nails, string Message,
                                            bool Refused);

public sealed partial class ImagesPage
{
    // The longest side of the image the run receives, in px: the core takes 4096 px a side at most.
    internal const int PlacementMaxSide = 4096;

    // The name the computed nails of a preview carry. The run needs one, and nothing is stored under it.
    private const string PreviewName = "Anchored nails preview";

    // The smallest radius of a dot on the stage, in px: a nail thinner than a pixel stays visible.
    private const double MinDotRadiusPx = 0.5;

    // The last shown preview (null while none is shown), the cancellation source of the run in progress, and whether a run is
    // waiting on the store queue (one waits at most: it reads the newest settings when it starts).
    private AnchoredPreviewShown? _anchoredShown;
    private CancellationTokenSource? _anchoredCancel;
    private bool _anchoredQueued;

    // ---- pure functions ----

    // The 8-bit luminance of an RGBA pixel: Rec. 601 weights, rounded, then blended over white by its alpha. A transparent pixel
    // reads as white, so it is not solid for the placement.
    internal static byte LumaOf(byte red, byte green, byte blue, byte alpha)
    {
        int luma = (299 * red + 587 * green + 114 * blue + 500) / 1000;
        return (byte)((luma * alpha + 255 * (255 - alpha) + 127) / 255);
    }

    // The size of an image whose longer side is capped to `maxSide` px, the other side scaled with it (at least 1 px). An image within
    // the cap keeps its size.
    internal static (int Width, int Height) CapSize(int width, int height, int maxSide)
    {
        int longest = Math.Max(width, height);
        if (longest <= maxSide)
            return (width, height);
        double scale = maxSide / (double)longest;
        return (Math.Max(1, (int)Math.Round(width * scale)), Math.Max(1, (int)Math.Round(height * scale)));
    }

    // The image of a run: the luminance of `image`, capped to `maxSide` px a side by nearest sampling. Row 0 is at the top.
    internal static PlacementGray PlacementGrayOf(RgbaImage image, int maxSide)
    {
        (int width, int height) = CapSize(image.Width, image.Height, maxSide);
        var luma = new byte[width * height];
        for (int y = 0; y < height; y++)
        {
            int sourceRow = (int)((long)y * image.Height / height);
            for (int x = 0; x < width; x++)
            {
                int sourceColumn = (int)((long)x * image.Width / width);
                int i = (sourceRow * image.Width + sourceColumn) * 4;
                luma[y * width + x] = LumaOf(image.Pixels[i], image.Pixels[i + 1], image.Pixels[i + 2], image.Pixels[i + 3]);
            }
        }
        return new PlacementGray(luma, width, height);
    }

    // The box of an image in mm: its width is `widthCm`, and its height is the width times the height over the width of the image
    // in px (its pixel ratio). The box is the frame of the run, so the image is not stretched.
    internal static (double WidthMm, double HeightMm) PreviewFrameMm(double widthCm, int widthPx, int heightPx)
    {
        double widthMm = widthCm * 10;
        return (widthMm, widthMm * heightPx / widthPx);
    }

    // The fit of a box of `boxWidthMm` by `boxHeightMm` in an area of `areaWidth` by `areaHeight` px, as Stretch.Uniform fits an
    // image: the scale in px per mm, and the left and the top of the box in px, centred in the area.
    internal static (double Scale, double Left, double Top) StageFit(double boxWidthMm, double boxHeightMm, double areaWidth,
                                                                      double areaHeight)
    {
        double scale = Math.Min(areaWidth / boxWidthMm, areaHeight / boxHeightMm);
        return (scale, (areaWidth - boxWidthMm * scale) / 2, (areaHeight - boxHeightMm * scale) / 2);
    }

    // ---- the run ----

    // Asks for the preview again. The run in progress is cancelled. The newest settings are read when the next run starts.
    private void RefreshAnchoredPreview()
    {
        _anchoredCancel?.Cancel();
        if (_anchoredQueued)
            return;
        _anchoredQueued = true;
        _ = _stores.Run(async () =>
        {
            _anchoredQueued = false;
            await ShowAnchoredPreviewAsync();
            return true;
        });
    }

    // Computes the anchored nails of the image as customised and shows them, or the reason they cannot be computed. A run that a newer
    // request cancelled shows nothing.
    private async Task ShowAnchoredPreviewAsync()
    {
        if (_edited is not { } edited || _tab != Tab.Anchored || CurrentFill() is not { } fill || fill == NoAnchoredFill
            || _rules is not { } basis)
        {
            _anchoredShown = null;
            DrawAnchoredPreview();
            return;
        }
        string? problem = AnchoredProblem() ?? WidthProblem(WidthCmBox.Value);
        if (problem != null)
        {
            ShowAnchoredLine(problem, refused: true);
            return;
        }

        // The controls and the stored edits are read here, on the UI thread, and the run uses these values.
        AnchoredRules rules = ReadRules(basis);
        double widthCm = WidthCmBox.Value;
        ImageGeometry geometry = _geometry;
        ImageAdjustments adjustments = _adjustments;
        uint id = edited.Facts.Id;
        var cancel = new CancellationTokenSource();
        _anchoredCancel = cancel;
        try
        {
            PreviewSource source = await PreviewSourceAsync(id);
            RgbaImage shown = await CustomisedAsync(source, geometry, adjustments);
            PlacementGray gray = PlacementGrayOf(shown, PlacementMaxSide);
            (double widthMm, double heightMm) = PreviewFrameMm(widthCm, gray.Width, gray.Height);
            SessionResult ensured = await Session.EnsureEditorAsync();
            if (cancel.IsCancellationRequested || !IsEditing(edited))
                return;
            if (!ensured.Succeeded)
            {
                ShowAnchoredLine(ensured.Reason, refused: true);
                return;
            }
            PlacementRequest request = PreviewRequest(rules, id, JobsEntry.ImageType(Session, id), gray, widthMm, heightMm);
            PlacementAnswer check = PlacementBackend.Validate(Session.EditorHandle, request);
            if (!check.Passed)
            {
                ShowAnchoredLine(check.Message, refused: true);
                return;
            }
            PlacementRunOutcome outcome = await Session.RunPlacementAsync(request, null, cancel.Token);
            if (cancel.IsCancellationRequested || !IsEditing(edited))
            {
                outcome.Nails?.Dispose();
                return;
            }
            if (!outcome.Succeeded)
            {
                ShowAnchoredLine(FixedNailsSession.RunRefusal(outcome), refused: true);
                return;
            }
            using NailSet nails = outcome.Nails!;
            _anchoredShown = new AnchoredPreviewShown(widthMm, heightMm, FixedNailsSession.CopyOf(nails),
                                                      outcome.Report!.Text(PreviewName), Refused: false);
            DrawAnchoredPreview();
        }
        catch (ImageException ex)
        {
            ShowAnchoredLine(ex.Message, refused: true);
        }
    }

    // The request of a preview: the fill of the rules, with the image as its gray and the box of the image. The layout is the rules'
    // own: the minimum distance, the nail diameter and the maximum number of nails, with no offset (the box starts at its origin).
    // The box is a frame, not a support: support_edge_rule is false, so the minimum distance applies between nails only.
    private static PlacementRequest PreviewRequest(AnchoredRules rules, uint image, string? type, PlacementGray gray, double widthMm,
                                                   double heightMm)
    {
        ComputeNailsParams parameters = rules.Fill with { Image = image, Frame = 0, Layout = 0 };
        var layout = new LayoutParams(rules.MinDistanceMm, rules.NailDiameterMm, Stored: true, MaxNails: parameters.Count);
        var request = (JsonObject)JsonNode.Parse(JobsEntry.PlacementJson(parameters, layout, hasImage: true, layoutOffset: (0.0, 0.0),
                                                                          imageType: type))!;
        request["support_edge_rule"] = false;
        string json = request.ToJsonString();
        double halfWidth = widthMm / 2;
        double halfHeight = heightMm / 2;
        double[] outline = { -halfWidth, -halfHeight, halfWidth, -halfHeight, halfWidth, halfHeight, -halfWidth, halfHeight };
        return new PlacementRequest(json, widthMm, heightMm, outline, Array.Empty<double[]>(), gray);
    }

    // Shows a reason under the nails last shown. Without nails yet, the stage shows the reason alone.
    private void ShowAnchoredLine(string message, bool refused)
    {
        _anchoredShown = _anchoredShown is { } last
            ? last with { Message = message, Refused = refused }
            : new AnchoredPreviewShown(0, 0, Array.Empty<Native.LoomoraNail>(), message, refused);
        DrawAnchoredPreview();
    }

    // ---- the stage ----

    // Draws the nails shown: one dot per nail, its diameter scaled to the box of the image on the stage, and the line under the stage.
    // The overlay is shown on the Anchored nails sub-tab only.
    private void DrawAnchoredPreview()
    {
        bool onTab = _tab == Tab.Anchored;
        AnchoredPreviewCanvas.Visibility = VisibleIf(onTab);
        AnchoredPreviewCanvas.Children.Clear();
        string message = onTab ? (_anchoredShown?.Message ?? string.Empty) : string.Empty;
        SetTextOrCollapse(AnchoredPreviewText, message);
        AnchoredPreviewText.Foreground = (Brush)Application.Current.Resources[
            _anchoredShown is { Refused: true } ? "SystemFillColorCriticalBrush" : "TextFillColorPrimaryBrush"];
        if (!onTab || _anchoredShown is not { } shown || shown.WidthMm <= 0 || shown.HeightMm <= 0)
            return;
        double areaWidth = AnchoredPreviewCanvas.ActualWidth;
        double areaHeight = AnchoredPreviewCanvas.ActualHeight;
        if (areaWidth <= 0 || areaHeight <= 0)
            return;
        (double scale, double left, double top) = StageFit(shown.WidthMm, shown.HeightMm, areaWidth, areaHeight);
        var dots = new GeometryGroup();
        foreach (Native.LoomoraNail nail in shown.Nails)
        {
            double radius = Math.Max(nail.Diameter * scale / 2, MinDotRadiusPx);
            dots.Children.Add(new EllipseGeometry
            {
                Center = new Point(left + (nail.X + shown.WidthMm / 2) * scale, top + (shown.HeightMm / 2 - nail.Y) * scale),
                RadiusX = radius,
                RadiusY = radius,
            });
        }
        AnchoredPreviewCanvas.Children.Add(NailDotsPath(dots));
    }

    // The path of the nail dots of the preview: the nail colour of the app, as the nails of the Supports stage.
    internal static Microsoft.UI.Xaml.Shapes.Path NailDotsPath(Geometry dots) => new Microsoft.UI.Xaml.Shapes.Path
    {
        Data = dots,
        Fill = DrawingStyle.Brush(DrawingStyle.NailColor),
    };

    private void AnchoredPreviewCanvas_SizeChanged(object sender, SizeChangedEventArgs e) => DrawAnchoredPreview();
}
