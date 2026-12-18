using System;
using System.Collections.Generic;
using Clipper2Lib;
using UnityEngine;

namespace Strokora.GameBridge
{
    internal enum BrushKind { Ordinary, Nib, Pencil, Liner, Marker, Ink, Flat, Spray, Push }

    internal readonly struct BrushStyle
    {
        internal static BrushStyle Selected;
        internal readonly BrushKind Kind;
        internal readonly int Pressure, Smoothing, A, B, C, D;
        internal readonly bool Configured;
        internal BrushStyle(BrushKind kind, int pressure, int smoothing, int a, int b, int c, int d)
        {
            Kind = kind; Pressure = pressure; Smoothing = smoothing;
            A = a; B = b; C = c; D = d;
            Configured = true;
        }
        internal bool Draws => Kind != BrushKind.Ordinary && Kind != BrushKind.Push;
        internal bool Tint => Configured && Kind == BrushKind.Ordinary && D < 100;
        internal bool NoInk => Tint && D == 0;
        internal bool CanStamp => Draws || Tint;
        internal bool Tapered => Kind == BrushKind.Nib || Kind == BrushKind.Ink || Kind == BrushKind.Pencil;
        internal static bool AllowedOn(DrawModule module, BrushKind kind) =>
            kind != BrushKind.Spray || module is SketchbookDrawModule;
        internal static BrushStyle For(DrawModule module) =>
            module != null && module.ActiveDrawTool == DrawModule.DrawTool.Brush &&
            AllowedOn(module, Selected.Kind) ? Selected.OnCanvas(module) : default;

        private BrushStyle OnCanvas(DrawModule module) =>
            Tint && (module.SpecialMode != GameSpecialMode.Normal || module.ColorMode != GameColorMode.RGB)
                ? new BrushStyle(Kind, Pressure, Smoothing, A, B, C, 100) : this;

        internal PressureJoinStyle Join(PressureJoinStyle fallback) => Kind switch {
            BrushKind.Nib => PressureJoinStyle.Simple,
            BrushKind.Liner or BrushKind.Ink => PressureJoinStyle.Round,
            BrushKind.Flat => B == 0 ? PressureJoinStyle.Miter : PressureJoinStyle.Round,
            BrushKind.Pencil => PressureJoinStyle.Bevel,
            _ => fallback
        };

        internal void Endpoints(ref bool start, ref bool end)
        {
            if (!Configured) return;
            if (Draws) {
                start = end = Kind == BrushKind.Liner && A != 0;
                return;
            }
            if (A >= 0) start = A != 0;
            if (B >= 0) end = B != 0;
        }

        internal float PressureFactor(int brush, float pressure)
        {
            float factor;
            if (Kind == BrushKind.Nib) {
                float minimum = C == 0 ? Math.Max(1, Math.Min(10,brush-40)) : Math.Min(brush,C);
                float t = Mathf.Clamp01((pressure*100f-D)/(100-D));
                factor = (minimum + (brush-minimum)*t)/brush;
            } else if (Kind == BrushKind.Liner)
                factor = Mathf.Lerp(AvoidZero(B/100f),1f,pressure);
            else if (Kind == BrushKind.Spray || Kind == BrushKind.Push)
                factor = pressure;
            else factor = PressureGeometry.ResolvePressureFactor(brush, pressure);
            return Configured ? Mathf.Lerp(1f, factor, Pressure*.01f) : factor;
        }

        private static float AvoidZero(float value) => Math.Max(.01f, value);

        internal float Width(float width, float speed, bool pen)
        {
            switch (Kind) {
                case BrushKind.Pencil: return width * A * .01f;
                case BrushKind.Flat: return width * (1f - A * .006f);
                case BrushKind.Ink:
                    return pen ? width : width * (1f - .01f * B * speed / (speed + 8f));
                default: return width;
            }
        }

        internal const int ConTaperLimit = 32;
        private float EndLength(float thickness) => (Kind == BrushKind.Ink ? D : B) * .04f * thickness;

        internal int TaperStart(List<PressureSample> samples, float thickness)
        {
            int last = samples.Count - 1;
            if (last <= ConTaperLimit) return 0;
            float end = EndLength(thickness);
            if (end <= 0) return last;
            float distance = 0;
            int first = last;
            while (last - first + 1 < ConTaperLimit) {
                distance += Vector2.Distance(samples[first].Point, samples[first-1].Point);
                if (distance >= end) break;
                --first;
            }
            return first;
        }

        internal void ApplyTaper(List<PressureSample> tail, int first, float thickness)
        {
            if (!Tapered || tail.Count == 0 || first == 0 && tail.Count == 1) return;
            int last = tail.Count - 1;
            if (first == 0 && last == 1 && Kind != BrushKind.Pencil) {
                var origin=tail[0].Point;
                var delta=tail[1].Point-origin;
                float width=Math.Max(tail[0].HalfWidth,tail[1].HalfWidth);
                float length=delta.magnitude;
                float tip=Kind==BrushKind.Nib ? .65f : 1.35f;
                if (length<=thickness*tip*2.2f) {
                    tail.Insert(1,new PressureSample(origin+delta*.5f,width));
                } else {

                    var offset=delta*(tip*thickness/length);
                    tail.Insert(1,new PressureSample(origin+offset,width));
                    tail.Insert(2,new PressureSample(origin+delta-offset,width));
                }
                last=tail.Count-1;
            }
            float head = (Kind == BrushKind.Ink ? C : Kind == BrushKind.Pencil ? B : A) * .04f * thickness;
            float end = EndLength(thickness);
            float distance = 0;
            int reach = Math.Min(first + last, ConTaperLimit);
            if (first == 0 && Kind != BrushKind.Pencil) {
                for (int i = 0; i < reach; ++i) {
                    if (i > 0) distance += Vector2.Distance(tail[i].Point,tail[i-1].Point);
                    if (i > 0 && distance >= head) break;
                    float f = i == 0 ? 0 : Mathf.Clamp01(Math.Max((float)i/reach, distance/head));
                    var s = tail[i];
                    tail[i] = new PressureSample(s.Point,s.HalfWidth*f);
                }
            }
            distance = 0;
            for (int j = 0; j < reach && j <= last; ++j) {
                int i = last-j;
                if (j > 0) distance += Vector2.Distance(tail[i].Point,tail[i+1].Point);
                if (j > 0 && distance >= end) break;
                var s = tail[i];
                float f = j == 0 ? 0 : Mathf.Clamp01(Math.Max((float)j/reach, distance/end));
                float tip = Kind == BrushKind.Pencil ? s.HalfWidth*(1f-B*.01f) :
                    Kind == BrushKind.Nib ? Math.Min(.005f,s.HalfWidth) : 0;
                tail[i] = new PressureSample(s.Point, Mathf.Lerp(tip,s.HalfWidth,f));
            }
        }
    }

