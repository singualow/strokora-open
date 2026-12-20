using System;
using System.Collections.Generic;
using Clipper2Lib;
using UnityEngine;

namespace Strokora.GameBridge
{
    internal static partial class FillBridge
    {
        private sealed partial class GameDrawingAdapter
        {
            private NativeFillContext _selectionContext;
            private PathD _outline;
            private List<Vector2> _contour;
            private GradientOutline _previewOutline;
            private bool _tracing;

            private void ClearSelection()
            {
                _previewOutline?.Remove();
                _previewOutline=null;
                _selectionContext=null;
                _outline=null;
                _contour=null;
                _tracing=false;
            }

            private void SelectionPress(DrawModule module,Vector2 point)
            {
                if (_selectionContext!=null && !_selectionContext.IsCurrent()) ClearSelection();
                if (_tracing) return;
                if (_contour!=null)
                {
                    if (Clipper.PointInPolygon(new PointD(point.x,point.y),_outline,7)==PointInPolygonResult.IsOutside)
                        return;
                    BeginGradient(module,point,_contour);
                    return;
                }
                module.DrawSurface.ForceInit();
                _selectionContext=new NativeFillContext(module);
                _outline=new PathD {new PointD(point.x,point.y)};
                _tracing=true;
            }

            private void TraceSelection(DrawModule module)
            {
                float unit=Unit(module);
                bool released=DrawInput.GetPrimaryUp() || !DrawInput.GetPrimary();
                if (module.GetWorldCoordsIfOverDrawSurface(out var point))
                {
                    var last=_outline[_outline.Count-1];
                    double dx=point.x-last.x,dy=point.y-last.y;
                    if (dx*dx+dy*dy>unit*unit*(released ? .25 : 4))
                    {
                        _outline.Add(new PointD(point.x,point.y));
                    }
                }
                if (!released)
                {
                    if (_outline.Count>1) (_previewOutline??=new GradientOutline()).Show(_outline,false);
                    return;
                }
                _tracing=false;

                while (_outline.Count>3)
                {
                    var a=_outline[0];
                    var b=_outline[_outline.Count-1];
                    double dx=b.x-a.x,dy=b.y-a.y;
                    if (dx*dx+dy*dy>16*unit*unit) break;
                    _outline.RemoveAt(_outline.Count-1);
                }
                var path=Clipper.SimplifyPath(_outline,unit*.6);
                PathsD rings;
                if (module is ComicDrawModule)
                {
                    var panel=module.GetLineParent().GetComponentInParent<ComicPanel>();
                    if (panel==null || !panel.TryGetWorldCorners(out var corners)) { ClearSelection(); return; }
                    var frame=new PathD();
                    foreach (var corner in corners) frame.Add(new PointD(corner.x,corner.y));
                    rings=Clipper.Intersect(new PathsD {path},new PathsD {frame},FillRule.EvenOdd,7);
                }
                else rings=Clipper.Union(new PathsD {path},null,FillRule.EvenOdd,7);
                if (rings.Count!=1 || Math.Abs(Clipper.Area(rings[0]))<9*unit*unit)
                {
                    ClearSelection();
                    Report(module,"请重新圈出一个不交叉的选区");
                    return;
                }
                _outline=rings[0];
                if (Clipper.Area(_outline)<0) _outline.Reverse();
                _contour=_outline.ConvertAll(p=>new Vector2((float)p.x,(float)p.y));
                (_previewOutline??=new GradientOutline()).Show(_outline,true);
            }
        }
    }
}
