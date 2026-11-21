// The shape of a support as the shape configuration panel reads it: the shape name, its sizes in mm and its details.
namespace Loomora.WinUI.Prototype;

internal sealed record ShapeSpec(string Shape, double WidthMm, double HeightMm, ShapeDetails Details);
