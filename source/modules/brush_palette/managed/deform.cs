using System;
using System.Collections.Generic;
using System.Threading;
using Clipper2Lib;
using UnityEngine;

namespace Strokora.GameBridge
{
    internal readonly struct PushStep
    {
        internal readonly Vector2 Center, Delta;
        internal readonly float Radius, Falloff;
        internal PushStep(Vector2 center, Vector2 delta, float radius, float falloff)
        { Center=center; Delta=delta; Radius=radius; Falloff=falloff; }
        internal Rect Area => new Rect(Center.x-Radius,Center.y-Radius,2*Radius,2*Radius);

        internal static void Append(List<PushStep> steps, Vector2 a, Vector2 b, float radius,
                                    float strength, float falloff)
        {
            if (strength<=0 || radius<=0 || (b-a).sqrMagnitude<1e-12f) return;
            int n=Math.Max(1,(int)Math.Ceiling(Vector2.Distance(a,b)/(.23f*radius)));
            Vector2 stride=(b-a)/n;
            for (int i=0;i<n;++i)
                steps.Add(new PushStep(a+stride*i,stride*strength,radius,falloff));
        }

        internal Vector2 Move(Vector2 p)
        {
            float distance=(p-Center).sqrMagnitude/(Radius*Radius);
            if (distance>=1) return p;
            float u=1-distance;
            float gain=u*u*(1f+2f*distance);
            gain=Mathf.Lerp(gain,gain*gain*gain,Falloff);
            return p+Delta*gain;
        }
    }

    internal static class PushGeometry
    {
        internal const double ConScale = 1000000.0;
        private static Vector2 Read(Point64 point) => new Vector2((float)(point.X/ConScale),(float)(point.Y/ConScale));
        private static Point64 Write(Vector2 p) => new Point64(Math.Round(p.x*ConScale), Math.Round(p.y*ConScale));

        private static void Edge(Vector2 a,Vector2 b,PushStep step, Path64 result, ref bool changed)
        {
            var ab=b-a;
            float length=ab.magnitude;
            var offset=step.Center-a;
            float along=length>0 ? Vector2.Dot(offset,ab)/length : 0;
            float reach=step.Radius*step.Radius-(offset.sqrMagnitude-along*along);
            if (reach>0 && length>step.Radius*.15f) {
                float half=(float)Math.Sqrt(reach);
                float lo=Math.Max(0,along-half);
                float hi=Math.Min(length,along+half);
                if (hi>lo) {

                    float pitch=step.Radius*.125f;
                    int begin=(int)Math.Ceiling((lo-along)/pitch);
                    int end=(int)Math.Floor((hi-along)/pitch);
                    for (int i=begin; i<=end; ++i) {
                        float x=along+i*pitch;
                        if (x<=0 || x>=length) continue;
                        var p=a+ab*(x/length);
                        var moved=step.Move(p);
                        result.Add(Write(moved));
                        if ((moved-p).sqrMagnitude>1e-12f) changed=true;
                    }
                }
            }
            var endpoint=step.Move(b);
            result.Add(Write(endpoint));
            if ((endpoint-b).sqrMagnitude>1e-12f) changed=true;
        }

        internal static Paths64 Deform(Paths64 original,IReadOnlyList<PushStep> steps,CancellationToken token)
        {
            Paths64 current=original;
            foreach (var step in steps) {
                token.ThrowIfCancellationRequested();
                var next=new Paths64(current.Count);
                bool any=false;
                foreach (var ring in current) {
                    if (ring.Count<3) return original;
                    bool changed=false;
                    var path=new Path64(ring.Count+12);
                    var prev=Read(ring[ring.Count-1]);
                    foreach (var point in ring) {
                        var p=Read(point);
                        Edge(prev,p,step,path,ref changed);
                        prev=p;
                    }
                    if (changed) {
                        any=true;
                        next.Add(Clipper.TrimCollinear(Clipper.StripDuplicates(path,true)));
                    } else next.Add(ring);
                }
                if (any) current=next;
            }
            if (ReferenceEquals(original,current)) return original;
            var output = new Paths64(current.Count);

            for (int i=0;i<current.Count;++i) {
                var simple=Clipper.SimplifyPath(current[i],Math.Min(250,steps[0].Radius*ConScale*.002),true);
                if (simple.Count<3 || Clipper.Area(simple)*Clipper.Area(original[i])<=0) return original;
                output.Add(simple);
            }
            return output;
        }

        internal sealed class Job
        {
            internal readonly Paths64 Source;
            internal readonly List<PushStep> Steps = new List<PushStep>();
            internal Paths64 Result;
            internal List<PressurePolygon> Polygons;
            private readonly ChainEdges _edges;
            internal Job(Paths64 source,ChainEdges edges=default) { Source=source; _edges=edges; }

            internal void Compute(CancellationToken token)
            {
                Result=Source;
                Polygons=null;
                var candidate=Deform(Source,Steps,token);
                if (ReferenceEquals(Source,candidate)) return;
                token.ThrowIfCancellationRequested();
                candidate=_edges.Clip(candidate);
                if (candidate.Count==0 || !PressureGeometry.TrySplitRegion(candidate,1,out var polygons) || polygons.Count==0) return;
                Result=candidate;
                Polygons=polygons;
            }
        }
    }
}
