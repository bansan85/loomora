// The geometry of the image of a String, as the String stage reads and writes it (StringStage). Every value is a fraction of the
// image as it is shown on the stage (its size times the zoom), so the values do not depend on the stage's size. The conversion
// from the stage's pixels is done by the stage, not by the page. StringStage splits the geometry into the image geometry
// (images.<id>.geometry) and the placement of the String (strings.<id>.placement), and joins them back.
namespace Loomora.WinUI.Prototype;

// Rotation: degrees in [-180, 180]. ZoomPercent: 5 to 2000. PanX, PanY: the move of the image under the frame. CropX, CropY,
// CropWidth, CropHeight: the crop frame, from its top left corner, in 0 to 1 of the image.
public record StringGeometry(double Rotation, bool FlipHorizontal, bool FlipVertical, double ZoomPercent,
    double PanX, double PanY, double CropX, double CropY, double CropWidth, double CropHeight);
