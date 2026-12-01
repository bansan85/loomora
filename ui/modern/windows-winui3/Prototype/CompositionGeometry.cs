// The geometry of the picture of a composition, as the Composition tab reads and writes it (JobStage.Geometry). Every
// value is a fraction of the picture as it is shown on the stage (its size times the zoom), so the values do not depend on
// the stage's size. The conversion from the stage's pixels is done by JobStage, not by the page.
namespace Loomora.WinUI.Prototype;

// Rotation: degrees in [0, 360). ZoomPercent: 5 to 2000. PanX, PanY: the move of the picture under the frame. CropX, CropY,
// CropWidth, CropHeight: the crop frame, from its top left corner, in 0 to 1 of the picture. Fit: always "rectangular" on the
// Composition tab (the composition is rectangular). Centring: "subject", "frame" or "manual".
public record CompositionGeometry(double Rotation, bool FlipHorizontal, bool FlipVertical, double ZoomPercent,
    double PanX, double PanY, double CropX, double CropY, double CropWidth, double CropHeight, string Fit, string Centring);
