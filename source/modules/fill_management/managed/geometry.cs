using System;
using System.Collections.Generic;
using System.Linq;
using System.Runtime.CompilerServices;
using Clipper2Lib;
using UnityEngine;

namespace Strokora.GameBridge
{
    internal sealed class VectorFillSolver
    {
        private const double Scale = 10000000000000, Tolerance = 2.5 / Scale;
        private List<Segment> _segments = new List<Segment>();
        private HashSet<(long,long,long,long)> _segmentKeys = new HashSet<(long,long,long,long)>();
        private readonly List<Point> _componentTips = new List<Point>();
        private Point? _componentEnd;
        private HashSet<(long,long)> _tracedEndpoints = new HashSet<(long,long)>();
        private Dictionary<State,int> _walkVisited = new Dictionary<State,int>();
        private Dictionary<(long,long),List<Direction>> _junctions = new Dictionary<(long,long),List<Direction>>();
        private readonly Path64 _walkPath = new Path64();
        private readonly List<int> _walkSegments = new List<int>();
        private int _bins;
        private int[] _offsets,_cells,_seen;
        private int _query;
        private readonly double _minX, _minY, _maxX, _maxY, _extent, _width, _height;

        private readonly struct Point
        {
            internal readonly double X,Y;
            internal Point(double x,double y) {X=x;Y=y;}
            [MethodImpl(MethodImplOptions.AggressiveInlining)] public static Point operator +(Point a,Point b)=>new Point(a.X+b.X,a.Y+b.Y);
            [MethodImpl(MethodImplOptions.AggressiveInlining)] public static Point operator -(Point a,Point b)=>new Point(a.X-b.X,a.Y-b.Y);
            [MethodImpl(MethodImplOptions.AggressiveInlining)] public static Point operator *(Point a,double t)=>new Point(a.X*t,a.Y*t);
        }
        private sealed class Segment
        {
            internal readonly Point A,B,Axis;
            internal readonly double Length,LengthSquared;
            internal readonly double MinX,MinY,MaxX,MaxY;
            internal Segment(Point a,Point b)
            {A=a;B=b;var ka=Quantize(a);var kb=Quantize(b);Axis=new Point(kb.X-ka.X,kb.Y-ka.Y);LengthSquared=Dot(b-a,b-a);Length=Math.Sqrt(LengthSquared);
                MinX=Math.Min(a.X,b.X);MaxX=Math.Max(a.X,b.X);MinY=Math.Min(a.Y,b.Y);MaxY=Math.Max(a.Y,b.Y);}
            internal bool HasEndpoint(Point point)=>(A.X==point.X&&A.Y==point.Y)||(B.X==point.X&&B.Y==point.Y);
        }
        private readonly struct Direction
        {
            internal readonly int Segment;
            internal readonly bool Forward;
            internal readonly Point Delta;
            internal Direction(int segment,bool forward,Point delta){Segment=segment;Forward=forward;Delta=delta;}
        }
        private readonly struct State : IEquatable<State>
        {
            internal readonly long X,Y;
            internal readonly int Segment;
            internal readonly bool Forward;
            internal State(Point point,int segment,bool forward)
            {X=(long)Math.Round(point.X*Scale);Y=(long)Math.Round(point.Y*Scale);Segment=segment;Forward=forward;}
            internal Point Point=>new Point(X/Scale,Y/Scale);
            public bool Equals(State other)=>X==other.X && Y==other.Y && Segment==other.Segment && Forward==other.Forward;
            public override bool Equals(object other)=>other is State state && Equals(state);
            public override int GetHashCode()=>unchecked(((X.GetHashCode()*397)^Y.GetHashCode())*397^Segment*2^(Forward?1:0));
        }
        private sealed class Region
        {
            internal readonly Path64 Path;
            private readonly List<int>[] _rows=new List<int>[128];
            internal readonly long MinX,MinY,MaxX,MaxY;
            internal Region(Path64 path)
            {
                Path=path;MinX=path.Min(p=>p.X);MaxX=path.Max(p=>p.X);
                MinY=path.Min(p=>p.Y);MaxY=path.Max(p=>p.Y);
                for(int i=0;i<path.Count;++i)
                {
                    var a=path[i];var b=path[(i+1)%path.Count];
                    for(int row=Row(Math.Min(a.Y,b.Y));row<=Row(Math.Max(a.Y,b.Y));++row)
                    {(_rows[row]??=new List<int>()).Add(i);}
                }
            }
            private int Row(long y)=>MaxY==MinY?0:Math.Max(0,Math.Min(127,(int)((double)(y-MinY)/(MaxY-MinY)*128)));
            internal PointInPolygonResult Contains(Point64 p)
            {
                if(p.X<MinX || p.X>MaxX || p.Y<MinY || p.Y>MaxY)return PointInPolygonResult.IsOutside;
                int winding=0;
                var edges=_rows[Row(p.Y)];
                if(edges==null)return PointInPolygonResult.IsOutside;
                foreach(int index in edges)
                {
                    var a=Path[index];var b=Path[(index+1)%Path.Count];
                    double cross=(double)(b.X-a.X)*(p.Y-a.Y)-(double)(b.Y-a.Y)*(p.X-a.X);
                    if(Math.Abs(cross)<0.5 && p.X>=Math.Min(a.X,b.X) && p.X<=Math.Max(a.X,b.X) &&
                        p.Y>=Math.Min(a.Y,b.Y) && p.Y<=Math.Max(a.Y,b.Y))return PointInPolygonResult.IsOn;
                    if(a.Y<=p.Y && b.Y>p.Y && cross>0)++winding;
                    if(a.Y>p.Y && b.Y<=p.Y && cross<0)--winding;
                }
                return winding==0?PointInPolygonResult.IsOutside:PointInPolygonResult.IsInside;
            }
        }

