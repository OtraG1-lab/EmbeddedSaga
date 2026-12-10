#pragma once
#include <ncnn/net.h>
#include <opencv2/opencv.hpp>
#include <vector>
#include <string>

struct Detection {
    int classId;
    double confidence;
    double x, y, w, h; // Normalized [0, 1]
};

class ObjectDetector {
public:
    bool load(const std::string& paramPath, const std::string& binPath) {
        net_.opt.num_threads = 4;
        net_.opt.use_vulkan_compute = false;
        return net_.load_param(paramPath.c_str()) == 0 &&
               net_.load_model(binPath.c_str()) == 0;
    }

    std::vector<Detection> detect(const cv::Mat& bgrFrame, cv::Mat& debugOverlay, float confThresh = 0.45f) {
        constexpr int inputSize = 320;
        ncnn::Mat in = ncnn::Mat::from_pixels_resize(
            bgrFrame.data, ncnn::Mat::PIXEL_BGR2RGB,
            bgrFrame.cols, bgrFrame.rows, inputSize, inputSize
        );
        const float normVals[3] = {1.0f / 255.0f, 1.0f / 255.0f, 1.0f / 255.0f};
        in.substract_mean_normalize(nullptr, normVals);

        ncnn::Extractor ex = net_.create_extractor();
        ex.input("in0", in);
        ncnn::Mat out;
        ex.extract("out0", out); // Shape: w=2100 proposals, h=84 (4 box + 80 classes)

        std::vector<cv::Rect> boxes;
        std::vector<float> scores;
        std::vector<int> classIds;

        int numProposals = out.w;
        int numClasses = out.h - 4;

        for (int i = 0; i < numProposals; ++i) {
            float maxScore = 0.0f;
            int bestClass = -1;
            for (int c = 0; c < numClasses; ++c) {
                float score = out.row(c + 4)[i];
                if (score > maxScore) {
                    maxScore = score;
                    bestClass = c;
                }
            }
            if (maxScore >= confThresh) {
                float cx = out.row(0)[i] / inputSize;
                float cy = out.row(1)[i] / inputSize;
                float bw = out.row(2)[i] / inputSize;
                float bh = out.row(3)[i] / inputSize;

                int x1 = static_cast<int>((cx - 0.5f * bw) * bgrFrame.cols);
                int y1 = static_cast<int>((cy - 0.5f * bh) * bgrFrame.rows);
                int wPx = static_cast<int>(bw * bgrFrame.cols);
                int hPx = static_cast<int>(bh * bgrFrame.rows);

                boxes.emplace_back(x1, y1, wPx, hPx);
                scores.push_back(maxScore);
                classIds.push_back(bestClass);
            }
        }

        std::vector<int> indices;
        cv::dnn::NMSBoxes(boxes, scores, confThresh, 0.45f, indices);

        std::vector<Detection> results;
        for (int idx : indices) {
            const auto& b = boxes[idx];
            cv::rectangle(debugOverlay, b, {0, 255, 0}, 2);
            cv::putText(debugOverlay, "ID:" + std::to_string(classIds[idx]),
                        {b.x, std::max(15, b.y - 5)}, cv::FONT_HERSHEY_SIMPLEX, 0.5, {0, 255, 0}, 1);

            results.push_back({
                classIds[idx],
                scores[idx],
                static_cast<double>(b.x) / bgrFrame.cols,
                static_cast<double>(b.y) / bgrFrame.rows,
                static_cast<double>(b.width) / bgrFrame.cols,
                static_cast<double>(b.height) / bgrFrame.rows
            });
        }
        return results;
    }

private:
    ncnn::Net net_;
};
