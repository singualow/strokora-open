using System.Collections.Generic;
using Strokora.Drawing.Core;

namespace Strokora.GameBridge
{
    internal static class DrawingGameValues
    {
        internal static DrawingElement Freeze(LineInformation source)
        {
            if (source == null) return null;
            DrawingPoint[] points = null;
            if (source.Points != null)
            {
                points = new DrawingPoint[source.Points.Length];
                for (int index = 0; index < points.Length; ++index)
                {
                    var point = source.Points[index];
                    points[index] = point == null ? null : new DrawingPoint(point.x, point.y);
                }
            }
            return new DrawingElement {DrawElementType = source.DrawElementType, Points = points,
                BrushSize = source.BrushSize, Color = source.Color, Ident = source.Ident, Owner = source.Owner,
                SortingOrder = source.SortingOrder, Layer = source.Layer, IsNormalized = source.IsNormalized,
                AspectRatio = source.AspectRatio, ScaleFactorWidth = source.ScaleFactorWidth, IsMobileLine = source.IsMobileLine};
        }
        internal static LineInformation CopyForGame(DrawingElement source)
        {
            if (source == null) return null;
            SerializableV2[] points = null;
            if (source.Points != null)
            {
                points = new SerializableV2[source.Points.Length];
                for (int index = 0; index < points.Length; ++index)
                {
                    var point = source.Points[index];
                    points[index] = point == null ? null : new SerializableV2(point.x, point.y);
                }
            }
            return new LineInformation {DrawElementType = source.DrawElementType, Points = points,
                BrushSize = source.BrushSize, Color = source.Color, Ident = source.Ident, Owner = source.Owner,
                SortingOrder = source.SortingOrder, Layer = source.Layer, IsNormalized = source.IsNormalized,
                AspectRatio = source.AspectRatio, ScaleFactorWidth = source.ScaleFactorWidth, IsMobileLine = source.IsMobileLine};
        }
    }
}