    internal readonly struct ChainEdges
    {
        internal readonly float Left, Right;
        internal bool Active => Left < Right;
        internal ChainEdges(float left,float right) { Left=left; Right=right; }
        internal static ChainEdges For(DrawModule module)
        {
            if (!(module is ChainDrawModule) || module.SpecialMode==GameSpecialMode.Weight || module.IsPixelArt) return default;
            var surface=module.DrawSurface;
            return surface==null ? default : new ChainEdges(surface.MinX,surface.MaxX);
        }

        internal Paths64 Clip(Paths64 paths)
        {
            if (!Active) return paths;
            var box=Clipper.GetBounds(paths);
            long left=(long)Math.Ceiling(Left*PushGeometry.ConScale);
            long right=(long)Math.Floor(Right*PushGeometry.ConScale);
            if (box.left>=left && box.right<=right) return paths;
            var strip=new Rect64(left,box.top-1,right,box.bottom+1);
            return Clipper.Intersect(paths,new Paths64 { strip.AsPath() },FillRule.NonZero);
        }
    }

    internal static partial class PressureGeometry
    {
        internal static List<PressurePolygon> ClipChain(List<PressurePolygon> polygons,ChainEdges edges,
                                                        System.Threading.CancellationToken token)
        {
            if (!edges.Active) return polygons;
            List<PressurePolygon> output=null;
            for (int i=0;i<polygons.Count;i++) {
                token.ThrowIfCancellationRequested();
                var polygon=polygons[i];
                bool inside=true;
                foreach (var p in polygon.Points)
                    if (p.x<edges.Left || p.x>edges.Right) { inside=false; break; }
                if (inside) { output?.Add(polygon); continue; }
                output ??= polygons.GetRange(0,i);
                var clipped=edges.Clip(new Paths64 { ToPath64(polygon.Points) });
                if (clipped.Count!=0 && !AppendRegion(clipped,polygon.StartSampleIndex,
                    polygon.EndSampleIndex,0,output))
                    throw new InvalidOperationException("接龙笔迹裁剪后无法安全分片");
            }
            return output ?? polygons;
        }

        internal static List<PressurePolygon> Stamp(PressureSample sample, BrushStyle style, float error)
        {
            var paths=new Paths64();
            if (style.Kind==BrushKind.Marker)
                AddChisel(paths,new[]{sample},0,0,style);
            else if (style.Kind==BrushKind.Flat) {
                var x=Vector2.right*sample.HalfWidth;
                var y=Vector2.up*sample.HalfWidth*.38f;
                var p=sample.Point;
                AddPrimitive(paths,new[]{p-x-y,p+x-y,p+x+y,p-x+y});
            }
            else AddDisk(paths,sample,error);
            return SplitRegion(paths,0);
        }

        private static void AddChisel(Paths64 paths, IReadOnlyList<PressureSample> samples,
                                      int start, int end, BrushStyle style)
        {
            float angle = style.A * Mathf.PI / 180f;
            var u = new Vector2(Mathf.Cos(angle),Mathf.Sin(angle));
            var v = Perpendicular(u) * (1f - style.B*.01f);
            var axes = new[] {u+v,v-u,-u-v,u-v};
            var a = new Vector2[4];
            var b = new Vector2[4];
            var edge = new Vector2[4];
            for (int i = start; i <= end; ++i) {
                var sample = samples[i];
                for (int j=0;j<4;++j) b[j] = sample.Point + axes[j]*sample.HalfWidth;
                AddPrimitive(paths,b);
                if (i != start)
                    for (int j=0;j<4;++j) {
                        int k=(j+1)&3;
                        edge[0]=a[j]; edge[1]=a[k]; edge[2]=b[k]; edge[3]=b[j];
                        AddPrimitive(paths,edge);
                    }
                var swap=a; a=b; b=swap;
            }
        }

        internal static bool TrySplitRegion(Paths64 paths, int last, out List<PressurePolygon> result)
        {
            result = new List<PressurePolygon>();
            if (AppendRegion(paths,0,last,0,result)) return true;
            result.Clear();
            return false;
        }

        private static List<PressurePolygon> SplitRegion(Paths64 paths, int last)
        {
            if (!TrySplitRegion(paths,last,out var result))
                throw new InvalidOperationException("笔刷轮廓无法安全分片");
            return result;
        }
    }
}
