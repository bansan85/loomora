// The Nailing area tab of the Nails page (spec 012, User Stories 2 and 6, FR-007 to FR-010): the shape of a new nailing area from the eleven shapes of
// the support picker, its sizes and details (the shape panel of the Supports page, FR-008 and FR-008a), the offset, and the read-only note of a stored nailing area. The fill, the options
// and the run of the same tab are in NailsPage.Fills.cs. The thumbnails of the dropdowns are drawn here: a shape from the polyline of
// the shape module, an image from its thumbnail.
using System;
using System.Collections.Generic;
using System.Globalization;
using System.Linq;
using System.Threading.Tasks;
using Loomora.WinUI.Session;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;
using Microsoft.UI.Xaml.Media.Imaging;
using Microsoft.UI.Xaml.Shapes;

namespace Loomora.WinUI.Prototype.Pages;

public sealed partial class NailsPage
{
    private const string ShapeRectangle = "rectangle";
    private const string ShapeCircle = "circle";
    private const string ShapeSquare = "square";
    private const string ShapeCsv = "free";
    private const string CsvReason = "Reading a CSV file is not available in this version.";
    private const double DefaultNailingAreaSizeMm = 200;
    private const double DefaultNailingAreaHeightMm = 150;
    private const double ThumbnailSize = 40;

    // The eleven shapes of a nailing area, in the order of the support picker (SC-002), with their names.
    private static readonly (string Token, string Label)[] ShapeEntries =
    {
        ("circle", "Circle"),
        ("ellipse", "Ellipse"),
        ("rectangle", "Rectangle"),
        ("square", "Square"),
        ("regular_polygon", "Regular polygon"),
        ("heart", "Heart"),
        ("drop", "Drop"),
        ("star", "Star"),
        ("clover", "Clover"),
        ("crescent", "Crescent moon"),
        (ShapeCsv, "CSV coordinates"),
    };

    // The nailing area the editor makes: its shape with the sizes and the details of the shape panel, and its offset.
    private NailingAreaDraft NailingAreaDraftOf(FrameInfo support) =>
        new NailingAreaDraft(null, (int)support.Id, _nailingAreaName, NailingAreaShape.Spec, OffsetXBox.Value, OffsetYBox.Value,
            MinDistanceBox.Value);

    // The defaults of a new nailing area: the default shape of the chosen token, and no offset.
    private void ResetNailingAreaDefaults()
    {
        Quietly(() =>
        {
            NailingAreaShape.SetSpec(DefaultSpecOf(_shape));
            OffsetXBox.Value = 0;
            OffsetYBox.Value = 0;
        });
    }

    // The Nailing area tab and the nailing area of the editor. A stored nailing area is read only: its note is shown, and its shape panel shows
    // its shape and details, disabled. A new nailing area takes the shape of the dropdown, and keeps the values of its panel.
    private void ShowNailingAreaBoxes()
    {
        NailingAreaSummary? stored = StoredNailingArea;
        ShapeSpec? spec = stored == null ? null : Nails.ShapeOfNailingArea(stored.Id);
        if (stored != null && spec != null && NailsSession.TokenOfShape(spec.Shape) is string token)
            _shape = token;
        bool isNew = stored == null;
        // A stored nailing area shows its note, and none of the boxes that edit it: its shape, sizes and offset are read only.
        OffsetPanel.Visibility = VisibleIf(isNew);
        NailingAreaNote.Visibility = VisibleIf(!isNew);
        Quietly(() =>
        {
            SelectEntry(NailingAreaBox, _nailingAreaId is int nailingAreaId ? (object)nailingAreaId : _shape);
            NailingAreaNote.Text = stored == null ? string.Empty : StoredNailingAreaNote(stored);
            NailingAreaShape.Visibility = VisibleIf(isNew || spec != null);
            NailingAreaShape.IsEnabled = isNew;
            if (isNew)
                NailingAreaShape.Shape = ShapeNameOfToken(_shape);
            else if (spec != null)
                NailingAreaShape.SetSpec(spec);
            if (stored != null)
            {
                OffsetXBox.Value = stored.OffsetXmm;
                OffsetYBox.Value = stored.OffsetYmm;
            }
            Stage.ReadOnly = !isNew;
        });
    }

