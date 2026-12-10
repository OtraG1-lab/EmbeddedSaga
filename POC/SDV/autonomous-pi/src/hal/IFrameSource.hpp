#pragma once
#include <opencv2/opencv.hpp>

class IFrameSource {
public:
    virtual ~IFrameSource() = default;
    virtual bool open() = 0;
    virtual bool readFrame(cv::Mat& outBgrFrame) = 0;
};