        internal VectorFillSolver(float minX,float maxX,float minY,float maxY)
        {
            if(!Finite(minX)||!Finite(maxX)||!Finite(minY)||!Finite(maxY)||maxX<=minX||maxY<=minY)
                throw new InvalidOperationException("无效的填色画布范围");
            _minX=minX;_minY=minY;_maxX=maxX;_maxY=maxY;_extent=Math.Max((double)maxX-minX,(double)maxY-minY);
            _width=(maxX-(double)minX)/_extent;_height=(maxY-(double)minY)/_extent;
        }
        internal static bool IsCentral(Vector2 point,float minX,float maxX,float minY,float maxY)=>
            maxX>minX && maxY>minY && Math.Abs(point.x-(minX+maxX)*0.5f)<=(maxX-minX)*0.1f &&
            Math.Abs(point.y-(minY+maxY)*0.5f)<=(maxY-minY)*0.1f;

        internal static List<int> Triangulate(IList<Vector2> contour)
        {
            var vertices=new double[contour.Count*2];
            for(int i=0;i<contour.Count;++i){vertices[i*2]=contour[i].x;vertices[i*2+1]=contour[i].y;}
            var triangles=Cutear.Cutear.Tessellate(vertices,null,2);
            if(triangles.Count==0)throw new InvalidOperationException("填色区域无法三角化");
            for(int i=0;i<triangles.Count;i+=3)
            {int index=triangles[i];triangles[i]=triangles[i+2];triangles[i+2]=index;}
            return triangles;
        }

        internal static int CircleSegments(double radius,double extent)
        {
            if(radius<=0)return 32;
            double halfStep=2*Math.Asin(Math.Sqrt(Math.Min(1,extent*0.000001/(2*radius))));
            int count=checked((int)Math.Ceiling(Math.PI/halfStep));
            return checked((Math.Max(32,count)+3)/4*4);
        }

        internal List<Vector2> Solve(IEnumerable<LineInformation> source,Vector2 seed,double gapTolerance=0)
        {
            if(!Finite(seed.x)||!Finite(seed.y)||
                double.IsNaN(gapTolerance)||double.IsInfinity(gapTolerance)||gapTolerance<0)
                throw new InvalidOperationException("无效的填色位置或容差");
            Point click=Normalize(seed.x,seed.y);
            if(click.X<=0||click.Y<=0||click.X>=_width||click.Y>=_height)return null;
            _tracedEndpoints.Clear();_walkVisited.Clear();_walkPath.Clear();
            var input=source as IList<LineInformation>??source.ToList();
            int capacity=4;
            foreach(var line in input)capacity=checked(capacity+(line?.Points?.Length??0));
            _segments=new List<Segment>(capacity);_segmentKeys=new HashSet<(long,long,long,long)>(capacity);
            _componentTips.Clear();_componentEnd=null;
            int walkCapacity=Math.Min(capacity,256);
            _tracedEndpoints=new HashSet<(long,long)>(walkCapacity);
            _walkVisited=new Dictionary<State,int>(walkCapacity);
            _junctions=new Dictionary<(long,long),List<Direction>>(walkCapacity);
            foreach(var line in input)
            {
                _componentEnd=null;
                if(line==null||line.Points==null||line.IsNormalized||line.DrawElementType>3)
                    throw new InvalidOperationException("无效的填色边界");
                foreach(var point in line.Points)
                    if(point==null||!Finite(point.x)||!Finite(point.y))throw new InvalidOperationException("填色边界包含无效坐标");
                if(line.DrawElementType==1 && line.Points.Length!=0)
                {
                    Point center=Normalize(line.Points[0].x,line.Points[0].y);
                    double radius=line.BrushSize/200.0/_extent;
                    for(int i=0;i<24;++i)
                    {
                        double a=i*Math.PI/12,b=(i+1)*Math.PI/12;
                        AddSegment(center+new Point(Math.Cos(a),Math.Sin(a))*radius,
                            center+new Point(Math.Cos(b),Math.Sin(b))*radius);
                    }
                    continue;
                }
                if(line.DrawElementType>=2 && line.Points.Length>=3)
                    AddClosedSegments(line.Points);
                else for(int i=1;i<line.Points.Length;++i)
                    AddSegment(Normalize(line.Points[i-1].x,line.Points[i-1].y),Normalize(line.Points[i].x,line.Points[i].y));
            }
            _componentEnd=null;
            AddSegment(new Point(0,0),new Point(_width,0));AddSegment(new Point(_width,0),new Point(_width,_height));
            AddSegment(new Point(_width,_height),new Point(0,_height));AddSegment(new Point(0,_height),new Point(0,0));
            BuildIndex();
            if(gapTolerance>0 && CloseLineGaps(input,gapTolerance/_extent))BuildIndex();
            double regionGap=gapTolerance>0&&input.Any(line=>line.DrawElementType!=0)?gapTolerance:0;
            if(OnBoundary(click))return null;
            Point64 location=Quantize(click);
            PolyPath64 region=TraceRegion(click);
            if(region==null)return null;
            if(regionGap>0)region=CloseRegionGaps(region,click,regionGap/_extent);
            if(region==null)return null;
            Path64 contour=Clipper.TrimCollinear(region.Polygon);
            if(!Clipper.IsPositive(contour))contour.Reverse();
            var inner=new List<Path64>();
            for(int i=0;i<region.Count;++i){var path=Clipper.TrimCollinear(region[i].Polygon);if(Clipper.IsPositive(path))path.Reverse();inner.Add(path);}
            inner.Sort((a,b)=>b.Max(p=>p.X).CompareTo(a.Max(p=>p.X)));
            foreach(var hole in inner)contour=Bridge(contour,hole);
            var finalRegion=new Region(contour);
            if(finalRegion.Contains(location)==PointInPolygonResult.IsOutside)
                throw new InvalidOperationException("填色结果未包含点击位置");
            return contour.Select(p=>new Vector2((float)(_minX+p.X/Scale*_extent),(float)(_minY+p.Y/Scale*_extent))).ToList();
        }

