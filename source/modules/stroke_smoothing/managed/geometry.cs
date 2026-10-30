using System;
using UnityEngine;

namespace Strokora.GameBridge
{
    internal sealed class StrokeSmoothingWindow
    {
        internal const int ConTailPoints = 8;
        private const int ConCapacity = ConTailPoints * 4 + 1;
        private const float ConMinimumSegment = 0.000001f;
        private readonly Vector2[] _raw = new Vector2[ConCapacity];
        private readonly float[] _arc = new float[ConCapacity];
        private readonly float[] _turnWeight = new float[ConCapacity];

        internal int Count { get; private set; }
        internal int TailPoints { get; private set; } = ConTailPoints;

        internal void Reset(float strength = 1f)
        {
            Count = 0;
            TailPoints = ConTailPoints;
            if (strength > 1f && strength <= 2f)
                TailPoints += (int)Math.Ceiling(ConTailPoints * (strength - 1f));
        }

        internal bool Append(Vector2 point)
        {
            if (!Finite(point.x) || !Finite(point.y))
                return false;
            int capacity = TailPoints * 2 + 1;
            if (Count == capacity)
                Array.Copy(_raw, 1, _raw, 0, capacity - 1);
            else
                ++Count;
            _raw[Count - 1] = point;
            _arc[0] = 0f;
            for (int index = 1; index < Count; ++index)
            {
                float distance = Vector2.Distance(_raw[index - 1], _raw[index]);
                if (!Finite(distance) || !Finite(_arc[index - 1] + distance))
                    return false;
                _arc[index] = _arc[index - 1] + distance;
            }
            for (int index = 0; index < Count; ++index)
                _turnWeight[index] = TurnWeight(index);
            return true;
        }

        internal Vector2 Position(int index, float strength)
        {
            Vector2 center = _raw[index];
            if (!(strength > 0f && strength <= 2f) || index <= 0 || index >= Count - 1 || _turnWeight[index] <= 0f)
                return center;

            float baseStrength = Math.Min(strength, 1f);
            float rangeScale = Math.Max(strength, 1f);
            float radius = (0.05f + 0.15f * baseStrength) * rangeScale;
            int first = index, last = index;
            while (first > 0 && _arc[index] - _arc[first - 1] <= radius)
            {
                --first;
                if (_turnWeight[first] <= 0f)
                    break;
            }
            while (last < Count - 1 && _arc[last + 1] - _arc[index] <= radius)
            {
                ++last;
                if (_turnWeight[last] <= 0f)
                    break;
            }
            if (last - first < 3)
                return center;

            double s0 = 0, s1 = 0, s2 = 0, s3 = 0, s4 = 0;
            double x0 = 0, x1 = 0, x2 = 0, y0 = 0, y1 = 0, y2 = 0;
            for (int sample = first; sample <= last; ++sample)
            {
                double t = (_arc[sample] - _arc[index]) / radius;
                double t2 = t * t;
                double weight = Math.Exp(-2 * t2);
                float spacing = sample == first ? _arc[sample + 1] - _arc[sample] :
                    sample == last ? _arc[sample] - _arc[sample - 1] :
                    (_arc[sample + 1] - _arc[sample - 1]) * 0.5f;
                weight *= spacing / radius;
                Vector2 delta = _raw[sample] - center;
                s0 += weight; s1 += weight * t; s2 += weight * t2;
                s3 += weight * t2 * t; s4 += weight * t2 * t2;
                x0 += weight * delta.x; x1 += weight * t * delta.x; x2 += weight * t2 * delta.x;
                y0 += weight * delta.y; y1 += weight * t * delta.y; y2 += weight * t2 * delta.y;
            }
            double c0 = s2 * s4 - s3 * s3;
            double c1 = s2 * s3 - s1 * s4;
            double c2 = s1 * s3 - s2 * s2;
            double determinant = s0 * c0 + s1 * c1 + s2 * c2;
            if (!(determinant > 0.00000001 * s0 * s2 * s4))
                return center;
            var offset = new Vector2((float)((c0 * x0 + c1 * x1 + c2 * x2) / determinant),
                (float)((c0 * y0 + c1 * y1 + c2 * y2) / determinant));

            Vector2 tangent = _raw[last] - _raw[first];
            float tangentLength = tangent.magnitude;
            if (!(tangentLength > ConMinimumSegment))
                return center;
            tangent /= tangentLength;
            offset -= tangent * Vector2.Dot(offset, tangent);
            float distanceToFit = offset.magnitude;
            if (!(distanceToFit > ConMinimumSegment) || !Finite(distanceToFit))
                return center;
            float maximumOffset = baseStrength * (0.008f + 0.032f * baseStrength) * rangeScale;
            float shift = Math.Min(Math.Min(strength * _turnWeight[index], 1f) * distanceToFit, maximumOffset);
            return center + offset * (shift / distanceToFit);
        }

        private float TurnWeight(int index)
        {
            if (index <= 0 || index >= Count - 1)
                return 0f;
            Vector2 incoming = _raw[index] - _raw[Math.Max(0, index - 2)];
            Vector2 outgoing = _raw[Math.Min(Count - 1, index + 2)] - _raw[index];
            float incomingLength = incoming.magnitude, outgoingLength = outgoing.magnitude;
            if (incomingLength <= ConMinimumSegment || outgoingLength <= ConMinimumSegment)
                return 0f;
            float cosine = Vector2.Dot(incoming / incomingLength, outgoing / outgoingLength);
            return Mathf.Clamp01((cosine - 0.5f) / 0.44f);
        }

        private static bool Finite(float value) => !float.IsNaN(value) && !float.IsInfinity(value);
    }
}
