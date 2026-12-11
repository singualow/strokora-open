using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Linq;
using System.Threading;
using System.Threading.Tasks;
using Strokora.Drawing.Core;
using UnityEngine;
using Ink = Strokora.GameBridge.VirtualComposition.LayerInkDisplay;

namespace Strokora.GameBridge
{
    internal static partial class VirtualBoard
    {
        private sealed class LayerDisplay
        {
            internal int Layer, Offset, Contour;
            internal Stroke[] Strokes;
            internal readonly CancellationTokenSource Cancellation = new CancellationTokenSource();
            internal Task<Ink[]> Work;
            internal readonly List<(Stroke Stroke, DrawingPoint[] Contour)> Staged = new List<(Stroke, DrawingPoint[])>();
        }

        private static void InitializeInk(Stroke stroke)
        {
            var contours = VirtualComposition.MaskedContours(stroke.Line, stroke.Action.Mask);
            stroke.Ink = new Ink { Opaque = contours, Translucent = contours };
        }

        private static void InvalidateDisplay(Board b, int layer)
        {
            b.DirtyDisplays.Add(layer);
            if (b.PreparingDisplay?.Layer == layer) b.PreparingDisplay.Cancellation.Cancel();
        }

        private static void AdvanceDisplays(Board b)
        {
            if (b.PreparingDisplay == null && b.DirtyDisplays.Count != 0)
            {
                int id = b.DirtyDisplays.Contains(b.Selected) ? b.Selected : b.DirtyDisplays.First();
                b.DirtyDisplays.Remove(id);
                if (b.Layers.Any(layer => layer.Id == id))
                {
                    var strokes = b.Strokes.Where(s => !s.Deleted && s.Action.LayerId == id).ToArray();
                    var frozen = strokes.Select(s => (s.Line, s.Action)).ToArray();
                    var job = new LayerDisplay { Layer = id, Strokes = strokes };
                    var token = job.Cancellation.Token;
                    try { job.Work = Task.Run(() => Ink.Prepare(frozen, token), token); }
                    catch { job.Cancellation.Dispose(); throw; }
                    b.PreparingDisplay = job;
                }
            }
            var display = b.PreparingDisplay;
            if (display == null || !display.Work.IsCompleted) return;
            try
            {
                var result = display.Work.GetAwaiter().GetResult();
                if (!display.Cancellation.IsCancellationRequested)
                {
                    var timer = Stopwatch.StartNew();
                    while (display.Offset < result.Length)
                    {
                        var stroke = display.Strokes[display.Offset];
                        var ink = result[display.Offset];
                        if (display.Contour == 0) ReuseContours(stroke.Ink, ink);
                        int opaque = ink.Opaque?.Length ?? 0;
                        int total = opaque + (ReferenceEquals(ink.Opaque, ink.Translucent) ? 0 : ink.Translucent?.Length ?? 0);
                        while (display.Contour < total)
                        {
                            int index = display.Contour++;
                            var contour = index < opaque ? ink.Opaque[index] : ink.Translucent[index - opaque];
                            if (CreateMissingPart(b, stroke, contour))
                                display.Staged.Add((stroke, contour));
                            if (timer.Elapsed.TotalMilliseconds >= 2) return;
                        }
                        ++display.Offset;
                        display.Contour = 0;
                        if (timer.Elapsed.TotalMilliseconds >= 2) return;
                    }
                    for (int i = 0; i < result.Length; ++i)
                    {
                        var stroke = display.Strokes[i];
                        stroke.Ink = result[i];
                        ApplyAppearance(b, stroke);
                        PruneParts(stroke);
                    }
                    display.Staged.Clear();
                }
            }
            catch (OperationCanceledException) when (display.Cancellation.IsCancellationRequested) {}
            catch (Exception e)
            {
                b.Error = "虚拟图层预览失败：" + e.Message;
                UnityEngine.Debug.LogError("[咕咕插件] " + b.Error);
            }
            DiscardDisplay(b, display);
        }

        private static void ReuseContours(Ink previous, Ink next)
        {
            if (previous == null) return;
            static DrawingPoint[][] Reuse(DrawingPoint[][] old, DrawingPoint[][] current)
            {
                if (old == null || current == null || old.Length != current.Length) return current;
                for (int i = 0; i < old.Length; ++i)
                {
                    if (old[i].Length != current[i].Length) return current;
                    for (int j = 0; j < old[i].Length; ++j)
                        if (old[i][j].x != current[i][j].x || old[i][j].y != current[i][j].y) return current;
                }
                return old;
            }
            bool same = ReferenceEquals(next.Opaque, next.Translucent);
            next.Opaque = Reuse(previous.Opaque, next.Opaque);
            next.Translucent = same ? next.Opaque : Reuse(previous.Translucent, next.Translucent);
        }

        private static void DiscardDisplay(Board b, LayerDisplay display)
        {
            foreach (var (stroke, contour) in display.Staged)
                RemovePart(stroke, contour);
            display.Cancellation.Dispose();
            b.PreparingDisplay = null;
        }

        private static void PruneParts(Stroke stroke)
        {
            if (stroke.Parts.Count == 0) return;
            foreach (var contour in stroke.Parts.Keys.ToArray())
                if (Array.IndexOf(stroke.Ink.Opaque ?? Array.Empty<DrawingPoint[]>(), contour) < 0 &&
                    Array.IndexOf(stroke.Ink.Translucent ?? Array.Empty<DrawingPoint[]>(), contour) < 0)
                    RemovePart(stroke, contour);
        }