        private PolyPath64 TraceRegion(Point click)
        {
            _junctions.Clear();
            Point64 location=Quantize(click);
            var holes=new List<Region>();Path64 outer=null;
            Point rayStart=click;
            while(outer==null)
            {
                Point end=new Point(_width+Tolerance,rayStart.Y);
                if(!Nearest(rayStart,end,-1,out Point hit,out int segment))return null;
                Path64 walk=Trace(Turn(hit,new Point(-1,0),segment));
                double area=Clipper.Area(walk);
                if(area>0 && Clipper.PointInPolygon(location,walk)==PointInPolygonResult.IsInside)outer=new Path64(walk);
                else
                {
                    if(area<0)holes.Add(new Region(new Path64(walk)));
                    double right=walk.Max(p=>p.X)/Scale;
                    rayStart=new Point(Math.Max(hit.X,right)+Tolerance*4,click.Y);
                    if(rayStart.X>=_width)return null;
                }
            }
            var selected=new Region(outer);
            var holeBins=new List<Region>[32*32];
            void AddHole(Region region)
            {
                int left=Bucket(region.MinX/Scale,_width),right=Bucket(region.MaxX/Scale,_width);
                int bottom=Bucket(region.MinY/Scale,_height),top=Bucket(region.MaxY/Scale,_height);
                for(int y=bottom;y<=top;++y)for(int x=left;x<=right;++x)
                    (holeBins[y*32+x]??=new List<Region>()).Add(region);
            }
            foreach(var hole in holes)AddHole(hole);
            var endpoints=_componentTips.OrderBy(p=>p.X).ThenBy(p=>p.Y);
            foreach(Point point in endpoints)
            {
                var key=Key(point);
                if(_tracedEndpoints.Contains(key))continue;
                Point64 p=Quantize(point);
                if(selected.Contains(p)!=PointInPolygonResult.IsInside)continue;
                var bucket=holeBins[Bucket(point.Y,_height)*32+Bucket(point.X,_width)];
                bool covered=false;
                if(bucket!=null)foreach(var hole in bucket)
                    if(hole.Contains(p)!=PointInPolygonResult.IsOutside){covered=true;break;}
                if(covered)continue;
                State state=Turn(point,new Point(-1,0),-1);
                Path64 walk=Trace(state);
                if(Clipper.Area(walk)>=0)continue;
                var candidate=new Region(new Path64(walk));
                if(candidate.Contains(location)!=PointInPolygonResult.IsOutside)continue;
                holes.Add(candidate);AddHole(candidate);
            }
            var tree=new PolyTree64();
            var clipper=new Clipper64();clipper.AddSubject(new Paths64{outer});
            clipper.AddClip(new Paths64(holes.Select(h=>h.Path)));
            if(!clipper.Execute(ClipType.Difference,FillRule.NonZero,tree))throw new InvalidOperationException("填色区域整理失败");
            var result=FindRegion(tree,location);
            return result;
        }

        private static PolyPath64 FindRegion(PolyPath64 root,Point64 location)
        {
            var node=root;
            while(true)
            {
                PolyPath64 nested=null;
                for(int i=0;i<node.Count;++i)
                {
                    var contains=Clipper.PointInPolygon(location,node[i].Polygon);
                    if(contains==PointInPolygonResult.IsOn)return null;
                    if(contains==PointInPolygonResult.IsInside){nested=node[i];break;}
                }
                if(nested==null)return node.Polygon!=null&&!node.IsHole?node:null;
                node=nested;
            }
        }

