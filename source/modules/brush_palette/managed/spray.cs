using System;
using System.Collections.Generic;
using System.Threading;
using UnityEngine;

namespace Strokora.GameBridge
{

    internal sealed class SprayField
    {
        internal readonly struct Grain
        {
            internal readonly Vector2 Point;
            internal readonly float Radius;
            internal Grain(Vector2 point,float radius) { Point=point; Radius=radius; }
        }

        internal readonly List<Grain> Grains=new List<Grain>();
        internal readonly ChainEdges Edges;
        private readonly float _radius, _grain, _rate, _density;
        private uint _state;
        private float _carry, _dwell;
        private Vector2 _last;
        private bool _started;

        internal SprayField(float radius,BrushStyle style,uint seed,ChainEdges edges=default)
        {
            Edges=edges;
            _radius=Math.Max(.005f,radius);
            _grain=Math.Min(_radius,.0045f+.00014f*style.C);
            _rate=style.A*.01f;
            _density=style.B*.01f;
            _state=seed | 1u;
        }

        private float RandomUnit()
        {
            uint x=_state;
            x^=x<<13; x^=x>>17; x^=x<<5;
            _state=x;
            return (x>>8)*(1f/16777216f);
        }

        internal void Add(Vector2 point,float elapsed,float pressure)
        {
            if (pressure<=0 || !float.IsFinite(point.x) || !float.IsFinite(point.y)) return;
            if (!_started) _last=point;
            var delta=point-_last;
            float distance=delta.magnitude;
            float radius=Math.Max(_grain,_radius*pressure);
            float width=radius/.3f;
            if (distance>_grain*.25f) _dwell=0;
            float dwell=Math.Min(2.2f-_dwell,Math.Max(0,elapsed));
            _dwell+=dwell;

            float emission=_density*pressure*(distance*width*385f+dwell*width*width*_rate*3200f);
            if (!_started) emission+=Math.Max(1f,84f*width*width*_density*pressure);
            _started=true;
            float budget=emission+_carry;
            int count=(int)budget;
            _carry=budget-count;
            for (int i=0;i<count;i++) {
                float t=(i+RandomUnit())/count;
                float x,y,squared;
                do {
                    x=RandomUnit()*2-1;
                    y=RandomUnit()*2-1;
                    squared=x*x+y*y;
                } while (squared>1f);
                float r=_grain*(.72f+.56f*RandomUnit());
                float spread=Math.Max(0,radius-r)*(.88f+.12f*squared);
                var position=_last+delta*t+new Vector2(x*spread,y*spread);
                Grains.Add(new Grain(position,r));
            }
            _last=point;
        }
    }

    internal sealed class SprayJob
    {
        private const int ConPacket=PressureGeometry.ConMaximumPolygonPoints/6;
        private const int ConBatch=1536;

        private static float Neck(SprayField.Grain a,SprayField.Grain b,bool vertical)
        {
            var d=b.Point-a.Point;
            float gap=(vertical ? d.y : d.x)-a.Radius-b.Radius;
            float across=vertical ? d.x : d.y;
            return Math.Max(.000025f,.00075f*(gap+across*across/gap));
        }
        private readonly List<SprayField.Grain> _grains;
        private readonly ChainEdges _edges;

        private readonly List<PressurePolygon> _projected;
        internal SprayJob(SprayField field,List<PressurePolygon> projected=null)
        {
            _grains=field.Grains;
            _edges=field.Edges;
            _projected=projected;
        }

        internal List<PressurePolygon> Compute(CancellationToken token)
        {
            token.ThrowIfCancellationRequested();
            if (_projected!=null) return _projected;
            var output=new List<PressurePolygon>();
            for (int start=0;start<_grains.Count;start+=ConBatch) {
                token.ThrowIfCancellationRequested();
                Pack(_grains,start,Math.Min(ConBatch,_grains.Count-start),output,_edges);
            }
            return output;
        }

        private static readonly Comparison<SprayField.Grain> ByX=(a,b)=>a.Point.x.CompareTo(b.Point.x);
        private static readonly Comparison<SprayField.Grain> ByY=(a,b)=>a.Point.y.CompareTo(b.Point.y);

