// The geometry of the image of a String, as the String stage reads and writes it (StringStage). Every value is a fraction of the
// image as it is shown on the stage (its size times the zoom), so the values do not depend on the stage's size. The conversion
// from the stage's pixels is done by the stage, not by the page. The conversions below split the stage geometry into the image
// geometry (images.<id>.geometry) and the placement of the String (strings.<id>.placement), and join them back.
using Loomora.WinUI.Session;

namespace Loomora.WinUI.Prototype;

// Rotation: degrees in [0, 360). ZoomPercent: 5 to 2000. PanX, PanY: the move of the image under the frame. CropX, CropY,
// CropWidth, CropHeight: the crop frame, from its top left corner, in 0 to 1 of the image.
internal sealed record StageGeometry(double Rotation, bool FlipHorizontal, bool FlipVertical, double ZoomPercent,
    double PanX, double PanY, double CropX, double CropY, double CropWidth, double CropHeight);

// The conversions between the stage geometry and the records of the session.
internal static class StringGeometry
{
    // The turn and the mirrors of the stage geometry, as the geometry of the image.
    public static ImageGeometry ImageOf(StageGeometry stage) =>
        new ImageGeometry(stage.Rotation, stage.FlipHorizontal, stage.FlipVertical);

    // The zoom, the pan and the crop of the stage geometry, as the placement of a String.
    public static StringPlacement PlacementOf(StageGeometry stage) => new StringPlacement(
        stage.ZoomPercent, new PlacementPoint(stage.PanX, stage.PanY),
        new PlacementCrop(stage.CropX, stage.CropY, stage.CropWidth, stage.CropHeight));

    // The stage geometry of a stored geometry of an image and a placement of a String.
    public static StageGeometry StageOf(ImageGeometry image, StringPlacement placement) => new StageGeometry(
        image.RotationDeg, image.FlipHorizontal, image.FlipVertical, placement.ZoomPercent,
        placement.Pan.X, placement.Pan.Y, placement.Crop.Left, placement.Crop.Top, placement.Crop.Width, placement.Crop.Height);
}
