// Edits of a picture, as chosen in the editor window. Import edits are baked into the imported picture;
// job edits (fit to the support and adjustments) belong to one computation and never change the picture.
using System.Collections.Generic;

namespace Loomora.WinUI.Prototype;

internal sealed record ImageEdit(
    int QuarterTurns = 0,
    bool FlipHorizontal = false,
    bool FlipVertical = false,
    double Zoom = 100,
    string Crop = "Free",
    string Fit = "Rectangular",
    string Centring = "Centre on the subject",
    double Brightness = 0,
    double Contrast = 0,
    double Gamma = 1,
    double Blur = 0,
    double Threshold = 128,
    bool Grayscale = false,
    bool Invert = false)
{
    public static readonly ImageEdit None = new ImageEdit();

    // Short sentence of what was changed, for the job summary: "rotated 90°, circular fit", or "as imported".
    public string Summary
    {
        get
        {
            List<string> parts = new List<string>();
            if (QuarterTurns != 0)
                parts.Add("rotated " + (QuarterTurns * 90) + "°");
            if (FlipHorizontal)
                parts.Add("mirrored horizontally");
            if (FlipVertical)
                parts.Add("mirrored vertically");
            if (Zoom != 100)
                parts.Add("zoom " + Zoom.ToString("0") + " %");
            if (Crop == "Square")
                parts.Add("square crop");
            if (Fit == "Circular")
                parts.Add("circular fit");
            if (Centring != "Centre on the subject")
                parts.Add(Centring.ToLowerInvariant());
            bool adjusted = Brightness != 0 || Contrast != 0 || Gamma != 1 || Blur != 0
                || Threshold != 128 || Grayscale || Invert;
            if (adjusted)
                parts.Add("adjusted");
            return parts.Count == 0 ? "as imported" : string.Join(", ", parts);
        }
    }
}
