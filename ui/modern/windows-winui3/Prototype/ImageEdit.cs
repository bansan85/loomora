// Edits of a picture, as chosen in the editor window. Import edits are baked into the imported picture;
// job edits (fit to the support and adjustments) belong to one computation and never change the picture.
// The frame and the position are in stage pixels: the frame's left and top are relative to the centre of the stage,
// and the picture's move is relative to its centred place.
using System.Collections.Generic;

namespace Loomora.WinUI.Prototype;

internal sealed record ImageEdit(
    double Rotation = 0,
    bool FlipHorizontal = false,
    bool FlipVertical = false,
    double Zoom = 100,
    double PanX = 0,
    double PanY = 0,
    double FrameLeft = -150,
    double FrameTop = -100,
    double FrameWidth = 300,
    double FrameHeight = 200,
    string Fit = "Rectangular",
    string Centring = "Centre on the subject",
    double Brightness = 0,
    double Contrast = 0,
    double Gamma = 1,
    double Blur = 0,
    // Null while the threshold step is off; the slider starts at 128 and turns the step on when it is moved.
    double? Threshold = null,
    bool Grayscale = false,
    bool Invert = false)
{
    public static readonly ImageEdit None = new ImageEdit();

    // The frame of the import editor as it starts: 300 × 200 px, centred.
    public const double DefaultFrameWidth = 300;
    public const double DefaultFrameHeight = 200;

    // Short sentence of what was changed, for the job summary: "rotated 90°, circular fit", or "as imported".
    public string Summary
    {
        get
        {
            List<string> parts = new List<string>();
            if (Rotation != 0)
                parts.Add("rotated " + Rotation.ToString("0.#") + "°");
            if (FlipHorizontal)
                parts.Add("mirrored horizontally");
            if (FlipVertical)
                parts.Add("mirrored vertically");
            if (Zoom != 100)
                parts.Add("zoom " + Zoom.ToString("0") + " %");
            if (PanX != 0 || PanY != 0)
                parts.Add("moved");
            if (FrameWidth != DefaultFrameWidth || FrameHeight != DefaultFrameHeight)
                parts.Add("crop " + FrameWidth.ToString("0") + " × " + FrameHeight.ToString("0") + " px");
            if (Fit == "Circular")
                parts.Add("circular fit");
            if (Centring != "Centre on the subject")
                parts.Add(Centring.ToLowerInvariant());
            bool adjusted = Brightness != 0 || Contrast != 0 || Gamma != 1 || Blur != 0
                || Threshold != null || Grayscale || Invert;
            if (adjusted)
                parts.Add("adjusted");
            return parts.Count == 0 ? "as imported" : string.Join(", ", parts);
        }
    }
}