        internal static void Pack(List<SprayField.Grain> grains,int start,int count,List<PressurePolygon> output,ChainEdges edges)
        {
            var batch=grains.GetRange(start,count);

            int kept=0;
            float x0=float.MaxValue,x1=float.MinValue,y0=float.MaxValue,y1=float.MinValue;
            for (int i=0;i<batch.Count;i++) {
                var g=batch[i];
                if (edges.Active) {
                    float left=g.Point.x-g.Radius, right=g.Point.x+g.Radius;
                    if (right<=edges.Left || left>=edges.Right) continue;
                    if (left<edges.Left || right>edges.Right) {
                        AppendEdgeGrain(g,left<edges.Left ? edges.Left : edges.Right,left<edges.Left,output);
                        continue;
                    }
                }
                if (kept!=i) batch[kept]=g;
                ++kept;
                x0=Math.Min(x0,g.Point.x); x1=Math.Max(x1,g.Point.x);
                y0=Math.Min(y0,g.Point.y); y1=Math.Max(y1,g.Point.y);
            }
            if (kept==0) return;
            if (kept!=batch.Count) batch.RemoveRange(kept,batch.Count-kept);
            bool vertical=y1-y0>x1-x0;
            batch.Sort(vertical ? ByY : ByX);
            var rows=new List<List<SprayField.Grain>>();
            foreach (var g in batch) {
                List<SprayField.Grain> best=null;
                float cost=float.MaxValue;
                for (int i=rows.Count-1;i>=0;--i) {
                    var row=rows[i];
                    var prev=row[row.Count-1];
                    var d=g.Point-prev.Point;
                    float along=vertical ? d.y : d.x;
                    if (along>.18f) {
                        output.Add(Strip(row,vertical));
                        rows[i]=rows[rows.Count-1];
                        rows.RemoveAt(rows.Count-1);
                        continue;
                    }
                    float gap=along-g.Radius-prev.Radius;
                    float across=Math.Abs(vertical ? d.x : d.y);
                    if (gap<.001f || across>gap*4 || across>.15f || across<gap*.045f || Math.Abs(across-gap)<gap*.065f) continue;

                    float score=across*.7f-along*.13f+row.Count*.00025f;
                    if (score<cost) { best=row; cost=score; }
                }
                if (best==null) {
                    best=new List<SprayField.Grain>(ConPacket);
                    rows.Add(best);
                }
                best.Add(g);
                if (best.Count==ConPacket) {
                    output.Add(Strip(best,vertical));
                    rows.Remove(best);
                }
            }
            foreach (var row in rows) output.Add(Strip(row,vertical));
        }

        private static void AppendEdgeGrain(SprayField.Grain g,float edge,bool left,List<PressurePolygon> output)
        {
            float sign=left ? 1 : -1;
            float distance=sign*(g.Point.x-edge);
            float half=g.Radius-Math.Abs(distance);
            if (half<=.000002f) return;
            var points=new List<Vector2>(5) { new Vector2(edge,g.Point.y-sign*half) };
            if (distance>.000002f) points.Add(g.Point-Vector2.up*(sign*g.Radius));
            points.Add(g.Point+Vector2.right*(sign*g.Radius));
            if (distance>.000002f) points.Add(g.Point+Vector2.up*(sign*g.Radius));
            points.Add(new Vector2(edge,g.Point.y+sign*half));
            var vertices=new Vector3[points.Count];
            for (int i=0;i<points.Count;i++) vertices[i]=points[i];
            output.Add(new PressurePolygon { Points=points,Vertices=vertices,EndSampleIndex=1,
                Triangles=points.Count==3 ? new[]{2,1,0} : new[]{2,1,0,3,2,0,4,3,0} });
        }

        private static PressurePolygon Strip(List<SprayField.Grain> row,bool vertical)
        {
            int n=row.Count*3;
            var pts=new List<Vector2>(n*2);
            var vertices=new Vector3[n*2];
            var indices=new int[(n-1)*6];
            var along=vertical ? Vector2.up : Vector2.right;
            var across=vertical ? -Vector2.right : Vector2.up;
            for (int i=0;i<row.Count;i++) {
                var g=row[i];
                var offset=along*g.Radius;
                var tip=across*g.Radius;
                var neck=across*(i>0 ? Neck(row[i-1],g,vertical) : .000025f);
                var next=across*(i+1<row.Count ? Neck(g,row[i+1],vertical) : .000025f);
                int j=i*3;
                vertices[j]=g.Point-offset-neck;
                vertices[j+1]=g.Point-tip;
                vertices[j+2]=g.Point+offset-next;
                vertices[2*n-1-j]=g.Point-offset+neck;
                vertices[2*n-2-j]=g.Point+tip;
                vertices[2*n-3-j]=g.Point+offset+next;
            }
            for (int i=0;i<vertices.Length;i++) pts.Add(vertices[i]);
            for (int i=0,j=0;i<n-1;i++) {
                int opposite=2*n-1-i;
                indices[j++]=i; indices[j++]=opposite; indices[j++]=i+1;
                indices[j++]=i+1; indices[j++]=opposite; indices[j++]=opposite-1;
            }
            return new PressurePolygon { Points=pts, Vertices=vertices, Triangles=indices, EndSampleIndex=1 };
        }
    }
}
