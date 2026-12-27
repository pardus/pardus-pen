#include "utils/StrokeRecognition.h"
#include "widgets/DrawingWidget.h"
#include <vector>

namespace {

float PointDist(const QPointF &a, const QPointF &b) {
    return static_cast<float>(std::hypot(b.x() - a.x(), b.y() - a.y()));
}

float PolygonArea(const std::vector<QPointF> &poly) {
    const int n = static_cast<int>(poly.size());
    if (n < 3)
        return 0.0f;
    double twiceArea = 0.0;
    for (int i = 0; i < n; ++i) {
        const QPointF &a = poly[i];
        const QPointF &b = poly[(i + 1) % n];
        twiceArea += a.x() * b.y() - b.x() * a.y();
    }
    return static_cast<float>(std::abs(twiceArea) * 0.5);
}

float TriangleArea3(const QPointF &a, const QPointF &b, const QPointF &c) {
    return static_cast<float>(
        std::abs((b.x() - a.x()) * (c.y() - a.y()) - (b.y() - a.y()) * (c.x() - a.x())) * 0.5
    );
}

std::vector<QPointF> SmoothStrokePoints(const std::vector<QPointF> &pts, bool closed, int passes) {
    const int n = static_cast<int>(pts.size());
    if (n < 5)
        return pts;
    std::vector<QPointF> cur = pts;
    std::vector<QPointF> nxt(pts.size());
    for (int pass = 0; pass < passes; ++pass) {
        nxt = cur;
        for (int i = 0; i < n; ++i) {
            if (i == 0 || i == n - 1) {
                if (closed && n >= 3) {
                    const QPointF &p0 = cur[n - 2];
                    const QPointF &p1 = cur[i];
                    const QPointF &p2 = cur[1];
                    nxt[i] = QPointF((p0.x() + 2.0 * p1.x() + p2.x()) * 0.25,
                                     (p0.y() + 2.0 * p1.y() + p2.y()) * 0.25);
                }
                continue;
            }
            nxt[i] = QPointF((cur[i - 1].x() + 2.0 * cur[i].x() + cur[i + 1].x()) * 0.25,
                             (cur[i - 1].y() + 2.0 * cur[i].y() + cur[i + 1].y()) * 0.25);
        }
        cur.swap(nxt);
    }
    return cur;
}

std::vector<QPointF> BuildConvexHull(const std::vector<QPointF> &input) {
    if (input.size() < 3)
        return {};
    std::vector<QPointF> sorted = input;
    std::sort(sorted.begin(), sorted.end(), [](const QPointF &a, const QPointF &b) {
        return a.x() < b.x() || (a.x() == b.x() && a.y() < b.y());
    });
    auto cross = [](const QPointF &o, const QPointF &a, const QPointF &b) {
        return (a.x() - o.x()) * (b.y() - o.y()) - (a.y() - o.y()) * (b.x() - o.x());
    };
    std::vector<QPointF> hull;
    hull.reserve(sorted.size() * 2);
    for (const QPointF &p : sorted) {
        while (hull.size() >= 2 &&
               cross(hull[hull.size() - 2], hull[hull.size() - 1], p) <= 0.0) {
            hull.pop_back();
        }
        hull.push_back(p);
    }
    const size_t lowerSize = hull.size() + 1;
    for (int i = static_cast<int>(sorted.size()) - 2; i >= 0; --i) {
        const QPointF &p = sorted[static_cast<size_t>(i)];
        while (hull.size() >= lowerSize &&
               cross(hull[hull.size() - 2], hull[hull.size() - 1], p) <= 0.0) {
            hull.pop_back();
        }
        hull.push_back(p);
    }
    if (!hull.empty())
        hull.pop_back();
    return hull;
}

// Visvalingam-Whyatt simplification on a closed convex polygon.
std::vector<QPointF> SimplifyHullToK(const std::vector<QPointF> &hull, int targetK) {
    std::vector<QPointF> poly = hull;
    while (static_cast<int>(poly.size()) > targetK) {
        const int m = static_cast<int>(poly.size());
        float minArea = TriangleArea3(poly[m - 1], poly[0], poly[1]);
        int minIdx = 0;
        for (int i = 1; i < m; ++i) {
            const float a = TriangleArea3(poly[(i - 1 + m) % m], poly[i], poly[(i + 1) % m]);
            if (a < minArea) {
                minArea = a;
                minIdx = i;
            }
        }
        poly.erase(poly.begin() + minIdx);
    }
    return poly;
}

float PointToSegmentDist(const QPointF &p, const QPointF &a, const QPointF &b, float *outT) {
    const double dx = b.x() - a.x();
    const double dy = b.y() - a.y();
    const double len2 = dx * dx + dy * dy;
    if (len2 <= 1e-8) {
        if (outT)
            *outT = 0.0f;
        return PointDist(p, a);
    }
    const double rawT = ((p.x() - a.x()) * dx + (p.y() - a.y()) * dy) / len2;
    const double t = std::clamp(rawT, 0.0, 1.0);
    if (outT)
        *outT = static_cast<float>(t);
    return PointDist(p, QPointF(a.x() + t * dx, a.y() + t * dy));
}

struct Line2D {
    double cx = 0.0;
    double cy = 0.0;
    double ux = 1.0;
    double uy = 0.0;
};

bool FitLineTLS(const std::vector<QPointF> &pts, Line2D &outLine) {
    const int n = static_cast<int>(pts.size());
    if (n < 2)
        return false;
    double cx = 0.0;
    double cy = 0.0;
    for (const QPointF &p : pts) {
        cx += p.x();
        cy += p.y();
    }
    cx /= n;
    cy /= n;
    double sxx = 0.0;
    double syy = 0.0;
    double sxy = 0.0;
    for (const QPointF &p : pts) {
        const double dx = p.x() - cx;
        const double dy = p.y() - cy;
        sxx += dx * dx;
        syy += dy * dy;
        sxy += dx * dy;
    }
    if (sxx + syy <= 1e-8)
        return false;
    const double angle = 0.5 * std::atan2(2.0 * sxy, sxx - syy);
    outLine.cx = cx;
    outLine.cy = cy;
    outLine.ux = std::cos(angle);
    outLine.uy = std::sin(angle);
    return true;
}

bool IntersectLines(const Line2D &l1, const Line2D &l2, QPointF &outPt) {
    const double den = l1.ux * l2.uy - l1.uy * l2.ux;
    if (std::fabs(den) < 1e-4)
        return false;
    const double t = ((l2.cx - l1.cx) * l2.uy - (l2.cy - l1.cy) * l2.ux) / den;
    outPt = QPointF(l1.cx + t * l1.ux, l1.cy + t * l1.uy);
    return true;
}

struct PolygonFitMetrics {
    float meanDistNorm = 1.0f;
    float p90DistNorm = 1.0f;
    float perimeter = 0.0f;
    std::vector<float> edgeCoverage;
    std::vector<std::vector<QPointF>> edgePoints;
};

PolygonFitMetrics ComputePolygonMetrics(const std::vector<QPointF> &pts,
                                        const std::vector<QPointF> &poly) {
    PolygonFitMetrics metrics;
    const int k = static_cast<int>(poly.size());
    const int n = static_cast<int>(pts.size());
    if (k < 3 || n == 0)
        return metrics;
    float perim = 0.0f;
    for (int i = 0; i < k; ++i)
        perim += PointDist(poly[i], poly[(i + 1) % k]);
    if (perim <= 1e-4f)
        return metrics;

    constexpr int NUM_BINS = 5;
    metrics.perimeter = perim;
    metrics.edgePoints.resize(static_cast<size_t>(k));
    std::vector<std::array<bool, NUM_BINS>> edgeBins(static_cast<size_t>(k));
    std::vector<float> dists;
    dists.reserve(pts.size());
    double distSum = 0.0;

    for (const QPointF &p : pts) {
        float bestD = 0.0f;
        int bestE = 0;
        float bestT = 0.0f;
        for (int e = 0; e < k; ++e) {
            float t = 0.0f;
            const float d = PointToSegmentDist(p, poly[e], poly[(e + 1) % k], &t);
            if (e == 0 || d < bestD) {
                bestD = d;
                bestE = e;
                bestT = t;
            }
        }
        dists.push_back(bestD);
        distSum += bestD;
        metrics.edgePoints[static_cast<size_t>(bestE)].push_back(p);
        const int bin = std::min(NUM_BINS - 1, static_cast<int>(bestT * NUM_BINS));
        edgeBins[static_cast<size_t>(bestE)][static_cast<size_t>(bin)] = true;
    }

    std::sort(dists.begin(), dists.end());
    metrics.meanDistNorm = static_cast<float>((distSum / n) / perim);
    const size_t p90Idx = static_cast<size_t>(0.9 * static_cast<double>(n - 1));
    metrics.p90DistNorm = dists[p90Idx] / perim;
    metrics.edgeCoverage.resize(static_cast<size_t>(k));
    for (int e = 0; e < k; ++e) {
        int hit = 0;
        for (int b = 0; b < NUM_BINS; ++b) {
            if (edgeBins[static_cast<size_t>(e)][static_cast<size_t>(b)])
                ++hit;
        }
        metrics.edgeCoverage[static_cast<size_t>(e)] =
            static_cast<float>(hit) / static_cast<float>(NUM_BINS);
    }
    return metrics;
}

} // namespace

