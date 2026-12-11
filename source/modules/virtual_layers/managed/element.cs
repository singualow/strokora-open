namespace Strokora.Drawing.Core
{
    public sealed class DrawingPoint
    {
        public float x, y;
        public DrawingPoint(float x, float y) { this.x = x; this.y = y; }
    }

    public sealed class DrawingElement
    {
        public const float ConDefaultAspectRatio = 1.7777778f;
        public byte DrawElementType;
        public DrawingPoint[] Points;
        public byte BrushSize;
        public int Color, Ident;
        public string Owner;
        public short SortingOrder;
        public sbyte Layer = -1;
        public bool IsNormalized;
        public float AspectRatio = ConDefaultAspectRatio;
        public float ScaleFactorWidth = 1;
        public bool IsMobileLine;

        internal DrawingElement WithIdent(int ident)
        {
            var copy = (DrawingElement)MemberwiseClone();
            copy.Ident = ident;
            return copy;
        }
    }

}
