// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QVariantMap>
#include <QVector>
#include <algorithm>
#include <cmath>

namespace Ms {

// A take maps *written* ticks to the original recording. The sequencer adds
// the repeat pass and the transport speed only after choosing the take.
class ReferenceAlignment final {
    struct Point { int tick; double ms; };
    QVector<Point> points;

    template<class X, class Y>
    double interpolate(double at, X x, Y y) const {
        if (points.size()<2) return 0.;
        if (at>=x(points.back())) return y(points.back());
        const auto right=std::upper_bound(points.cbegin()+1,points.cend(),at,
                           [x](double v,const Point& p){ return v<x(p); });
        const auto& a=*(right-1);
        const auto& b=*right;
        return y(a)+(at-x(a))*(y(b)-y(a))/(x(b)-x(a));
    }
public:
    ReferenceAlignment() = default;
    explicit ReferenceAlignment(const QVariantMap& clip) {
        const auto anchors=clip.value("anchors").toList();
        points.reserve(anchors.size()+2);
        points.push_back({clip.value("start").toInt(),clip.value("from").toDouble()});
        for (const auto& item:anchors) {
            const auto anchor=item.toMap();
            points.push_back({anchor.value("tick").toInt(),anchor.value("ms").toDouble()});
        }
        points.push_back({clip.value("end").toInt(),clip.value("until").toDouble()});
        for (int i=0;i<points.size();++i) {
            const auto& p=points[i];
            if (!std::isfinite(p.ms) || (i && (p.tick<=points[i-1].tick || p.ms<=points[i-1].ms))) {
                points.clear();
                break;
            }
        }
    }
    bool valid() const { return points.size()>=2; }
    double milliseconds(double tick) const {
        return interpolate(tick,[](const Point& p){ return p.tick; },[](const Point& p){ return p.ms; });
    }
    double tick(double ms) const {
        return interpolate(ms,[](const Point& p){ return p.ms; },[](const Point& p){ return p.tick; });
    }
    void appendBoundaries(QVector<int>& ticks,int start,int end) const {
        for (const auto& p:points)
            if (p.tick>start && p.tick<end) ticks.append(p.tick);
    }
};
} // namespace Ms