bool resample(const QMap<long long, QPointF> &points, StrokeVariables &variables) {
    if (points.size() < 2)
        return false;

    constexpr float EPSILON = 0.0001f;

    float totalLength = 0.0f;

    auto previousIterator = points.constBegin();
    auto currentIterator = std::next(previousIterator);

    QPointF previousPoint = previousIterator.value();

    for (; currentIterator != points.constEnd(); ++currentIterator) {
        const QPointF currentPoint = currentIterator.value();

        const float dx = currentPoint.x() - previousPoint.x();

        const float dy = currentPoint.y() - previousPoint.y();

        totalLength += std::sqrt(dx * dx + dy * dy);

        previousPoint = currentPoint;
    }

    if (totalLength <= EPSILON)
        return false;

    const float sampleDistance = totalLength / static_cast<float>(RESAMPLE_POINTS - 1);

    variables.points[0] = points.constBegin().value();

    int outputIndex = 1;
    float accumulatedDistance = 0.0f;

    previousIterator = points.constBegin();
    currentIterator = std::next(previousIterator);

    QPointF segmentStart = previousIterator.value();

    for (; currentIterator != points.constEnd() && outputIndex < RESAMPLE_POINTS;
         ++currentIterator) {
        const QPointF segmentEnd = currentIterator.value();

        const float dx = segmentEnd.x() - segmentStart.x();

        const float dy = segmentEnd.y() - segmentStart.y();

        float remainingSegmentLength = std::sqrt(dx * dx + dy * dy);

        if (remainingSegmentLength <= EPSILON) {
            segmentStart = segmentEnd;
            continue;
        }

        const float directionX = dx / remainingSegmentLength;

        const float directionY = dy / remainingSegmentLength;

        QPointF currentPosition = segmentStart;

        while (accumulatedDistance + remainingSegmentLength >= sampleDistance &&
               outputIndex < RESAMPLE_POINTS) {
            const float requiredDistance = sampleDistance - accumulatedDistance;

            currentPosition.setX(currentPosition.x() + directionX * requiredDistance);

            currentPosition.setY(currentPosition.y() + directionY * requiredDistance);

            variables.points[outputIndex] = currentPosition;
            outputIndex++;

            remainingSegmentLength -= requiredDistance;
            accumulatedDistance = 0.0f;
        }

        accumulatedDistance += remainingSegmentLength;
        segmentStart = segmentEnd;
    }

    const QPointF lastPoint = std::prev(points.constEnd()).value();
    while (outputIndex < RESAMPLE_POINTS) {
        variables.points[outputIndex] = lastPoint;
        outputIndex++;
    }

    variables.points[RESAMPLE_POINTS - 1] = lastPoint;
    variables.pointCount = RESAMPLE_POINTS;

    return true;
}

void CalculateDeltaTheta(StrokeVariables &variables) {
    for (int i = 0; i < variables.pointCount - 1; i++) {
        float dx = variables.points[i + 1].x() - variables.points[i].x();

        float dy = variables.points[i + 1].y() - variables.points[i].y();

        variables.theta[i] = std::atan2(dy, dx) * 180.0f / M_PI;
    }

    for (int i = 0; i < variables.pointCount - 2; i++) {
        variables.deltaTheta[i] = variables.theta[i + 1] - variables.theta[i];
        if (variables.deltaTheta[i] > 180)
            variables.deltaTheta[i] -= 360;

        if (variables.deltaTheta[i] < -180)
            variables.deltaTheta[i] += 360;
    }
}

float TotalTurnDegree(const StrokeVariables &variables) {
    float totalTurnDegree = 0;
    for (int i = 0; i < variables.pointCount - 2; i++) {
        totalTurnDegree += variables.deltaTheta[i];
    }
    return totalTurnDegree;
}

float TotalAbsTurnDegree(const StrokeVariables &variables) {
    float totalAbsTurnDegree = 0;
    for (int i = 0; i < variables.pointCount - 2; i++) {
        totalAbsTurnDegree += std::abs(variables.deltaTheta[i]);
    }
    return totalAbsTurnDegree;
}

float TotalPathLength(const StrokeVariables &variables) {
    float totalLength = 0.0f;

    for (int i = 0; i < variables.pointCount - 1; i++) {
        float dx = variables.points[i + 1].x() - variables.points[i].x();
        float dy = variables.points[i + 1].y() - variables.points[i].y();

        totalLength += std::sqrt(dx * dx + dy * dy);
    }

    return totalLength;
}

void findTurnRegions(StrokeVariables &variables) {
    variables.turnRegionCount = 0;
    bool inRegion = false;
    int gapCount = 0;
    const int MAX_GAP = 1;

    for (int i = 0; i < variables.pointCount - 2; i++) {
        float turn = std::abs(variables.deltaTheta[i]);

        if (turn > MIN_CHANGE_DEGREE) {
            if (!inRegion) {
                variables.turnRegionStart[variables.turnRegionCount] = i;
                variables.turnRegionSum[variables.turnRegionCount] = variables.deltaTheta[i];
                inRegion = true;
            } else {
                variables.turnRegionSum[variables.turnRegionCount] += variables.deltaTheta[i];
            }

            gapCount = 0;
        } else if (inRegion) {
            gapCount++;

            if (gapCount > MAX_GAP) {
                variables.turnRegionEnd[variables.turnRegionCount] = i - gapCount;
                variables.turnRegionCount++;

                inRegion = false;
                gapCount = 0;
            }
        }
    }

    if (inRegion) {
        variables.turnRegionEnd[variables.turnRegionCount] = variables.pointCount - 3 - gapCount;

        variables.turnRegionCount++;
    }

    int validRegionCount = 0;
    // we filter out the turn regions that do not meet the STRONG_REGION_TURN threshold
    for (int i = 0; i < variables.turnRegionCount; i++) {
        if (std::abs(variables.turnRegionSum[i]) >= STRONG_REGION_TURN) {
            variables.turnRegionStart[validRegionCount] = variables.turnRegionStart[i];
            variables.turnRegionEnd[validRegionCount] = variables.turnRegionEnd[i];
            variables.turnRegionSum[validRegionCount] = variables.turnRegionSum[i];

            validRegionCount++;
        }
    }

    variables.turnRegionCount = validRegionCount;
}

float StraightnessScore(const StrokeFeatures &features, const StrokeVariables &variables) {
    float dx = variables.points[variables.pointCount - 1].x() - variables.points[0].x();

    float dy = variables.points[variables.pointCount - 1].y() - variables.points[0].y();

    float startEndDistance = std::sqrt(dx * dx + dy * dy);

    if (features.totalLength <= 0.0f)
        return 0.0f;

    float straightness = startEndDistance / features.totalLength;

    if (straightness > 1.0f)
        straightness = 1.0f;

    if (straightness < 0.0f)
        straightness = 0.0f;

    return straightness;
}

int DirectionChangeCount(const StrokeVariables &variables) {
    int directionChangeCount = 0;

    for (int i = 1; i < variables.pointCount - 2; i++) {
        if (std::abs(variables.deltaTheta[i]) < MIN_CHANGE_DEGREE ||
            std::abs(variables.deltaTheta[i - 1]) < MIN_CHANGE_DEGREE)
            continue;

        if (variables.deltaTheta[i] * variables.deltaTheta[i - 1] < 0)
            directionChangeCount++;
    }

    return directionChangeCount;
}