    // The shape name of a nailing area token ("circle" to Circle). The page only holds tokens the dropdown chooses, so a token with no name is a
    // programming error.
    private static string ShapeNameOfToken(string token) =>
        NailsSession.ShapeNameOf(token) ?? throw new ArgumentException($"\"{token}\" is not the token of a nailing area shape.", nameof(token));

    // The default parameters of a new nailing area of a shape token: the box of the shape (ShapeBoxOf) and the default details, as the
    // support picker starts a new support.
    internal static ShapeSpec DefaultSpecOf(string token)
    {
        (double width, double height) = ShapeBoxOf(token);
        return new ShapeSpec(ShapeNameOfToken(token), width, height, new ShapeDetails());
    }

    // The note of a stored nailing area: its name, the compositions that use it, and that it is read only.
    private string StoredNailingAreaNote(NailingAreaSummary nailingArea)
    {
        List<string> users = _compositions.Where(composition => composition.LayoutId == nailingArea.Id).Select(composition => composition.Name)
            .ToList();
        string named = users.Count == 0 ? string.Empty : ": " + JoinNames(users);
        return $"{nailingArea.Name} is a stored nailing area, used by {Plural(nailingArea.UseCount, "composition")}{named}. Its shape and size are read only.";
    }

    // "A", "A and B", "A, B and C".
    private static string JoinNames(IReadOnlyList<string> names) => names.Count switch
    {
        0 => string.Empty,
        1 => names[0],
        _ => string.Join(", ", names.Take(names.Count - 1)) + " and " + names[names.Count - 1],
    };

    // The entry of a shape in the Nailing area dropdown: a thumbnail, its name, and CSV coordinates disabled with its reason. The thumbnail
    // shows the image chosen in the Source step.
    private static ComboBoxItem ShapeEntryOf(string token, Task<BitmapImage?>? image)
    {
        string label = ShapeEntries.First(entry => entry.Token == token).Label;
        return EntryOf(token, label, ShapeThumbnail(token, image), "nails.shape-" + token.Replace('_', '-'),
            token == ShapeCsv ? CsvReason : null);
    }

    // The box a shape is drawn in, in mm: a circle and a square take one side, the other shapes the width and the height of a new nailing area.
    internal static (double Width, double Height) ShapeBoxOf(string token) => token is ShapeCircle or ShapeSquare
        ? (DefaultNailingAreaSizeMm, DefaultNailingAreaSizeMm)
        : (DefaultNailingAreaSizeMm, DefaultNailingAreaHeightMm);

    // A change of a number box of the nailing area, the nails or the options. The empty boxes change nothing until they hold a number.
    private void Number_ValueChanged(NumberBox sender, NumberBoxValueChangedEventArgs args)
    {
        if (!_loading)
            Changed();
    }

    // A change of the shape panel of a new nailing area: its sizes or details. The panel changes nothing while the page sets it.
    private void NailingAreaShape_SpecChanged(object? sender, EventArgs e)
    {
        if (!_loading)
            Changed();
    }

    // A drag or a keyboard nudge of the stage moves a new nailing area: the offset goes to its boxes. A stored nailing area is read only.
    private void Stage_LayoutOffsetCommitted(object? sender, (double X, double Y) offset)
    {
        if (_nailingAreaId != null)
            return;
        Quietly(() =>
        {
            OffsetXBox.Value = offset.X;
            OffsetYBox.Value = offset.Y;
        });
        Changed();
    }

    // ---- thumbnails ----

