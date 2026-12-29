// A row of the String list: one String, with the support it is made on and the image it places, looked up in the lists of the
// project. The row draws the outline of the support and the thumbnail of the image. A part the String lacks is not drawn.
using System.Collections.Generic;
using System.Globalization;
using System.Linq;
using Loomora.WinUI.Session;
using Microsoft.UI.Xaml.Media;

namespace Loomora.WinUI.Prototype.Pages;

// Support and Image are null when the project holds no item with the identifier the String names (a 3D support, a removed item).
internal sealed class StringRow
{
    private StringRow(StringParams stored, SupportItem? support, ImageItem? image)
    {
        Stored = stored;
        Support = support;
        Image = image;
    }

    public StringParams Stored { get; }

    public SupportItem? Support { get; }

    public ImageItem? Image { get; }

    // The row of a String, with the 2D supports and the images of the project it is looked up in.
    public static StringRow Of(StringParams stored, IReadOnlyList<SupportItem> supports, IReadOnlyList<ImageItem> images) =>
        new StringRow(stored, supports.FirstOrDefault(support => support.Id == stored.Frame),
            images.FirstOrDefault(image => image.Id == stored.Image));

    // The only text of the row: the name of the String.
    public string Name => Stored.Name;

    // The outline of the support, drawn as the Supports rows draw it. Null when the String has no support, or the support has no outline.
    public PointCollection? Outline => Support?.Outline;

    public Brush? OutlineFill => Support?.OutlineFill;

    public Brush? OutlineStroke => Support?.OutlineStroke;

    public double OutlineThickness => DrawingStyle.SupportThickness;

    // The thumbnail of the image, drawn over the outline. Null when the String has no image, or the image has no thumbnail.
    public Microsoft.UI.Xaml.Media.ImageSource? Thumbnail => Image?.Thumbnail;

    public string ActionsHelp => "Edits or deletes this String.";

    public string ActionsName => "Edit or delete " + Name;

    // The "…" button of the row.
    public string ActionsId => ControlId(Stored.Id, "actions-button");

    // The automation id of a control of the row of a String: string.string<N>-<part>, N the identifier of the String
    // (tests/ui/automation-ids.md, String).
    public static string ControlId(uint stringId, string part) =>
        "string.string" + stringId.ToString(CultureInfo.InvariantCulture) + "-" + part;

    public override string ToString() => Name;
}