        private static void RemovePart(Stroke stroke, DrawingPoint[] contour)
        {
            if (!stroke.Parts.TryGetValue(contour, out var drawable)) return;
            stroke.Parts.Remove(contour);
            if (drawable == null) return;
            drawable.gameObject.SetActive(false);
            UnityEngine.Object.Destroy(drawable.gameObject);
        }

        private static bool CreateMissingPart(Board b, Stroke stroke, DrawingPoint[] contour)
        {
            if (stroke.Parts.TryGetValue(contour, out var drawable) && drawable != null) return false;
            stroke.Parts[contour] = SpawnPreview(b, stroke, contour);
            return true;
        }

        private static void FinishPenDisplay(DrawModule module, DrawableLine source)
        {
            var b = _board;
            if (!Owns(module) || b.Closed || !b.ActiveStrokes.TryGetValue(source, out var action)) return;
            for (int i = b.PublishingPen.Count - 1; i >= 0; --i)
            {
                var stroke = b.PublishingPen[i];
                if (!ReferenceEquals(stroke.Action, action)) continue;
                stroke.WaitingForPen = false;
                b.PublishingPen.RemoveAt(i);
                try { ApplyAppearance(b, stroke); }
                catch (Exception e)
                {
                    b.Error = "虚拟笔迹预览失败：" + e.Message;
                    UnityEngine.Debug.LogError("[咕咕插件] " + b.Error);
                }
            }
        }

        internal static bool? LassoHitsDisplay(DrawModule module, DrawableElement source, Func<DrawableElement, bool> hits)
        {
            if (!Owns(module) || !_board.Objects.TryGetValue(source, out var stroke)) return null;
            if (stroke.Deleted || stroke.Action.LayerId != _board.Selected || stroke.Action.Eraser || stroke.WaitingForPen) return false;
            if (source.GetGenericRenderer().enabled) return null;
            foreach (var part in stroke.Parts.Values) {
                if (part == null || !part.gameObject.activeInHierarchy || !part.GetGenericRenderer().enabled) continue;
                if (hits(part)) return true;
            }
            return false;
        }

        private static void ApplyAppearance(Board b, Stroke stroke)
        {
            var layer = b.Layers.Find(l => l.Id == stroke.Action.LayerId);
            int opacity = layer?.Opacity ?? 100;
            bool visible = !stroke.Deleted && layer?.IsVisible == true && opacity > 0 && stroke.Drawable != null;
            if (visible && stroke.Ink == null && stroke.Action.Mask != null && !stroke.Action.Eraser && !stroke.WaitingForPen)
                InitializeInk(stroke);
            var contours = stroke.Ink?.ContoursAt(layer);
            bool showInk = visible && !stroke.Action.Eraser && !stroke.WaitingForPen;
            if (stroke.Drawable != null && !stroke.Deleted)
            {
                var source = stroke.Drawable;
                if (source.gameObject.activeSelf != visible) source.gameObject.SetActive(visible);
                if (visible)
                {
                    SetInkRenderer(source, showInk && contours == null, source.RGBColor, opacity);
                }
            }
            if (showInk && contours != null)
                foreach (var contour in contours)
                    CreateMissingPart(b, stroke, contour);
            foreach (var part in stroke.Parts)
            {
                var drawable = part.Value;
                if (drawable == null) continue;
                bool show = showInk && contours != null && Array.IndexOf(contours, part.Key) >= 0;
                if (drawable.gameObject.activeSelf != show) drawable.gameObject.SetActive(show);
                if (show) SetInkRenderer(drawable, true, stroke.Drawable.RGBColor, opacity);
            }
        }

        private static void SetInkRenderer(DrawableElement drawable, bool show, Color tint, int opacity)
        {
            tint = LayerTint(tint, opacity);
            void Set(Shapes.ShapeRenderer renderer)
            {
                if (renderer.enabled != show) renderer.enabled = show;
                if (show && renderer.Color != tint) renderer.Color = tint;
            }
            Set(drawable.GetGenericRenderer());
            if (drawable is DrawableShape shape && shape.DrawType == DrawElementT.Fill && shape.OutlinePolyLine != null)
                Set(shape.OutlinePolyLine);
        }

        internal static Color LayerTint(Color color, int opacity)
        {
            color.a *= opacity / 100f;
            return color;
        }

        private static void UpdateAppearance(Board b, int? layer = null)
        {
            foreach (var stroke in b.Strokes)
                if (layer == null || stroke.Action.LayerId == layer) ApplyAppearance(b, stroke);
        }

        private static void StopDisplays(Board b)
        {
            var display = b.PreparingDisplay;
            if (display != null)
            {
                display.Cancellation.Cancel();
                try { display.Work.GetAwaiter().GetResult(); }
                catch (OperationCanceledException) {}
                catch (Exception e) { UnityEngine.Debug.LogError("[咕咕插件] 虚拟图层预览失败：" + e); }
                DiscardDisplay(b, display);
            }
            b.DirtyDisplays.Clear();
            b.PublishingPen.Clear();
            foreach (var stroke in b.Strokes)
                foreach (var contour in stroke.Parts.Keys.ToArray()) RemovePart(stroke, contour);
        }
    }
}
