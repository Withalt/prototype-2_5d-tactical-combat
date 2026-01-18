#pragma once

#include <SFML/Graphics.hpp>
#include <algorithm>
#include <cmath>

inline float Clamp(float v, float lo, float hi) {
    return std::max(lo, std::min(v, hi));
}

inline float Lerp(float a, float b, float t) {
    return a + (b - a) * t;
}

inline sf::Vector2f Lerp(const sf::Vector2f& a, const sf::Vector2f& b, float t) {
    return a + (b - a) * t;
}

inline float Dot(const sf::Vector2f& a, const sf::Vector2f& b) {
    return a.x * b.x + a.y * b.y;
}

inline float Len(const sf::Vector2f& v) {
    return std::sqrt(v.x * v.x + v.y * v.y);
}

inline sf::Vector2f Norm(const sf::Vector2f& v) {
    float len = Len(v);
    if (len <= 0.000001f) {
        return sf::Vector2f(1.0f, 0.0f);
    }
    return sf::Vector2f(v.x / len, v.y / len);
}

inline float EaseOutQuad(float t) {
    return 1.0f - (1.0f - t) * (1.0f - t);
}

inline sf::Vector2f Normalize(const sf::Vector2f& v) {
    float len = std::sqrt(v.x * v.x + v.y * v.y);
    if (len <= 0.0001f) {
        return sf::Vector2f(0.0f, 0.0f);
    }
    return sf::Vector2f(v.x / len, v.y / len);
}

inline sf::Vector2f Perp(const sf::Vector2f& v) {
    return sf::Vector2f(-v.y, v.x);
}

inline float DistSqPointToSegment(const sf::Vector2f& p, const sf::Vector2f& a, const sf::Vector2f& b, float& outT) {
    sf::Vector2f ab = b - a;
    float denom = Dot(ab, ab);
    float t = 0.0f;
    if (denom > 0.000001f) {
        t = Dot(p - a, ab) / denom;
    }
    outT = Clamp(t, 0.0f, 1.0f);
    sf::Vector2f c = a + ab * outT;
    sf::Vector2f d = p - c;
    return Dot(d, d);
}

inline bool SegmentHitsActorCircle(const sf::Vector2f& a, const sf::Vector2f& b, const sf::Vector2f& center, float radius, float& outT) {
    float t = 0.0f;
    float distSq = DistSqPointToSegment(center, a, b, t);
    if (distSq <= radius * radius) {
        outT = t;
        return true;
    }
    return false;
}

inline bool SegmentIntersectsRect(const sf::Vector2f& p0, const sf::Vector2f& p1, const sf::FloatRect& r, float& outT) {
    float tmin = 0.0f;
    float tmax = 1.0f;
    float dx = p1.x - p0.x;
    float dy = p1.y - p0.y;

    auto clip = [&](float denom, float numer) -> bool {
        if (std::abs(denom) < 1e-6f) {
            return numer <= 0.0f;
        }
        float t = numer / denom;
        if (denom > 0.0f) {
            if (t > tmax) return false;
            if (t > tmin) tmin = t;
        } else {
            if (t < tmin) return false;
            if (t < tmax) tmax = t;
        }
        return true;
    };

    if (!clip(-dx, p0.x - r.left)) return false;
    if (!clip(dx, r.left + r.width - p0.x)) return false;
    if (!clip(-dy, p0.y - r.top)) return false;
    if (!clip(dy, r.top + r.height - p0.y)) return false;

    outT = tmin;
    return true;
}