        private static int Bucket(double value,double extent)=>Math.Max(0,Math.Min(31,(int)(value/extent*32)));
        private sealed class GapRing
        {
            internal readonly Point[] Points;
            internal readonly double[] Distance;
            internal GapRing(Path64 path)
            {
                Points=path.Select(FromInteger).ToArray();Distance=new double[Points.Length+1];
                for(int i=0;i<Points.Length;++i)
                {var d=Points[(i+1)%Points.Length]-Points[i];Distance[i+1]=Distance[i]+Math.Sqrt(Dot(d,d));}
            }
            internal Point Sample(double distance)
            {
                double length=Distance[Points.Length];distance=(distance%length+length)%length;
                int index=Array.BinarySearch(Distance,distance);
                if(index<0)index=~index-1;
                double t=(distance-Distance[index])/(Distance[index+1]-Distance[index]);
                return Points[index]+(Points[(index+1)%Points.Length]-Points[index])*t;
            }
            internal bool Faces(Point point,double distance,Point toward,double reach)=>
                FacesAway(toward,Sample(distance-reach)-point)&&FacesAway(toward,Sample(distance+reach)-point);
            internal bool FacesTip(Point point,double distance,Point toward,double reach)
            {
                var a=Sample(distance-reach)-point;var b=Sample(distance+reach)-point;
                double squared=Dot(toward,toward);
                return Dot(toward,a)<-0.5*Math.Sqrt(squared*Dot(a,a))&&
                    Dot(toward,b)<-0.5*Math.Sqrt(squared*Dot(b,b));
            }
            internal bool FacesWall(Point point,double distance,Point toward,double reach)
            {
                var a=Sample(distance-reach)-point;var b=Sample(distance+reach)-point;
                double squared=Dot(toward,toward);
                return Dot(toward,a)<=0.25*Math.Sqrt(squared*Dot(a,a))&&
                    Dot(toward,b)<=0.25*Math.Sqrt(squared*Dot(b,b));
            }
        }
        private PolyPath64 CloseRegionGaps(PolyPath64 region,Point click,double radius)
        {
            var paths=new Paths64{region.Polygon};
            for(int i=0;i<region.Count;++i)paths.Add(region[i].Polygon);
            var outlines=paths.Select(path=>new GapRing(path)).ToArray();
            var edgeLocations=new List<(GapRing Ring,int Index)>();
            var local=new VectorFillSolver((float)_minX,(float)_maxX,(float)_minY,(float)_maxY);
            foreach(var ring in outlines)
            {
                local._componentEnd=null;
                for(int i=0;i<ring.Points.Length;++i)
                {
                    int count=local._segments.Count;
                    local.AddSegment(ring.Points[i],ring.Points[(i+1)%ring.Points.Length]);
                    if(local._segments.Count>count)edgeLocations.Add((ring,i));
                }
            }
            local.BuildIndex();
            var rings=paths.Select(path=>new Region(path)).ToArray();
            var holeBins=new List<Region>[32*32];
            foreach(var hole in rings.Skip(1))
                for(int y=Bucket(hole.MinY/Scale,_height);y<=Bucket(hole.MaxY/Scale,_height);++y)
                    for(int x=Bucket(hole.MinX/Scale,_width);x<=Bucket(hole.MaxX/Scale,_width);++x)
                        (holeBins[y*32+x]??=new List<Region>()).Add(hole);
            bool Inside(Point point)
            {
                var p=Quantize(point);
                if(rings[0].Contains(p)!=PointInPolygonResult.IsInside)return false;
                var bucket=holeBins[Bucket(point.Y,_height)*32+Bucket(point.X,_width)];
                if(bucket!=null)foreach(var hole in bucket)
                    if(hole.Contains(p)!=PointInPolygonResult.IsOutside)return false;
                return true;
            }
            var bridges=new List<(Point A,Point B)>();
            var candidates=new List<(Point Point,double Distance)>();
            foreach(var ring in outlines)
                for(int i=0;i<ring.Points.Length;++i)
                {
                    Point point=ring.Points[i];
                    Point previous=ring.Points[(i+ring.Points.Length-1)%ring.Points.Length]-point;
                    Point next=ring.Points[(i+1)%ring.Points.Length]-point;
                    if(Cross(previous,next)<=0)continue;
                    candidates.Clear();int query=local.NewQuery();
                    for(int y=local.CellY(point.Y-radius);y<=local.CellY(point.Y+radius);++y)
                        for(int x=local.CellX(point.X-radius);x<=local.CellX(point.X+radius);++x)
                            for(int cursor=local._offsets[y*local._bins+x];cursor<local._offsets[y*local._bins+x+1];++cursor)
                            {
                                int id=local._cells[cursor];if(local._seen[id]==query)continue;local._seen[id]=query;
                                var edge=local._segments[id];Point axis=edge.B-edge.A;
                                double t=Math.Max(0,Math.Min(1,Dot(point-edge.A,axis)/edge.LengthSquared));
                                Point target=Canonical(edge.A+axis*t),delta=target-point;
                                double distance=Dot(delta,delta);
                                if(distance<=Tolerance*Tolerance||distance>radius*radius)continue;
                                if(!FacesAway(delta,previous)||!FacesAway(delta,next))continue;
                                var location=edgeLocations[id];
                                double along=location.Ring.Distance[location.Index]+
                                    Math.Sqrt(Dot(target-location.Ring.Points[location.Index],target-location.Ring.Points[location.Index]));
                                double gap=Math.Sqrt(distance),arc=Math.Abs(ring.Distance[i]-along);
                                if(ReferenceEquals(ring,location.Ring)&&
                                    Math.Min(arc,ring.Distance[ring.Points.Length]-arc)<=gap*8)continue;
                                bool facing=ring.Faces(point,ring.Distance[i],delta,gap*2)&&
                                    location.Ring.Faces(target,along,delta*(-1),gap*2);
                                if(!facing)
                                {
                                    double reach=gap*0.5;
                                    bool tipToWall=ring.FacesTip(point,ring.Distance[i],delta,gap*2)&&
                                        location.Ring.FacesWall(target,along,delta*(-1),reach) ||
                                        location.Ring.FacesTip(target,along,delta*(-1),gap*2)&&
                                        ring.FacesWall(point,ring.Distance[i],delta,reach);
                                    if(!tipToWall)continue;
                                }
                                candidates.Add((target,distance));
                            }
                    candidates.Sort((a,b)=>a.Distance!=b.Distance?a.Distance.CompareTo(b.Distance):
                        a.Point.X!=b.Point.X?a.Point.X.CompareTo(b.Point.X):a.Point.Y.CompareTo(b.Point.Y));
                    foreach(var candidate in candidates)
                    {
                        Point target=candidate.Point;
                        if(!local.IsGapMinimum(target,point-target)||!Inside((point+target)*0.5))continue;
                        if(local.Nearest(point,target,-1,out Point hit,out int _)&&Key(hit)!=Key(target))continue;
                        bridges.Add((point,target));break;
                    }
                }
            if(bridges.Count==0)return region;
            local._segments=new List<Segment>(_segments);
            local._segmentKeys=new HashSet<(long,long,long,long)>(_segmentKeys);
            local._componentTips.Clear();local._componentTips.AddRange(_componentTips);
            foreach(var bridge in bridges){local._componentEnd=null;local.AddSegment(bridge.A,bridge.B);}
            local.BuildIndex();
            if(local.OnBoundary(click))return null;
            return local.TraceRegion(click);
        }
        private static Point FromInteger(Point64 p)=>new Point(p.X/Scale,p.Y/Scale);
        private static bool FacesAway(Point toward,Point edge)=>
            Dot(toward,edge)<=Tolerance*8*(Math.Sqrt(Dot(toward,toward))+Math.Sqrt(Dot(edge,edge)));
        private bool IsGapMinimum(Point point,Point toward)
        {
            int query=NewQuery();bool touching=false;
            for(int y=CellY(point.Y-Tolerance);y<=CellY(point.Y+Tolerance);++y)
                for(int x=CellX(point.X-Tolerance);x<=CellX(point.X+Tolerance);++x)
                    for(int cursor=_offsets[y*_bins+x];cursor<_offsets[y*_bins+x+1];++cursor)
                    {
                        int id=_cells[cursor];if(_seen[id]==query)continue;_seen[id]=query;
                        var edge=_segments[id];if(!OnSegment(point,edge))continue;
                        touching=true;
                        if(!FacesAway(toward,edge.A-point)||!FacesAway(toward,edge.B-point))return false;
                    }
            return touching;
        }
        private bool CloseLineGaps(IList<LineInformation> input,double radius)
        {
            int originalCount=_segments.Count;
            var tips=new HashSet<(long,long)>();
            foreach(var line in input)
            {
                if(line.DrawElementType!=0||line.Points.Length<2)continue;
                for(int end=0;end<2;++end)
                {
                    int index=end==0?0:line.Points.Length-1,adjacent=end==0?1:index-1;
                    Point point=Normalize(line.Points[index].x,line.Points[index].y);
                    if(point.X<=0||point.X>=_width||point.Y<=0||point.Y>=_height||!tips.Add(Key(point)))continue;
                    Point direction=point-Normalize(line.Points[adjacent].x,line.Points[adjacent].y);
                    double length=Math.Sqrt(Dot(direction,direction));
                    if(length<=Tolerance)continue;
                    Point target=point+direction*(radius/length);
                    if(!Nearest(point,target,-1,out Point hit,out int _))continue;
                    int touching=0,query=NewQuery();
                    for(int y=CellY(point.Y-Tolerance);y<=CellY(point.Y+Tolerance);++y)
                        for(int x=CellX(point.X-Tolerance);x<=CellX(point.X+Tolerance);++x)
                            for(int cursor=_offsets[y*_bins+x];cursor<_offsets[y*_bins+x+1];++cursor)
                            {
                                int id=_cells[cursor];if(_seen[id]==query)continue;_seen[id]=query;
                                if(OnSegment(point,_segments[id]))++touching;
                            }
                    if(touching==1){_componentEnd=null;AddSegment(point,hit);}
                }
            }
            return _segments.Count!=originalCount;
        }
        private static bool Finite(float value)=>!float.IsNaN(value)&&!float.IsInfinity(value);
        private Point Normalize(double x,double y)=>new Point((x-_minX)/_extent,(y-_minY)/_extent);
        [MethodImpl(MethodImplOptions.AggressiveInlining)] private static double Cross(Point a,Point b)=>a.X*b.Y-a.Y*b.X;
        [MethodImpl(MethodImplOptions.AggressiveInlining)] private static double Dot(Point a,Point b)=>a.X*b.X+a.Y*b.Y;
        private static Point64 Quantize(Point p)=>new Point64(Math.Round(p.X*Scale),Math.Round(p.Y*Scale));
        private static (long,long) Key(Point p)=>((long)Math.Round(p.X*Scale),(long)Math.Round(p.Y*Scale));
        private static Point Canonical(Point p){var q=Quantize(p);return new Point(q.X/Scale,q.Y/Scale);}
        private void AddClosedSegments(SerializableV2[] points)
        {
            var seen=new HashSet<(float,float)>();var repeated=new HashSet<(float,float)>();
            foreach(var p in points)if(!seen.Add((p.x,p.y)))repeated.Add((p.x,p.y));
            (float,float,float,float) Edge(SerializableV2 a,SerializableV2 b,out int sign)
            {
                sign=a.x<b.x||a.x==b.x&&a.y<b.y?1:-1;
                return sign>0?(a.x,a.y,b.x,b.y):(b.x,b.y,a.x,a.y);
            }
            Dictionary<(float,float,float,float),int> balance=null;
            if(repeated.Count>=2)
            {
                balance=new Dictionary<(float,float,float,float),int>();
                for(int i=0;i<points.Length;++i)
                {
                    var a=points[i];var b=points[(i+1)%points.Length];
                    if(!repeated.Contains((a.x,a.y))||!repeated.Contains((b.x,b.y)))continue;
                    var key=Edge(a,b,out int sign);balance.TryGetValue(key,out int count);balance[key]=count+sign;
                }
            }
            for(int i=0;i<points.Length;++i)
            {
                var a=points[i];var b=points[(i+1)%points.Length];
                if(balance!=null&&balance.TryGetValue(Edge(a,b,out int _),out int count)&&count==0)
                {_componentEnd=null;continue;}
                AddSegment(Normalize(a.x,a.y),Normalize(b.x,b.y));
            }
        }
        private void AddSegment(Point a,Point b)
        {
            Point delta=b-a;double begin=0,end=1;
            if(!Clip(-delta.X,a.X,ref begin,ref end)||!Clip(delta.X,_width-a.X,ref begin,ref end)||
                !Clip(-delta.Y,a.Y,ref begin,ref end)||!Clip(delta.Y,_height-a.Y,ref begin,ref end))return;
            b=Canonical(a+delta*end);a=Canonical(a+delta*begin);
            var ka=Key(a);var kb=Key(b);if(ka==kb)return;
            Point tip=a.X<b.X||a.X==b.X&&a.Y<b.Y?a:b;
            if(_componentEnd.HasValue&&Key(_componentEnd.Value)==ka)
            {
                Point previous=_componentTips[_componentTips.Count-1];
                if(tip.X<previous.X||tip.X==previous.X&&tip.Y<previous.Y)_componentTips[_componentTips.Count-1]=tip;
            }
            else _componentTips.Add(tip);
            _componentEnd=b;
            if(ka.Item1>kb.Item1 || ka.Item1==kb.Item1&&ka.Item2>kb.Item2){var temp=a;a=b;b=temp;var k=ka;ka=kb;kb=k;}
            if(!_segmentKeys.Add((ka.Item1,ka.Item2,kb.Item1,kb.Item2)))return;
            _segments.Add(new Segment(a,b));
        }
        private static bool Clip(double direction,double distance,ref double begin,ref double end)
        {
            if(Math.Abs(direction)<1e-15)return distance>=0;
            double t=distance/direction;
            if(direction<0){if(t>end)return false;begin=Math.Max(begin,t);}else{if(t<begin)return false;end=Math.Min(end,t);}return true;
        }
        private void BuildIndex()
        {
            _bins=Math.Max(8,Math.Min(512,(int)Math.Ceiling(Math.Sqrt(_segments.Count)*4)));
            _offsets=new int[_bins*_bins+1];
            for(int id=0;id<_segments.Count;++id)
            {
                var walker=new CellWalker(this,_segments[id].A,_segments[id].B);
                while(walker.MoveNext())++_offsets[walker.Cell+1];
            }
            for(int i=1;i<_offsets.Length;++i)_offsets[i]+=_offsets[i-1];
            _cells=new int[_offsets[_offsets.Length-1]];var cursor=(int[])_offsets.Clone();
            for(int id=0;id<_segments.Count;++id)
            {
                var walker=new CellWalker(this,_segments[id].A,_segments[id].B);
                while(walker.MoveNext())_cells[cursor[walker.Cell]++]=id;
            }
            _seen=new int[_segments.Count];
        }
        private int NewQuery()
        {
            if(++_query==int.MaxValue){Array.Clear(_seen,0,_seen.Length);_query=1;}
            return _query;
        }
        private int CellX(double x)=>Math.Max(0,Math.Min(_bins-1,(int)Math.Floor(x/_width*_bins)));
        private int CellY(double y)=>Math.Max(0,Math.Min(_bins-1,(int)Math.Floor(y/_height*_bins)));
        private struct CellWalker
        {
            private readonly int _bins,_endX,_endY,_sx,_sy;
            private readonly double _stepX,_stepY;
            private double _tx,_ty;
            private int _x,_y;
            private bool _first,_done;
            internal int Cell;
            internal double Entry;
            internal CellWalker(VectorFillSolver owner,Point a,Point b)
            {
                _bins=owner._bins;_x=owner.CellX(a.X);_y=owner.CellY(a.Y);_endX=owner.CellX(b.X);_endY=owner.CellY(b.Y);
                double dx=b.X-a.X,dy=b.Y-a.Y;_sx=Math.Sign(dx);_sy=Math.Sign(dy);
                _tx=_sx==0?double.PositiveInfinity:(((_sx>0?_x+1:_x)*owner._width/_bins)-a.X)/dx;
                _ty=_sy==0?double.PositiveInfinity:(((_sy>0?_y+1:_y)*owner._height/_bins)-a.Y)/dy;
                _stepX=_sx==0?double.PositiveInfinity:owner._width/_bins/Math.Abs(dx);
                _stepY=_sy==0?double.PositiveInfinity:owner._height/_bins/Math.Abs(dy);
                _first=true;_done=false;Cell=0;Entry=0;
            }
            internal bool MoveNext()
            {
                if(_done)return false;
                if(_first)_first=false;
                else
                {
                    if(_x==_endX&&_y==_endY){_done=true;return false;}
                    if(_tx<_ty){Entry=_tx;_tx+=_stepX;_x+=_sx;}
                    else if(_ty<_tx){Entry=_ty;_ty+=_stepY;_y+=_sy;}
                    else{Entry=_tx;_tx+=_stepX;_x+=_sx;}
                    if(_x<0||_x>=_bins||_y<0||_y>=_bins){_done=true;return false;}
                }
                Cell=_y*_bins+_x;return true;
            }
        }
        private static bool OnSegment(Point point,Segment s)
        {
            if(point.X<s.MinX-Tolerance||point.X>s.MaxX+Tolerance||point.Y<s.MinY-Tolerance||point.Y>s.MaxY+Tolerance)return false;
            double dx=s.B.X-s.A.X,dy=s.B.Y-s.A.Y,qx=point.X-s.A.X,qy=point.Y-s.A.Y;
            double tolerance=Tolerance*s.Length,along=qx*dx+qy*dy;
            return Math.Abs(dx*qy-dy*qx)<=tolerance&&along>=-tolerance&&along<=s.LengthSquared+tolerance;
        }
        private bool OnBoundary(Point point)
        {
            int query=NewQuery();
            for(int yy=CellY(point.Y-Tolerance);yy<=CellY(point.Y+Tolerance);++yy)
                for(int xx=CellX(point.X-Tolerance);xx<=CellX(point.X+Tolerance);++xx)
                    for(int cursor=_offsets[yy*_bins+xx];cursor<_offsets[yy*_bins+xx+1];++cursor)
                    {
                        int id=_cells[cursor];if(_seen[id]==query)continue;_seen[id]=query;
                        if(OnSegment(point,_segments[id]))return true;
                    }
            return false;
        }
        private bool Nearest(Point start,Point end,int excluded,out Point result,out int segment)
        {
            double best;int found=-1,query=NewQuery();Point hit=end,d=end-start;
            double squared=Dot(d,d),length=Math.Sqrt(squared),parameterTolerance=Tolerance/length;best=1+parameterTolerance;
            double minX=Math.Min(start.X,end.X)-Tolerance,maxX=Math.Max(start.X,end.X)+Tolerance;
            double minY=Math.Min(start.Y,end.Y)-Tolerance,maxY=Math.Max(start.Y,end.Y)+Tolerance;
            Point basis=excluded>=0?_segments[excluded].A:start;
            Point axis=excluded>=0?_segments[excluded].B-basis:d;
            var walker=new CellWalker(this,start,end);
            while(walker.MoveNext())
            {
                if(walker.Entry>best+parameterTolerance)break;
                int x=walker.Cell%_bins,y=walker.Cell/_bins;
                int left=walker.Entry==0?Math.Min(x,CellX(start.X-Tolerance)):x;
                int right=walker.Entry==0?Math.Max(x,CellX(start.X+Tolerance)):x;
                int bottom=walker.Entry==0?Math.Min(y,CellY(start.Y-Tolerance)):y;
                int top=walker.Entry==0?Math.Max(y,CellY(start.Y+Tolerance)):y;
                for(int yy=bottom;yy<=top;++yy)
                    for(int xx=left;xx<=right;++xx)
                        for(int cursor=_offsets[yy*_bins+xx];cursor<_offsets[yy*_bins+xx+1];++cursor)
                        {
                            int id=_cells[cursor];if(id==excluded||_seen[id]==query)continue;_seen[id]=query;
                            var segmentData=_segments[id];
                            if(segmentData.MaxX<minX||segmentData.MinX>maxX||segmentData.MaxY<minY||segmentData.MinY>maxY)continue;
                            double rx=segmentData.B.X-segmentData.A.X,ry=segmentData.B.Y-segmentData.A.Y;
                            double qx=segmentData.A.X-basis.X,qy=segmentData.A.Y-basis.Y;
                            double denominator=axis.X*ry-axis.Y*rx,t,cx,cy;
                            if(denominator!=0)
                            {
                                Point? shared=null;
                                if(excluded>=0)
                                {
                                    var active=_segments[excluded];
                                    if(segmentData.HasEndpoint(active.A))shared=active.A;
                                    else if(segmentData.HasEndpoint(active.B))shared=active.B;
                                }
                                if(shared.HasValue)
                                {cx=shared.Value.X;cy=shared.Value.Y;}
                                else
                                {
                                    double along=(qx*ry-qy*rx)/denominator;
                                    double u=(qx*axis.Y-qy*axis.X)/denominator;
                                    if(u< -Tolerance/segmentData.Length||u>1+Tolerance/segmentData.Length)continue;
                                    if(excluded>=0&&excluded<id){cx=basis.X+axis.X*along;cy=basis.Y+axis.Y*along;}
                                    else{cx=segmentData.A.X+rx*u;cy=segmentData.A.Y+ry*u;}
                                }
                                t=((cx-start.X)*d.X+(cy-start.Y)*d.Y)/squared;
                            }
                            else
                            {
                                double ax=segmentData.A.X-start.X,ay=segmentData.A.Y-start.Y;
                                if(Math.Abs(ax*d.Y-ay*d.X)>Tolerance*length)continue;
                                double a=(ax*d.X+ay*d.Y)/squared;
                                double b=((segmentData.B.X-start.X)*d.X+(segmentData.B.Y-start.Y)*d.Y)/squared;
                                t=a*length>Tolerance?a:b;
                                if(b*length>Tolerance)t=Math.Min(t,b);
                                if(OnSegment(end,segmentData)&&(t*length<=Tolerance||t>1))t=1;
                                cx=start.X+d.X*t;cy=start.Y+d.Y*t;
                            }
                            if(t*length<=Tolerance||t>1+parameterTolerance||t>best)continue;
                            best=t;found=id;hit=new Point(cx,cy);
                        }
            }
            result=Canonical(hit);segment=found;return found>=0;
        }
        private bool Incident(Point point,int anchor,int candidate)
        {
            if(anchor==candidate)return true;
            var a=_segments[Math.Min(anchor,candidate)];var b=_segments[Math.Max(anchor,candidate)];
            if(a.HasEndpoint(point)&&b.HasEndpoint(point))return true;
            Point axis=a.B-a.A,other=b.B-b.A,delta=b.A-a.A;
            double cross=Cross(axis,other);
            if(cross==0)return OnSegment(point,b)&&OnSegment(point,a);
            Point hit;
            if(b.HasEndpoint(a.A))hit=a.A;
            else if(b.HasEndpoint(a.B))hit=a.B;
            else
            {
                double t=Cross(delta,other)/cross,u=Cross(delta,axis)/cross;
                if(t< -Tolerance/a.Length||t>1+Tolerance/a.Length||u< -Tolerance/b.Length||u>1+Tolerance/b.Length)return false;
                hit=a.A+axis*t;
            }
            return Key(hit)==Key(point);
        }
        private static double DirectionCross(Point a,Point b)
        {
            if(a.X==b.X&&a.Y==b.Y||a.X==-b.X&&a.Y==-b.Y)return 0;
            double left=a.X*b.Y,right=a.Y*b.X,result=left-right;
            if(left==0||right==0)return result;
            if(Math.Abs(result)>(Math.Abs(left)+Math.Abs(right))*1e-15)return result;
            return (double)((decimal)a.X*(decimal)b.Y-(decimal)a.Y*(decimal)b.X);
        }
        private State Turn(Point point,Point reverse,int fallback)
        {
            var key=Key(point);
            if(!_junctions.TryGetValue(key,out var outgoing))
            {
                outgoing=new List<Direction>(4);int query=NewQuery();
                if(fallback<0)
                {
                    for(int yy=CellY(point.Y-Tolerance);yy<=CellY(point.Y+Tolerance)&&fallback<0;++yy)
                        for(int xx=CellX(point.X-Tolerance);xx<=CellX(point.X+Tolerance)&&fallback<0;++xx)
                            for(int cursor=_offsets[yy*_bins+xx];cursor<_offsets[yy*_bins+xx+1];++cursor)
                                if(_segments[_cells[cursor]].HasEndpoint(point)){fallback=_cells[cursor];break;}
                }
                for(int yy=CellY(point.Y-Tolerance);yy<=CellY(point.Y+Tolerance);++yy)
                    for(int xx=CellX(point.X-Tolerance);xx<=CellX(point.X+Tolerance);++xx)
                        for(int cursor=_offsets[yy*_bins+xx];cursor<_offsets[yy*_bins+xx+1];++cursor)
                        {
                            int id=_cells[cursor];if(_seen[id]==query)continue;_seen[id]=query;
                            var segment=_segments[id];if(!OnSegment(point,segment)||fallback>=0&&!Incident(point,fallback,id))continue;
                            Point delta=segment.A-point;
                            if(Dot(delta,delta)>Tolerance*Tolerance)
                                outgoing.Add(new Direction(id,false,segment.Axis*(-1)));
                            delta=segment.B-point;
                            if(Dot(delta,delta)>Tolerance*Tolerance)outgoing.Add(new Direction(id,true,segment.Axis));
                        }
                _junctions.Add(key,outgoing);
            }
            Point bestDelta=default;
            int selected=-1,bestHalf=3;bool forward=false;
            foreach(var direction in outgoing)
            {
                Point delta=direction.Delta;
                double x=Dot(reverse,delta),y=-DirectionCross(reverse,delta);
                bool back=x>0&&y==0;
                int half=back?2:(y>0||y==0&&x<0?0:1);
                double turn=-DirectionCross(delta,bestDelta);
                bool same=half==2 || Dot(delta,bestDelta)>0&&
                    turn==0;
                if(half<bestHalf||half==bestHalf&&(!same&&turn>0||same&&direction.Segment<selected))
                {bestHalf=half;bestDelta=delta;selected=direction.Segment;forward=direction.Forward;}
            }
            if(selected<0&&fallback>=0)return new State(point,fallback,Dot(_segments[fallback].B-point,reverse)>0);
            if(selected<0)throw new InvalidOperationException("填色边界连接不一致");
            return new State(point,selected,forward);
        }
        private State Advance(State state)
        {
            var s=_segments[state.Segment];Point point=state.Point,target=state.Forward?s.B:s.A,next=target;
            if(!Nearest(point,target,state.Segment,out next,out int other))
            {
                _tracedEndpoints.Add(Key(target));
                return Turn(point,s.Axis*(state.Forward?1:-1),state.Segment);
            }
            return Turn(next,s.Axis*(state.Forward?-1:1),state.Segment);
        }
        private Path64 Trace(State initial)
        {
            State start=Advance(initial),state=start;_walkVisited.Clear();_walkPath.Clear();_walkSegments.Clear();
            while(true)
            {
                if(_walkVisited.TryGetValue(state,out int first))
                {
                    if(first>0){_walkPath.RemoveRange(0,first);_walkSegments.RemoveRange(0,first);}
                    break;
                }
                var vertex=new Point64(state.X,state.Y);
                bool duplicate=_walkPath.Count!=0&&_walkPath[_walkPath.Count-1]==vertex;
                _walkVisited.Add(state,duplicate?_walkPath.Count-1:_walkPath.Count);
                if(!duplicate){_walkPath.Add(vertex);_walkSegments.Add(state.Segment);}
                else _walkSegments[_walkSegments.Count-1]=state.Segment;
                _tracedEndpoints.Add((state.X,state.Y));
                state=Advance(state);
            }
            int count=_walkPath.Count,write=0;
            for(int i=0;i<count;++i)
                if(_walkSegments[(i+count-1)%count]!=_walkSegments[i])_walkPath[write++]=_walkPath[i];
            if(write>0&&write<count)_walkPath.RemoveRange(write,count-write);
            return _walkPath;
        }
        private static Path64 Bridge(Path64 outer,Path64 hole)
        {
            int start=0;for(int i=1;i<hole.Count;++i)if(hole[i].X>hole[start].X||hole[i].X==hole[start].X&&hole[i].Y<hole[start].Y)start=i;
            Point64 point=hole[start];double nearest=double.PositiveInfinity;int edge=-1;
            for(int i=0;i<outer.Count;++i)
            {
                var a=outer[i];var b=outer[(i+1)%outer.Count];if((a.Y>point.Y)==(b.Y>point.Y))continue;
                double x=a.X+(double)(point.Y-a.Y)*(b.X-a.X)/(b.Y-a.Y);
                if(x>=point.X&&x<nearest){nearest=x;edge=i;}
            }
            if(edge<0)throw new InvalidOperationException("填色孔洞连接失败");
            var bridge=new Point64(Math.Round(nearest),point.Y);var result=new Path64(outer.Count+hole.Count+4);
            for(int i=0;i<=edge;++i)result.Add(outer[i]);result.Add(bridge);
            for(int i=0;i<=hole.Count;++i)result.Add(hole[(start+i)%hole.Count]);result.Add(bridge);
            for(int i=edge+1;i<outer.Count;++i)result.Add(outer[i]);return result;
        }
    }
}
