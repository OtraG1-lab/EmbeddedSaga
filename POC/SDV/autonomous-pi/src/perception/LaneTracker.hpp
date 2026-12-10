#pragma once
#include <opencv2/opencv.hpp>
#include <vector>
#include <cmath>

struct LaneResult {
    double lateralOffset{0.0}; // Normalized [-1.0, 1.0], 0.0 = centered
    double curvature{0.0};
    double confidence{0.0};
};

class LaneTracker {
public:
    LaneResult process(const cv::Mat& bgrFrame, cv::Mat& debugOverlay) {
        LaneResult res;
        int w = bgrFrame.cols;
        int h = bgrFrame.rows;

        // 1. Grayscale + Gaussian Blur + Canny Edges
        cv::Mat gray, blur, edges;
        cv::cvtColor(bgrFrame, gray, cv::COLOR_BGR2GRAY);
        cv::GaussianBlur(gray, blur, cv::Size(5, 5), 0);
        cv::Canny(blur, edges, 50, 150);

        // 2. Trapezoidal ROI mask for road surface
        cv::Mat mask = cv::Mat::zeros(edges.size(), edges.type());
        std::vector<cv::Point> roi = {
            {static_cast<int>(w * 0.10), h},
            {static_cast<int>(w * 0.43), static_cast<int>(h * 0.60)},
            {static_cast<int>(w * 0.57), static_cast<int>(h * 0.60)},
            {static_cast<int>(w * 0.92), h}
        };
        cv::fillConvexPoly(mask, roi, cv::Scalar(255));
        cv::Mat maskedEdges;
        cv::bitwise_and(edges, mask, maskedEdges);

        // 3. Probabilistic Hough Transform
        std::vector<cv::Vec4i> lines;
        cv::HoughLinesP(maskedEdges, lines, 1, CV_PI / 180, 30, 30, 50);

        double leftXSum = 0.0; int leftCount = 0;
        double rightXSum = 0.0; int rightCount = 0;
        int yEval = static_cast<int>(h * 0.85);

        for (const auto& l : lines) {
            double dx = l[2] - l[0];
            double dy = l[3] - l[1];
            if (std::abs(dx) < 1e-3) continue;
            double slope = dy / dx;
            if (std::abs(slope) < 0.45) continue; // Reject horizontal lines

            double xAtEval = l[0] + (yEval - l[1]) / slope;
            if (slope < 0 && xAtEval < w * 0.5) {
                leftXSum += xAtEval;
                leftCount++;
                cv::line(debugOverlay, {l[0], l[1]}, {l[2], l[3]}, {255, 180, 0}, 2);
            } else if (slope > 0 && xAtEval > w * 0.5) {
                rightXSum += xAtEval;
                rightCount++;
                cv::line(debugOverlay, {l[0], l[1]}, {l[2], l[3]}, {0, 200, 255}, 2);
            }
        }

        double leftX = (leftCount > 0) ? (leftXSum / leftCount) : (w * 0.22);
        double rightX = (rightCount > 0) ? (rightXSum / rightCount) : (w * 0.78);
        double laneCenter = 0.5 * (leftX + rightX);

        res.lateralOffset = std::clamp((laneCenter - (w * 0.5)) / (w * 0.5), -1.0, 1.0);
        res.confidence = (leftCount > 0 && rightCount > 0) ? 0.95 : ((leftCount + rightCount > 0) ? 0.65 : 0.1);

        cv::circle(debugOverlay, {static_cast<int>(laneCenter), yEval}, 6, {0, 255, 0}, -1);
        cv::line(debugOverlay, {w / 2, yEval - 15}, {w / 2, yEval + 15}, {0, 0, 255}, 2);
        return res;
    }
};