    // A thumbnail of a nailing area shape: the outline of the shape module in its box (ShapeBoxOf), filled with the image when one is given.
    private static UIElement ShapeThumbnail(string token, Task<BitmapImage?>? image)
    {
        if (token == ShapeCsv)
            return TextThumbnail("CSV");
        string? name = NailsSession.ShapeNameOf(token);
        if (name == null)
            return TextThumbnail(token);
        (double width, double height) = ShapeBoxOf(token);
        var spec = new ShapeSpec(name, width, height, new ShapeDetails());
        return OutlineThumbnail(PointsOf(SupportStore.Resolve(spec, null, out _)), image);
    }

    // The thumbnail of a stored nailing area: the outline of its shape.
    private UIElement NailingAreaThumbnail(int nailingAreaId)
    {
        ShapeSpec? spec = Nails.ShapeOfNailingArea(nailingAreaId);
        return spec == null ? TextThumbnail("?") : OutlineThumbnail(PointsOf(SupportStore.Resolve(spec, null, out _)));
    }

    // The thumbnail of New nailing area: a dashed-looking frame with a plus sign.
    private static UIElement NewNailingAreaThumbnail() => TextThumbnail("+");

    // The thumbnail of an image: its thumbnail PNG, decoded before the Image takes it. An image without a thumbnail, or one the
    // decoder refuses, leaves the frame empty.
    private static UIElement ImageThumbnail(ImageItem image)
    {
        var thumbnail = new Image { Width = ThumbnailSize, Height = ThumbnailSize, Stretch = Stretch.UniformToFill };
        if (image.ThumbnailPng is byte[] png)
            _ = WhenDecodedAsync(DecodeThumbnailAsync(png), source => thumbnail.Source = source);
        return thumbnail;
    }

    // The thumbnail of No image: an empty frame.
    private static UIElement PlaceholderThumbnail() => TextThumbnail(string.Empty);

    // A square frame with a text in it.
    private static UIElement TextThumbnail(string text) => new Border
    {
        Width = ThumbnailSize,
        Height = ThumbnailSize,
        BorderThickness = new Thickness(1),
        BorderBrush = new SolidColorBrush(Microsoft.UI.Colors.Gray),
        Child = new TextBlock
        {
            Text = text,
            HorizontalAlignment = HorizontalAlignment.Center,
            VerticalAlignment = VerticalAlignment.Center,
        },
    };

    // An outline in a square of ThumbnailSize pixels, with its proportions and centred. Its fill is light gray, or the image when one
    // is given. The image is the fill of the outline, so it is clipped to the outline (UIElement.Clip takes a rectangle only).
    internal static UIElement OutlineThumbnail(IReadOnlyList<(double X, double Y)> points, Task<BitmapImage?>? image = null)
    {
        var canvas = new Canvas { Width = ThumbnailSize, Height = ThumbnailSize };
        if (points.Count < 3)
            return canvas;
        var polygon = new Polygon
        {
            Stroke = new SolidColorBrush(Microsoft.UI.Colors.Gray),
            StrokeThickness = 1.5,
            Fill = new SolidColorBrush(Microsoft.UI.Colors.LightGray),
        };
        if (image != null)
        {
            var brush = new ImageBrush { Stretch = Stretch.UniformToFill };
            polygon.Fill = brush;
            _ = WhenDecodedAsync(image, source => brush.ImageSource = source);
        }
        foreach (Windows.Foundation.Point point in FitPoints(points, ThumbnailSize, ThumbnailMargin))
            polygon.Points.Add(point);
        canvas.Children.Add(polygon);
        return canvas;
    }

    // The points of a flat list of x, y pairs (the output of the shape resolution), empty when there is none.
    private static IReadOnlyList<(double X, double Y)> PointsOf(double[]? flat)
    {
        var points = new List<(double X, double Y)>();
        if (flat == null)
            return points;
        for (int i = 0; i + 1 < flat.Length; i += 2)
            points.Add((flat[i], flat[i + 1]));
        return points;
    }
}
