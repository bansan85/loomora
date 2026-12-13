// The shape of a support as the shape configuration panel reads it: the shape name, its sizes in mm and its details.
using System;
using System.Globalization;

namespace Loomora.WinUI.Prototype;

// The form of a clover: its petals meet at the centre (ThroughCentre), or they stop on a disc of one third of the radius
// (CentralDisk). The token of the file is "through_centre" or "central_disk".
internal enum CloverForm
{
    ThroughCentre,
    CentralDisk,
}

// The parameters of the shapes. Each shape reads only its own; the others ignore them. The backend resolves the outline
// (SupportStore.Resolve, loomora_shape_resolve); these values are what the panel shows and what it sends.
internal sealed record ShapeDetails(
    int Sides = 5,                // regular polygon: 3 to 12
    int Points = 5,               // star: 4 to 12
    double InnerPercent = 50,     // star: inner radius, % of the outer radius
    int Petals = 3,               // clover: 2 to 20
    CloverForm Form = CloverForm.ThroughCentre, // clover
    double CrescentPercent = 80,  // crescent: radius of the inner circle, % of the outer radius
    double OffsetPercent = 50,    // crescent: offset of the inner circle, % of the outer radius
    double CornerPercent = 0,     // rectangle, square: corner radius, % of the shorter side (0 to 50)
    double Exponent = 1);         // drop: m of y = b·sin t·sin^m(t/2)

internal sealed record ShapeSpec(string Shape, double WidthMm, double HeightMm, ShapeDetails Details)
{
    // The short description of the shape: its name and its size, "Circle 200 mm" or "Rectangle 200 × 120 mm". It is the default
    // name of a new support and the shape in the summary of a composition. A size has at most one decimal.
    public string Description
    {
        get
        {
            string width = WidthMm.ToString("0.#", CultureInfo.InvariantCulture);
            if (Math.Abs(WidthMm - HeightMm) < 1e-9)
                return Shape + " " + width + " mm";
            return Shape + " " + width + " × " + HeightMm.ToString("0.#", CultureInfo.InvariantCulture) + " mm";
        }
    }
}