float LineScore(const StrokeFeatures &features) {
    float turnScore = 20.0f - (std::abs(features.totalTurnDegree) / 180.0f) * 40.0f;

    if (turnScore > 20.0f) {
        turnScore = 20.0f;
    }

    if (turnScore < -20.0f) {
        turnScore = -20.0f;
    }

    float regionScore;

    if (features.turnRegionCount == 0) {
        regionScore = 20.0f;
    } else {
        regionScore = -10.0f * features.turnRegionCount;
    }
    float degreePenalty = 0;
    if (features.totalAbsTurnDegree > 180.0f)
        degreePenalty = -20;

    float zigzagPenalty = features.directionChangeCount * 2.0f;

    if (zigzagPenalty > 60.0f)
        zigzagPenalty = 60.0f;

    float strScore = 0;
    if (features.straightnessScore >= 0.90)
        strScore = features.straightnessScore * 60.0f;

    float score = strScore;
    score += turnScore;
    score += regionScore;
    score -= zigzagPenalty;
    score += degreePenalty;

    return score;
}

float TriangleScore(const StrokeScore &strokeScore) {
    float score = 0.0f;

    score += strokeScore.triangleShapeFit * 0.80f;
    score += strokeScore.closureScore * 0.20f;

    return score;
}

float CalculateShapeFitError(int shapeType, const std::array<QPointF, 4> &idealCorners,
                             const int regionStart[], const int regionEnd[],
                             const StrokeVariables &variables) {
    int cornerCount = 0;

    if (shapeType == RECOG_TRIANGLE)
        cornerCount = 3;
    else if (shapeType == RECOG_SQUARE)
        cornerCount = 4;
    else
        return 0.0f;
    float averageEdgeLength = 0.0f;

    for (int i = 0; i < cornerCount; i++) {
        int next = (i + 1) % cornerCount;

        float dx = idealCorners[next].x() - idealCorners[i].x();
        float dy = idealCorners[next].y() - idealCorners[i].y();

        averageEdgeLength += std::sqrt(dx * dx + dy * dy);
    }

    averageEdgeLength /= cornerCount;

    if (averageEdgeLength <= 0.0f)
        return 0.0f;

    float totalNormalizedError = 0.0f;
    int comparedPointCount = 0;

    for (int corner = 0; corner < cornerCount; corner++) {
        int start = regionStart[corner];
        int end = regionEnd[corner];

        bool isVirtualClosure = (start == 0 && end == variables.pointCount - 1) ||
                                (start == variables.pointCount - 1 && end == 0);

        if (isVirtualClosure) {
            float dx1 = variables.points[0].x() - idealCorners[corner].x();
            float dy1 = variables.points[0].y() - idealCorners[corner].y();

            float dx2 = variables.points[variables.pointCount - 1].x() - idealCorners[corner].x();

            float dy2 = variables.points[variables.pointCount - 1].y() - idealCorners[corner].y();

            float distance1 = std::sqrt(dx1 * dx1 + dy1 * dy1);
            float distance2 = std::sqrt(dx2 * dx2 + dy2 * dy2);

            totalNormalizedError += distance1 / averageEdgeLength;

            totalNormalizedError += distance2 / averageEdgeLength;

            comparedPointCount += 2;
            continue;
        }

        for (int i = start; i <= end; i++) {
            int pointIndex = i + 1;

            if (pointIndex < 0 || pointIndex >= variables.pointCount) {
                continue;
            }

            float dx = variables.points[pointIndex].x() - idealCorners[corner].x();

            float dy = variables.points[pointIndex].y() - idealCorners[corner].y();

            float distance = std::sqrt(dx * dx + dy * dy);

            totalNormalizedError += distance / averageEdgeLength;

            comparedPointCount++;
        }
    }

    if (comparedPointCount == 0)
        return 0.0f;

    float averageError = totalNormalizedError / comparedPointCount;

    const float MAX_ACCEPTABLE_ERROR = 0.30f;

    float score = 1.0f - averageError / MAX_ACCEPTABLE_ERROR;

    score = std::clamp(score, 0.0f, 1.0f);

    return score * 100.0f;
}

bool FindLineIntersection(float x1, float y1, float theta1,

                          float x2, float y2, float theta2,

                          float *cornerX, float *cornerY) {
    if (cornerX == nullptr || cornerY == nullptr)
        return false;

    float theta1Radians = theta1 * M_PI / 180.0f;
    float theta2Radians = theta2 * M_PI / 180.0f;

    float directionX1 = std::cos(theta1Radians);
    float directionY1 = std::sin(theta1Radians);

    float directionX2 = std::cos(theta2Radians);
    float directionY2 = std::sin(theta2Radians);

    float denominator = directionX1 * directionY2 - directionY1 * directionX2;

    const float PARALLEL_EPSILON = 0.0001f;

    if (std::fabs(denominator) < PARALLEL_EPSILON)
        return false;

    float differenceX = x2 - x1;
    float differenceY = y2 - y1;

    float t = (differenceX * directionY2 - differenceY * directionX2) / denominator;

    *cornerX = x1 + t * directionX1;
    *cornerY = y1 + t * directionY1;

    return true;
}
bool FindLineToEdge(int startIndex, int endIndex, const StrokeVariables &variables, float *centerX,
                    float *centerY, float *averageTheta) {
    if (variables.pointCount < 2)
        return false;

    if (startIndex < 0)
        startIndex = 0;

    if (startIndex >= variables.pointCount)
        startIndex = variables.pointCount - 1;

    if (endIndex < 0)
        endIndex = 0;

    if (endIndex >= variables.pointCount)
        endIndex = variables.pointCount - 1;

    float sumX = 0.0f;
    float sumY = 0.0f;

    float cosSum = 0.0f;
    float sinSum = 0.0f;

    int pointCount = 0;
    int thetaCount = 0;

    int numberOfPoints =
        ((endIndex - startIndex + variables.pointCount) % variables.pointCount) + 1;

    for (int offset = 0; offset < numberOfPoints; offset++) {
        int pointIndex = (startIndex + offset) % variables.pointCount;

        sumX += variables.points[pointIndex].x();
        sumY += variables.points[pointIndex].y();
        pointCount++;

        if (pointIndex < variables.pointCount - 1) {
            float radians = variables.theta[pointIndex] * M_PI / 180.0f;

            cosSum += std::cos(radians);
            sinSum += std::sin(radians);

            thetaCount++;
        }
    }

    if (pointCount == 0 || thetaCount == 0)
        return false;

    *centerX = sumX / pointCount;
    *centerY = sumY / pointCount;

    *averageTheta = std::atan2(sinSum, cosSum) * 180.0f / M_PI;

    return true;
}

float LineAngleDifference(float angle1, float angle2) {
    float difference = std::fmod(std::abs(angle1 - angle2), 180.0f);

    if (difference > 90.0f)
        difference = 180.0f - difference;

    return difference;
}

float AverageParallelAngle(float angle1, float angle2) {
    float radians1 = angle1 * 2.0f * M_PI / 180.0f;

    float radians2 = angle2 * 2.0f * M_PI / 180.0f;

    float averageRadians = std::atan2(std::sin(radians1) + std::sin(radians2),
                                      std::cos(radians1) + std::cos(radians2));

    return averageRadians * 0.5f * 180.0f / M_PI;
}

bool MakeOppositeEdgesParallel(float edgeTheta[4]) {
    const float PARALLEL_TOLERANCE = 20.0f;

    if (LineAngleDifference(edgeTheta[0], edgeTheta[2]) > PARALLEL_TOLERANCE) {
        return false;
    }

    if (LineAngleDifference(edgeTheta[1], edgeTheta[3]) > PARALLEL_TOLERANCE) {
        return false;
    }

    float averageTheta02 = AverageParallelAngle(edgeTheta[0], edgeTheta[2]);

    float averageTheta13 = AverageParallelAngle(edgeTheta[1], edgeTheta[3]);

    edgeTheta[0] = averageTheta02;
    edgeTheta[2] = averageTheta02;

    edgeTheta[1] = averageTheta13;
    edgeTheta[3] = averageTheta13;

    return true;
}

void CorrectRectangle(StrokeResult &result) {
    constexpr float ANGLE_THRESHOLD = 15.0f;

    // the 0-2 edges are the first and third edges and they are opposite to each other
    // in naming the edges i used 02 and 13 to represent the opposite edges and making understanding easier

    float averageTheta02 = AverageParallelAngle(result.idealEdgeTheta[0], result.idealEdgeTheta[2]);
    float averageTheta13 = AverageParallelAngle(result.idealEdgeTheta[1], result.idealEdgeTheta[3]);

    float distance02To0 = LineAngleDifference(averageTheta02, 0.0f);
    float distance02To90 = LineAngleDifference(averageTheta02, 90.0f);

    float distance13To0 = LineAngleDifference(averageTheta13, 0.0f);
    float distance13To90 = LineAngleDifference(averageTheta13, 90.0f);

    bool edge02Horizontal = distance02To0 <= ANGLE_THRESHOLD;
    bool edge02Vertical = distance02To90 <= ANGLE_THRESHOLD;

    bool edge13Horizontal = distance13To0 <= ANGLE_THRESHOLD;
    bool edge13Vertical = distance13To90 <= ANGLE_THRESHOLD;

    if (edge02Horizontal && edge13Vertical) {
        result.idealEdgeTheta[0] = 0.0f;
        result.idealEdgeTheta[2] = 0.0f;
        result.idealEdgeTheta[1] = 90.0f;
        result.idealEdgeTheta[3] = 90.0f;
    }
    else if (edge02Vertical && edge13Horizontal) {
        result.idealEdgeTheta[0] = 90.0f;
        result.idealEdgeTheta[2] = 90.0f;
        result.idealEdgeTheta[1] = 0.0f;
        result.idealEdgeTheta[3] = 0.0f;
    }
    else {
        return;
    }
    float midpointX[4];
    float midpointY[4];

    for (int i = 0; i < 4; i++) {
        midpointX[i] = (result.idealCorners[i].x() + result.idealCorners[(i + 1) % 4].x()) / 2.0f;
        midpointY[i] = (result.idealCorners[i].y() + result.idealCorners[(i + 1) % 4].y()) / 2.0f;
    }

    QPointF newCorners[4];

    for (int i = 0; i < 4; i++) {
        int next = (i + 1) % 4;

        float x = 0.0f;
        float y = 0.0f;

        bool intersectionFound = FindLineIntersection(
            midpointX[i],
            midpointY[i],
            result.idealEdgeTheta[i],
            midpointX[next],
            midpointY[next],
            result.idealEdgeTheta[next],
            &x,
            &y);

        if (!intersectionFound)
            return;

        newCorners[next] = QPointF(x, y);
    }

    for (int i = 0; i < 4; i++) {
        result.idealCorners[i] = newCorners[i];
    }

    return;
}

bool CreateIdealShape(const int regionStart[], const int regionEnd[], int regionCount,
                      const StrokeVariables &variables, StrokeResult &result) {
    float averageThetaForLine[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    float averageXForLine[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    float averageYForLine[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    float cornerX = 0.0f;
    float cornerY = 0.0f;
    float avgTheta = 0.0f;

    for (int i = 0; i < regionCount; i++) {
        int nextRegion = (i + 1) % regionCount;

        int edgeStart = (regionEnd[i] + 1) % variables.pointCount;

        int edgeEnd = regionStart[nextRegion];

        bool doesEdgeWork =
            FindLineToEdge(edgeStart, edgeEnd, variables, &cornerX, &cornerY, &avgTheta);

        if (!doesEdgeWork)
            return false;

        averageThetaForLine[i] = avgTheta;
        averageXForLine[i] = cornerX;
        averageYForLine[i] = cornerY;
    }

    const int firstLine[4] = {0, 1, 2, 3};
    int secondLine[4] = {2, 0, 1, 2};

    if (regionCount == 4) {
        secondLine[0] = 3;
        bool canCreateParallelShape = MakeOppositeEdgesParallel(averageThetaForLine);

        if (!canCreateParallelShape)
            return false;
    }

    float idealCornerXValue = 0.0f;
    float idealCornerYValue = 0.0f;

    for (int i = 0; i < regionCount; i++) {
        bool intersectionFound =
            FindLineIntersection(averageXForLine[firstLine[i]], averageYForLine[firstLine[i]],
                                 averageThetaForLine[firstLine[i]], averageXForLine[secondLine[i]],
                                 averageYForLine[secondLine[i]], averageThetaForLine[secondLine[i]],
                                 &idealCornerXValue, &idealCornerYValue);

        if (!intersectionFound)
            return false;

        result.idealCorners[i] = QPointF(idealCornerXValue, idealCornerYValue);
        result.idealEdgeTheta[i] = averageThetaForLine[i];
    }

    return true;
}

float CalculateShapeFitTriangle(const StrokeFeatures &features, const StrokeVariables &variables,
                                StrokeResult &result) {
    float score = 0.0f;
    int newturnRegionCount = features.turnRegionCount;
    int newturnRegionStart[5];
    int newturnRegionEnd[5];
    if (features.turnRegionCount == 2) {
        newturnRegionCount += 1;
        newturnRegionStart[0] = variables.pointCount - 1;
        newturnRegionEnd[0] = 0;
        for (int i = 0; i < 2; i++) {
            newturnRegionStart[i + 1] = variables.turnRegionStart[i];
            newturnRegionEnd[i + 1] = variables.turnRegionEnd[i];
        }
    } else if (features.turnRegionCount == 3 &&
               std::abs(360 - std::abs(features.totalTurnDegree)) < ANGLE_THRESHOLD) {
        for (int i = 0; i < 3; i++) {
            newturnRegionStart[i] = variables.turnRegionStart[i];
            newturnRegionEnd[i] = variables.turnRegionEnd[i];
        }
    } else {
        return 0.0f;
    }
    if (newturnRegionCount == 3) {
        bool doesfunctionwork = CreateIdealShape(newturnRegionStart, newturnRegionEnd,
                                                 newturnRegionCount, variables, result);
        if (!doesfunctionwork)
            return 0;
        score = CalculateShapeFitError(RECOG_TRIANGLE, result.idealCorners, newturnRegionStart,
                                       newturnRegionEnd, variables);
        return score;
    } else {
        score = 0.0f;
    }

    return score;
}

float CalculateShapeFitSquare(const StrokeFeatures &features, const StrokeVariables &variables,
                              StrokeResult &result) {
    float score = 0.0f;
    int newturnRegionCount = features.turnRegionCount;
    int newturnRegionStart[5];
    int newturnRegionEnd[5];
    if (features.turnRegionCount == 3 &&
        std::abs(270 - std::abs(features.totalTurnDegree)) < ANGLE_THRESHOLD) {
        newturnRegionCount += 1;
        newturnRegionStart[0] = variables.pointCount - 1;
        newturnRegionEnd[0] = 0;
        for (int i = 0; i < 3; i++) {
            newturnRegionStart[i + 1] = variables.turnRegionStart[i];
            newturnRegionEnd[i + 1] = variables.turnRegionEnd[i];
        }
    } else if (features.turnRegionCount == 4) {
        for (int i = 0; i < 4; i++) {
            newturnRegionStart[i] = variables.turnRegionStart[i];
            newturnRegionEnd[i] = variables.turnRegionEnd[i];
        }
    } else {
        return 0.0f;
    }
    if (newturnRegionCount == 4) {
        bool doesfunctionwork = CreateIdealShape(newturnRegionStart, newturnRegionEnd,
                                                 newturnRegionCount, variables, result);
        if (!doesfunctionwork)
            return 0;
        CorrectRectangle(result);
        score = CalculateShapeFitError(RECOG_SQUARE, result.idealCorners, newturnRegionStart,
                                       newturnRegionEnd, variables);
        return score;
    } else {
        score = 0.0f;
    }

    return score;
}

void CalculateGroupSize(int pointLength, int *groupSize) {
    int baseSize = pointLength / TOTAL_GROUP;
    int remainder = pointLength % TOTAL_GROUP;

    for (int i = 0; i < TOTAL_GROUP; i++) {
        groupSize[i] = baseSize;

        if (remainder > 0) {
            groupSize[i]++;
            remainder--;
        }
    }
}

float CalculateCircleScore(const float *radiusDiffPoint, const float *radiusAvgDiffPoint) {
    float localDiffAvg = 0.0f;
    float globalDiffAvg = 0.0f;

    for (int i = 0; i < TOTAL_GROUP; i++) {
        localDiffAvg += radiusDiffPoint[i];
        globalDiffAvg += radiusAvgDiffPoint[i];
    }

    localDiffAvg /= static_cast<float>(TOTAL_GROUP);
    globalDiffAvg /= static_cast<float>(TOTAL_GROUP);

    float localScore = std::clamp(1.0f - localDiffAvg * ERROR_SCALE, 0.0f, 1.0f);

    float globalScore = std::clamp(1.0f - globalDiffAvg * ERROR_SCALE, 0.0f, 1.0f);

    const float scoreSum = localScore + globalScore;
    float finalScore = 0.0f;
    if (scoreSum > 0.0f)
        finalScore = 2.0f * localScore * globalScore / scoreSum;

    debug("circle localError: %.3f globalError: %.3f "
           "localScore: %.3f globalScore: %.3f final: %.3f\n",
           localDiffAvg, globalDiffAvg, localScore, globalScore, finalScore);

    return finalScore;
}

float FindLength(float x1, float y1, float x2, float y2) {
    float dx = x2 - x1;
    float dy = y2 - y1;

    return std::sqrt(dx * dx + dy * dy);
}

float CalculateCircleRadiusDiff(const StrokeVariables &variables, StrokeResult &result) {
    const int pointLength = variables.pointCount;
    if (pointLength <= 0 || pointLength > RESAMPLE_POINTS)
        return 0.0f;

    int groupSize[TOTAL_GROUP];

    float radius[RESAMPLE_POINTS];
    float radiusDiffPoint[TOTAL_GROUP]{};
    float radiusAvgDiffPoint[TOTAL_GROUP]{};

    CalculateGroupSize(pointLength, groupSize);

    float centerX = 0.0f;
    float centerY = 0.0f;
    for (int i = 0; i < pointLength; ++i) {
        centerX += variables.points[i].x();
        centerY += variables.points[i].y();
    }
    centerX /= pointLength;
    centerY /= pointLength;

    result.circleCenter = QPointF(centerX, centerY);

    float totalRadiusSum = 0.0f;

    for (int i = 0; i < pointLength; i++) {
        radius[i] = FindLength(variables.points[i].x(), variables.points[i].y(), centerX, centerY);

        totalRadiusSum += radius[i];
    }

    float totalRadius = totalRadiusSum / static_cast<float>(pointLength);
    result.circleRadius = totalRadius;

    if (totalRadius <= 0.0001f)
        return 0.0f;

    int startIndex = 0;

    for (int i = 0; i < TOTAL_GROUP; i++) {
        if (groupSize[i] <= 0) {
            radiusDiffPoint[i] = 0.0f;
            radiusAvgDiffPoint[i] = 0.0f;
            continue;
        }

        float groupRadiusSum = 0.0f;

        for (int j = 0; j < groupSize[i]; j++) {
            groupRadiusSum += radius[startIndex + j];
        }

        float groupRadiusAvg = groupRadiusSum / static_cast<float>(groupSize[i]);

        if (groupRadiusAvg > 0.0001f) {
            float groupRadiusDiff = 0.0f;
            for (int j = 0; j < groupSize[i]; j++) {
                groupRadiusDiff +=
                    std::abs(groupRadiusAvg - radius[startIndex + j]) / groupRadiusAvg;
            }

            radiusDiffPoint[i] = groupRadiusDiff / static_cast<float>(groupSize[i]);
        } else {
            radiusDiffPoint[i] = 0.0f;
        }

        radiusAvgDiffPoint[i] = std::abs(groupRadiusAvg - totalRadius) / totalRadius;

        startIndex += groupSize[i];
    }

    return CalculateCircleScore(radiusDiffPoint, radiusAvgDiffPoint);
}

float ClosureScore(const StrokeFeatures &features, const StrokeVariables &variables) {
    if (features.totalLength <= 0.0f)
        return 0.0f;

    float dx = variables.points[variables.pointCount - 1].x() - variables.points[0].x();
    float dy = variables.points[variables.pointCount - 1].y() - variables.points[0].y();

    float closureDistance = std::sqrt(dx * dx + dy * dy);

    float closureRatio = closureDistance / features.totalLength;

    const float MAX_CLOSURE_RATIO = 0.20f;

    float score = 1.0f - closureRatio / MAX_CLOSURE_RATIO;

    return std::clamp(score, 0.0f, 1.0f) * 100.0f;
}

float noiseScore(const StrokeFeatures &features) {
    float noiseValue = features.totalAbsTurnDegree - std::abs(features.totalTurnDegree);

    if (noiseValue <= NOISE_TRESHOLD)
        return (NOISE_TRESHOLD - noiseValue) / 10;
    else
        return -20.0f;
}

float SquareScore(const StrokeScore &strokeScore) {
    float score = 0.0f;

    score += strokeScore.squareShapeFit * 0.80f;
    score += strokeScore.closureScore * 0.20f;

    return score;
}

float CircleScore(const StrokeScore &strokeScore, const StrokeFeatures &features,
                  const StrokeVariables &variables) {
    float score = 0;

    score += strokeScore.circleRadiusScore * 0.80;

    float diff = std::abs(std::abs(features.totalTurnDegree) - 360);

    if (diff < CIRCLE_ANGLE_THRESHOLD)
        score += 20.0;
    else
        score -= 20.0;

    score -= variables.turnRegionCount;
    return score;
}

void CreateDistanceMatrix(float endpointDistanceMatrix[], const StrokeVariables &variables) {
    const int endpointCount = RESAMPLE_POINTS / 8;
    for (int i = 0; i < endpointCount; i++) {
        float x1 = variables.points[i].x();
        float y1 = variables.points[i].y();
        for (int j = 0; j < endpointCount; j++) {
            float x2 = variables.points[RESAMPLE_POINTS - j - 1].x();
            float y2 = variables.points[RESAMPLE_POINTS - j - 1].y();
            endpointDistanceMatrix[i * endpointCount + j] = FindLength(x1, y1, x2, y2);
        }
    }
}

void FindClosestPointsPerRow(const float endpointDistanceMatrix[], int closestEndpointPairs[]) {
    // Find the two closest points in each row of the distance matrix and store their indices in closestEndpointPairs.
    const int endpointCount = RESAMPLE_POINTS / 8;
    int smallestDistanceIndex1, smallestDistanceIndex2;
    for (int i = 0; i < endpointCount; i++) {
        int rowStart = i * endpointCount;

        if (endpointDistanceMatrix[rowStart] < endpointDistanceMatrix[rowStart + 1]) {
            smallestDistanceIndex1 = rowStart;
            smallestDistanceIndex2 = rowStart + 1;
        } else {
            smallestDistanceIndex1 = rowStart + 1;
            smallestDistanceIndex2 = rowStart;
        }

        for (int j = 2; j < endpointCount; j++) {
            int currentIndex = rowStart + j;

            if (endpointDistanceMatrix[currentIndex] <
                endpointDistanceMatrix[smallestDistanceIndex2]) {
                if (endpointDistanceMatrix[currentIndex] <
                    endpointDistanceMatrix[smallestDistanceIndex1]) {
                    smallestDistanceIndex2 = smallestDistanceIndex1;
                    smallestDistanceIndex1 = currentIndex;
                } else {
                    smallestDistanceIndex2 = currentIndex;
                }
            }
        }
        closestEndpointPairs[i * 2] =
            smallestDistanceIndex1;
        closestEndpointPairs[i * 2 + 1] =
            smallestDistanceIndex2;
    }
}

int FindBestEndpointPair(const float endpointDistanceMatrix[], const int closestEndpointPairs[]) {
    const int endpointCount = RESAMPLE_POINTS / 8;

    float minDistance = 999999.0f;
    int bestPairIndex = -1;

    for (int i = 0; i < endpointCount * 2; i += 2) {
        float currentDistance = endpointDistanceMatrix[closestEndpointPairs[i]] +
                                endpointDistanceMatrix[closestEndpointPairs[i + 1]];

        if (currentDistance < minDistance) {
            minDistance = currentDistance;
            bestPairIndex = i;
        }
    }

    return bestPairIndex;
}

bool CreateEndpointCandidate(int bestPairIndex, const int closestEndpointPairs[], int *startPoint,
                             int *endPoint1, int *endPoint2) {
    const int endpointCount = RESAMPLE_POINTS / 8;

    if (bestPairIndex < 0)
        return false;

    *startPoint = bestPairIndex / 2;

    int endLocal1 = closestEndpointPairs[bestPairIndex] % endpointCount;

    int endLocal2 = closestEndpointPairs[bestPairIndex + 1] % endpointCount;

    *endPoint1 = RESAMPLE_POINTS - 1 - endLocal1;

    *endPoint2 = RESAMPLE_POINTS - 1 - endLocal2;

    if (std::abs(*endPoint1 - *endPoint2) != 1)
        return false;

    return true;
}

bool FindBestStartSegment(int startPoint, int endPoint1, int endPoint2, int *startSegmentPoint1,
                          int *startSegmentPoint2, const StrokeVariables &variables) {
    const int endpointCount = RESAMPLE_POINTS / 8;

    if (startPoint < 0 || startPoint >= endpointCount)
        return false;

    *startSegmentPoint1 = startPoint;

    if (startPoint == 0) {
        *startSegmentPoint2 = startPoint + 1;
        return true;
    }

    if (startPoint == endpointCount - 1) {
        *startSegmentPoint2 = startPoint - 1;
        return true;
    }

    float leftScore =
        FindLength(variables.points[startPoint - 1].x(), variables.points[startPoint - 1].y(),
                   variables.points[endPoint1].x(), variables.points[endPoint1].y()) +
        FindLength(variables.points[startPoint - 1].x(), variables.points[startPoint - 1].y(),
                   variables.points[endPoint2].x(), variables.points[endPoint2].y());

    float rightScore =
        FindLength(variables.points[startPoint + 1].x(), variables.points[startPoint + 1].y(),
                   variables.points[endPoint1].x(), variables.points[endPoint1].y()) +
        FindLength(variables.points[startPoint + 1].x(), variables.points[startPoint + 1].y(),
                   variables.points[endPoint2].x(), variables.points[endPoint2].y());

    if (leftScore < rightScore)
        *startSegmentPoint2 = startPoint - 1;
    else
        *startSegmentPoint2 = startPoint + 1;

    return true;
}

bool PointIntersection(float x1, float x2, float y1, float y2, float x3, float x4, float y3,
                       float y4, float *intersectionX, float *intersectionY) {
    float d1 = (x2 - x1) * (y3 - y1) - (y2 - y1) * (x3 - x1);
    float d2 = (x2 - x1) * (y4 - y1) - (y2 - y1) * (x4 - x1);
    float d3 = (x4 - x3) * (y1 - y3) - (y4 - y3) * (x1 - x3);
    float d4 = (x4 - x3) * (y2 - y3) - (y4 - y3) * (x2 - x3);

    bool doesIntersect = d1 * d2 <= 0.0f && d3 * d4 <= 0.0f;
    if (!doesIntersect){
        return false;
    }
    float denominator = (x1 - x2) * (y3 - y4) - (y1 - y2) * (x3 - x4);

    if (std::abs(denominator) < 0.0001f){
        return false;
    }

    float determinant1 = x1 * y2 - y1 * x2;
    float determinant2 = x3 * y4 - y3 * x4;

    *intersectionX = (determinant1 * (x3 - x4) - (x1 - x2) * determinant2) / denominator;
    *intersectionY = (determinant1 * (y3 - y4) - (y1 - y2) * determinant2) / denominator;

    return true;
}

int calculateClosestPoint(const float endpointDistanceMatrix[], const StrokeVariables &variables) {
    float averageSegmentLength = 0.0f;

    for (int i = 0; i < 5; i++) {
        averageSegmentLength +=
            FindLength(variables.points[i].x(), variables.points[i].y(),
                       variables.points[i + 1].x(), variables.points[i + 1].y());
    }

    averageSegmentLength /= 5.0f;
    float dynamicThreshold = averageSegmentLength * 3.0f;
    float closestDistance = 9999.0f;
    int Index = -1;

    for (int i = 0; i < RESAMPLE_POINTS; i++) {
        if (endpointDistanceMatrix[i] < closestDistance) {
            Index = i;
            closestDistance = endpointDistanceMatrix[i];
        }
    }
    if (closestDistance > dynamicThreshold)
        return -1;
    else
        return Index;
}

void FixPointArray(int startPoint, int endPoint, bool addIntersection, float intersectionX,
                   float intersectionY, StrokeVariables &variables) {
    int pointCount = 0;
    if (startPoint == 0 && endPoint == RESAMPLE_POINTS - 1) {
        variables.pointCount = RESAMPLE_POINTS;
        return;
    }

    float sourceX[RESAMPLE_POINTS];
    float sourceY[RESAMPLE_POINTS];

    for (int i = 0; i < RESAMPLE_POINTS; ++i) {
        sourceX[i] = variables.points[i].x();
        sourceY[i] = variables.points[i].y();
    }

    if (addIntersection) {
        variables.points[pointCount] = QPointF(intersectionX, intersectionY);
        pointCount++;
    }

    for (int i = startPoint; i <= endPoint; ++i) {
        if (pointCount >= RESAMPLE_POINTS)
            break;

        variables.points[pointCount] = QPointF(sourceX[i], sourceY[i]);
        pointCount++;
    }

    variables.pointCount = pointCount;
}

void fixPointsForIntersection(StrokeVariables &variables) {
    float endpointDistanceMatrix[RESAMPLE_POINTS];
    int closestEndpointPairs[RESAMPLE_POINTS / 4];

    int startPoint = 0;
    int endPoint1 = RESAMPLE_POINTS - 1;
    int endPoint2 = RESAMPLE_POINTS - 1;

    int startSegmentPoint1 = 0;
    int startSegmentPoint2 = 0;

    float intersectionX = -1.0;
    float intersectionY = -1.0;

    bool startSegmentFound = false;
    bool pointsIntersect = false;
    const int endpointCount = RESAMPLE_POINTS / 8;

    CreateDistanceMatrix(endpointDistanceMatrix, variables);
    FindClosestPointsPerRow(endpointDistanceMatrix, closestEndpointPairs);

    int bestPairIndex = FindBestEndpointPair(endpointDistanceMatrix, closestEndpointPairs);

    bool endpointValid = CreateEndpointCandidate(bestPairIndex, closestEndpointPairs, &startPoint,
                                                 &endPoint1, &endPoint2);

    if (endpointValid) {
        startSegmentFound = FindBestStartSegment(
            startPoint, endPoint1, endPoint2, &startSegmentPoint1, &startSegmentPoint2, variables);

        if (startSegmentFound) {
            pointsIntersect = PointIntersection(
                variables.points[startSegmentPoint1].x(), variables.points[startSegmentPoint2].x(),
                variables.points[startSegmentPoint1].y(), variables.points[startSegmentPoint2].y(),

                variables.points[endPoint1].x(), variables.points[endPoint2].x(),
                variables.points[endPoint1].y(), variables.points[endPoint2].y(), &intersectionX,
                &intersectionY);
        }
    }
    int fixedStartPoint = 0;
    int fixedEndPoint = RESAMPLE_POINTS - 1;

    if (endpointValid && startSegmentFound && pointsIntersect) {
        fixedStartPoint = std::max(startSegmentPoint1, startSegmentPoint2);

        fixedEndPoint = std::min(endPoint1, endPoint2);
    } else {
        int closestIndex = calculateClosestPoint(endpointDistanceMatrix, variables);

        if (closestIndex != -1) {
            fixedStartPoint = closestIndex / endpointCount;

            int endLocalIndex = closestIndex % endpointCount;

            fixedEndPoint = RESAMPLE_POINTS - 1 - endLocalIndex;
        }
    }

    FixPointArray(fixedStartPoint, fixedEndPoint, pointsIntersect, intersectionX, intersectionY,
                  variables);
}

int CalculateDecision(const StrokeScore &strokeScore) {
    float MaxPoint = 0.0;
    int maxScoredShape = RECOG_UNKNOWN;
    if (strokeScore.triangleScore > MaxPoint) {
        MaxPoint = strokeScore.triangleScore;
        maxScoredShape = RECOG_TRIANGLE;
    }
    if (strokeScore.squareScore > MaxPoint) {
        MaxPoint = strokeScore.squareScore;
        maxScoredShape = RECOG_SQUARE;
    }
    if (strokeScore.lineScore > MaxPoint) {
        MaxPoint = strokeScore.lineScore;
        maxScoredShape = RECOG_LINE;
    }
    if (strokeScore.circleScore > MaxPoint) {
        MaxPoint = strokeScore.circleScore;
        maxScoredShape = RECOG_CIRCLE;
    }
    if (MaxPoint > MIN_SCORE)
        return maxScoredShape;
    else
        return RECOG_UNKNOWN;
}

#ifdef DEBUG
void printDebugLine(const StrokeScore &score, const StrokeFeatures &features,
                    const StrokeVariables &variables) {
    debug("lineScore: %f\n", score.lineScore);
    debug("totalTurnDegree: %f\n", features.totalTurnDegree);
    debug("totalAbsTurnDegree: %f\n", features.totalAbsTurnDegree);
    debug("straightnessScore: %f\n", features.straightnessScore);
    debug("directionChangeCount: %d\n", features.directionChangeCount);
    debug("turnRegionCount: %d\n", variables.turnRegionCount);
    debug("trianglescore: %f\n", score.triangleScore);
    debug("closureScore: %f\n", score.closureScore);
    debug("triangleShapeFit: %f\n", score.triangleShapeFit);
    debug("noise: %f\n", features.noise);
    debug("new arraylength : %d\n", variables.pointCount);
    debug("squareScore: %f\n", score.squareScore);
    debug("squareShapeFit: %f\n", score.squareShapeFit);
    debug("shape: %d\n", score.decision);
    debug("circleRadiusScore: %f\n", score.circleRadiusScore);
    debug("circleScore: %f\n", score.circleScore);
}
#endif

void calculateFeatures(StrokeFeatures &features, const StrokeVariables &variables) {
    features.totalTurnDegree = TotalTurnDegree(variables);
    features.totalAbsTurnDegree = TotalAbsTurnDegree(variables);
    features.totalLength = TotalPathLength(variables);
    features.straightnessScore = StraightnessScore(features, variables);
    features.directionChangeCount = DirectionChangeCount(variables);
    features.turnRegionCount = variables.turnRegionCount;
    features.noise = noiseScore(features);
}

float CalculateTriangleHullFit(const std::vector<QPointF> &smoothed,
                              const std::vector<QPointF> &hull,
                              float closureRatio,
                              StrokeResult &result) {
    using namespace StrokeRecognitionConstants;
    if (closureRatio > HULL_TRI_MAX_CLOSURE || hull.size() < 3 || smoothed.size() < 6)
        return 0.0f;

    const float hullArea = PolygonArea(hull);
    if (hullArea <= 1e-3f)
        return 0.0f;

    std::vector<QPointF> approx = SimplifyHullToK(hull, 3);
    if (approx.size() != 3)
        return 0.0f;

    const PolygonFitMetrics initMetrics = ComputePolygonMetrics(smoothed, approx);
    if (initMetrics.perimeter <= 1e-3f)
        return 0.0f;

    std::array<Line2D, 3> refinedLines{};
    for (int e = 0; e < 3; ++e) {
        const QPointF &a = approx[static_cast<size_t>(e)];
        const QPointF &b = approx[static_cast<size_t>((e + 1) % 3)];
        std::vector<QPointF> interior;
        for (const QPointF &p : initMetrics.edgePoints[static_cast<size_t>(e)]) {
            float t = 0.0f;
            PointToSegmentDist(p, a, b, &t);
            if (t >= 0.12f && t <= 0.88f)
                interior.push_back(p);
        }
        if (interior.size() < 3)
            interior = initMetrics.edgePoints[static_cast<size_t>(e)];
        if (!FitLineTLS(interior, refinedLines[static_cast<size_t>(e)]))
            return 0.0f;
    }

    std::vector<QPointF> corners(3);
    bool wildIntersection = false;
    for (int i = 0; i < 3; ++i) {
        QPointF pt;
        if (!IntersectLines(refinedLines[static_cast<size_t>((i + 2) % 3)],
                            refinedLines[static_cast<size_t>(i)], pt)) {
            return 0.0f;
        }
        if (PointDist(pt, approx[static_cast<size_t>(i)]) > initMetrics.perimeter * 0.25f) {
            wildIntersection = true;
            break;
        }
        corners[static_cast<size_t>(i)] = pt;
    }
    if (wildIntersection)
        corners = approx;

    const PolygonFitMetrics metrics = ComputePolygonMetrics(smoothed, corners);
    const float polyArea = PolygonArea(corners);
    if (polyArea <= 1e-3f || metrics.perimeter <= 1e-3f)
        return 0.0f;

    if (polyArea / (metrics.perimeter * metrics.perimeter) < HULL_TRI_MIN_AREA_RATIO)
        return 0.0f;

    float minCov = metrics.edgeCoverage[0];
    float covSum = 0.0f;
    for (float c : metrics.edgeCoverage) {
        minCov = std::min(minCov, c);
        covSum += c;
    }
    if (minCov < HULL_MIN_EDGE_COVERAGE || (covSum / 3.0f) < 0.72f)
        return 0.0f;

    const float hullRatio = hullArea / polyArea;
    if (hullRatio < HULL_TRI_MIN_RATIO || hullRatio > HULL_TRI_MAX_RATIO)
        return 0.0f;

    if (metrics.meanDistNorm > HULL_TRI_MAX_MEAN_DIST ||
        metrics.p90DistNorm > HULL_TRI_MAX_P90_DIST) {
        return 0.0f;
    }

    // Reject clear 4-sided polygons (e.g. trapezoids) whose hull approximation
    // error drops sharply when keeping a 4th vertex.
    if (hull.size() >= 4 && initMetrics.meanDistNorm > 0.012f) {
        const std::vector<QPointF> quadApprox = SimplifyHullToK(hull, 4);
        if (quadApprox.size() == 4) {
            const PolygonFitMetrics quadMetrics = ComputePolygonMetrics(smoothed, quadApprox);
            if (quadMetrics.meanDistNorm < initMetrics.meanDistNorm * 0.48f)
                return 0.0f;
        }
    }

    for (int i = 0; i < 3; ++i) {
        result.idealCorners[static_cast<size_t>(i)] = corners[static_cast<size_t>(i)];
        const QPointF &a = corners[static_cast<size_t>(i)];
        const QPointF &b = corners[static_cast<size_t>((i + 1) % 3)];
        result.idealEdgeTheta[static_cast<size_t>(i)] =
            static_cast<float>(std::atan2(b.y() - a.y(), b.x() - a.x()) * 180.0 / M_PI);
    }

    const float fit = std::max(0.0f, 1.0f - metrics.meanDistNorm / 0.045f);
    const float areaScore = std::clamp((hullRatio - 0.76f) / 0.20f, 0.0f, 1.0f);
    return (0.65f * fit + 0.35f * areaScore) * 100.0f;
}

float CalculateRectangleHullFit(const std::vector<QPointF> &smoothed,
                                const std::vector<QPointF> &hull,
                                float closureRatio,
                                StrokeResult &result) {
    using namespace StrokeRecognitionConstants;
    if (closureRatio > HULL_RECT_MAX_CLOSURE || hull.size() < 4 || smoothed.size() < 6)
        return 0.0f;

    const float hullArea = PolygonArea(hull);
    if (hullArea <= 1e-3f)
        return 0.0f;

    const int hCount = static_cast<int>(hull.size());
    double bestArea = -1.0;
    double bestUx = 1.0;
    double bestUy = 0.0;
    double bestMinU = 0.0, bestMaxU = 0.0, bestMinV = 0.0, bestMaxV = 0.0;

    for (int i = 0; i < hCount; ++i) {
        const QPointF edge = hull[static_cast<size_t>((i + 1) % hCount)] -
                             hull[static_cast<size_t>(i)];
        const double len = std::hypot(edge.x(), edge.y());
        if (len <= 1e-4)
            continue;
        const double ux = edge.x() / len;
        const double uy = edge.y() / len;
        double minU = 0.0, maxU = 0.0, minV = 0.0, maxV = 0.0;
        for (int j = 0; j < hCount; ++j) {
            const QPointF &p = hull[static_cast<size_t>(j)];
            const double u = p.x() * ux + p.y() * uy;
            const double v = -p.x() * uy + p.y() * ux;
            if (j == 0 || u < minU) minU = u;
            if (j == 0 || u > maxU) maxU = u;
            if (j == 0 || v < minV) minV = v;
            if (j == 0 || v > maxV) maxV = v;
        }
        const double area = (maxU - minU) * (maxV - minV);
        if (bestArea < 0.0 || area < bestArea) {
            bestArea = area;
            bestUx = ux;
            bestUy = uy;
            bestMinU = minU;
            bestMaxU = maxU;
            bestMinV = minV;
            bestMaxV = maxV;
        }
    }

    if (bestArea <= 1e-3)
        return 0.0f;

    auto toPoint = [&](double u, double v) {
        return QPointF(u * bestUx - v * bestUy, u * bestUy + v * bestUx);
    };
    const std::vector<QPointF> corners = {
        toPoint(bestMinU, bestMinV),
        toPoint(bestMaxU, bestMinV),
        toPoint(bestMaxU, bestMaxV),
        toPoint(bestMinU, bestMaxV),
    };

    const float fill = hullArea / static_cast<float>(bestArea);
    if (fill < HULL_RECT_MIN_FILL)
        return 0.0f;

    const PolygonFitMetrics metrics = ComputePolygonMetrics(smoothed, corners);
    float minCov = metrics.edgeCoverage[0];
    float covSum = 0.0f;
    for (float c : metrics.edgeCoverage) {
        minCov = std::min(minCov, c);
        covSum += c;
    }
    if (minCov < HULL_MIN_EDGE_COVERAGE || (covSum / 4.0f) < 0.75f)
        return 0.0f;

    if (metrics.meanDistNorm > HULL_RECT_MAX_MEAN_DIST ||
        metrics.p90DistNorm > HULL_RECT_MAX_P90_DIST) {
        return 0.0f;
    }

    for (int i = 0; i < 4; ++i)
        result.idealCorners[static_cast<size_t>(i)] = corners[static_cast<size_t>(i)];
    const float theta = static_cast<float>(std::atan2(bestUy, bestUx) * 180.0 / M_PI);
    result.idealEdgeTheta = {theta, theta + 90.0f, theta, theta + 90.0f};
    CorrectRectangle(result);

    const float fit = std::max(0.0f, 1.0f - metrics.meanDistNorm / 0.040f);
    const float fillScore = std::clamp((fill - 0.78f) / 0.18f, 0.0f, 1.0f);
    return (0.60f * fit + 0.40f * fillScore) * 100.0f;
}

float RelativeMeanRadialError(const std::vector<QPointF> &pts) {
    const int n = static_cast<int>(pts.size());
    if (n < 3)
        return 1.0f;
    double cx = 0.0;
    double cy = 0.0;
    for (const QPointF &p : pts) {
        cx += p.x();
        cy += p.y();
    }
    cx /= n;
    cy /= n;
    const QPointF center(cx, cy);
    double sumR = 0.0;
    std::vector<float> rads;
    rads.reserve(pts.size());
    for (const QPointF &p : pts) {
        const float r = PointDist(p, center);
        rads.push_back(r);
        sumR += r;
    }
    const float meanR = static_cast<float>(sumR / n);
    if (meanR <= 1e-4f)
        return 1.0f;
    double errSum = 0.0;
    for (float r : rads)
        errSum += std::abs(r - meanR);
    return static_cast<float>((errSum / n) / meanR);
}

void calculateScore(StrokeScore &score, const StrokeFeatures &features,
                    const StrokeVariables &variables, StrokeResult &result,
                    float rawClosureRatio) {
    score.closureScore = ClosureScore(features, variables);

    // Keep candidate geometry isolated so a lower-scoring shape never overwrites
    // the winning shape's idealCorners.
    StrokeResult triResult{};
    StrokeResult sqResult{};
    StrokeResult circResult{};

    score.triangleShapeFit = CalculateShapeFitTriangle(features, variables, triResult);
    score.squareShapeFit = CalculateShapeFitSquare(features, variables, sqResult);
    score.circleRadiusScore = CalculateCircleRadiusDiff(variables, circResult) * 100;

    score.lineScore = LineScore(features);
    score.triangleScore = TriangleScore(score);
    score.squareScore = SquareScore(score);
    score.circleScore = CircleScore(score, features, variables);

    float triHullScore = 0.0f;
    float rectHullScore = 0.0f;
    if (variables.pointCount >= 6 && features.totalLength > 1e-4f) {
        std::vector<QPointF> pts;
        pts.reserve(static_cast<size_t>(variables.pointCount));
        for (int i = 0; i < variables.pointCount; ++i)
            pts.push_back(variables.points[static_cast<size_t>(i)]);

        const float closureRatio =
            PointDist(pts.front(), pts.back()) / features.totalLength;
        const float effClosure = std::min(closureRatio, rawClosureRatio);
        const std::vector<QPointF> smoothed = SmoothStrokePoints(pts, closureRatio <= 0.22f, 2);
        const std::vector<QPointF> hull = BuildConvexHull(smoothed);
        const float gentleClosure =
            std::clamp(1.0f - std::max(0.0f, closureRatio - 0.05f) / 0.25f, 0.0f, 1.0f) * 100.0f;

        StrokeResult triHullResult{};
        const float triHullFit = CalculateTriangleHullFit(smoothed, hull, effClosure, triHullResult);
        if (triHullFit > 0.0f) {
            triHullScore = triHullFit * 0.88f + gentleClosure * 0.12f;
            if (triHullScore > score.triangleScore) {
                score.triangleScore = triHullScore;
                score.triangleShapeFit = triHullFit;
                triResult = triHullResult;
            }
        }

        StrokeResult rectHullResult{};
        const float rectHullFit = CalculateRectangleHullFit(smoothed, hull, effClosure, rectHullResult);
        if (rectHullFit > 0.0f) {
            rectHullScore = rectHullFit * 0.88f + gentleClosure * 0.12f;
            if (rectHullScore > score.squareScore) {
                score.squareScore = rectHullScore;
                score.squareShapeFit = rectHullFit;
                sqResult = rectHullResult;
            }
        }

        const float relRadErr = RelativeMeanRadialError(smoothed);
        if (((triHullScore > MIN_SCORE || rectHullScore > MIN_SCORE) &&
             relRadErr > StrokeRecognitionConstants::CIRCLE_POLY_ERR_THRESHOLD) ||
            relRadErr > 0.10f) {
            score.circleScore -= StrokeRecognitionConstants::CIRCLE_POLY_PENALTY;
        }
    }

    score.decision = CalculateDecision(score);
    if (score.decision == RECOG_TRIANGLE) {
        result = triResult;
    } else if (score.decision == RECOG_SQUARE) {
        result = sqResult;
    } else if (score.decision == RECOG_CIRCLE) {
        result = circResult;
    }
}

bool calculateProcess(const QMap<long long, QPointF> &points, StrokeVariables &variables,
                      float *outRawClosureRatio) {
    bool resampleOutput = resample(points, variables);
    if (!resampleOutput)
        return false;

    if (outRawClosureRatio) {
        const float rawLen = TotalPathLength(variables);
        *outRawClosureRatio =
            (rawLen > 1e-4f)
                ? (PointDist(variables.points[0], variables.points[variables.pointCount - 1]) /
                   rawLen)
                : 1.0f;
    }

    fixPointsForIntersection(variables);
    CalculateDeltaTheta(variables);
    findTurnRegions(variables);
    return true;
}

int stroke_recognition(const QMap<qint64, QPointF> &points, StrokeVariables &variables,
                       StrokeResult &result) {
    /*
     * Stroke recognition pipeline:
     *
     * 1. Resample the raw stroke to a fixed number of points.
     * 2. Compute segment directions (theta).
     * 3. Compute direction changes (delta theta).
     * 4. Detect turn regions (potential corners).
     * 5. Extract geometric features.
     * 6. Classify the stroke (including smoothed hull-based triangle/rectangle fitting).
     * 7. Generate an ideal representation of the winning shape without cross-shape overwrite.
     */
    StrokeFeatures features;
    variables = StrokeVariables{};
    result = StrokeResult{};
    StrokeScore score;

    float rawClosureRatio = 1.0f;
    bool didsuccess = calculateProcess(points, variables, &rawClosureRatio);

    if (!didsuccess)
        return RECOG_UNKNOWN;

    calculateFeatures(features, variables);

    calculateScore(score, features, variables, result, rawClosureRatio);

#ifdef DEBUG
    printDebugLine(score, features, variables);
#endif

    return score.decision;
}
