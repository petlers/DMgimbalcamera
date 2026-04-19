#include <opencv2/opencv.hpp>
#include <opencv2/dnn.hpp>
#include <iostream>
#include <vector>
#include <string>
#include <algorithm>

// 纯OpenCV实现的骨架提取（不使用ximgproc）
class CableDetector {
public:
    CableDetector(const std::string& model_path) {
        try {
            net_ = cv::dnn::readNetFromONNX(model_path);
            net_.setPreferableBackend(cv::dnn::DNN_BACKEND_OPENCV);
            net_.setPreferableTarget(cv::dnn::DNN_TARGET_CPU);
            std::cout << "✓ 模型加载成功: " << model_path << std::endl;
        } catch (const cv::Exception& e) {
            std::cerr << "✗ 模型加载失败: " << e.what() << std::endl;
            throw;
        }
    }

    cv::Mat detect(const cv::Mat& image) {
        cv::Mat result = image.clone();

        std::cout << "\n[步骤1] 检测电线区域..." << std::endl;
        std::vector<cv::Rect> cable_regions = detectCableRegions(image);

        std::cout << "[步骤2] 曲线检测（轮廓跟踪）..." << std::endl;
        for (const auto& region : cable_regions) {
            cv::Mat roi = image(region);

            // 检测曲线
            std::vector<std::vector<cv::Point>> curves = detectCurvesInROI(roi, region);

            // 绘制区域框
            cv::rectangle(result, region, cv::Scalar(0, 255, 0), 2);

            // 绘制曲线
            for (const auto& curve : curves) {
                if (curve.size() < 2) continue;

                // 用不同颜色绘制曲线段
                for (size_t i = 0; i < curve.size() - 1; ++i) {
                    // 颜色渐变：从红色到蓝色
                    double ratio = static_cast<double>(i) / curve.size();
                    cv::Scalar color(0, 255 * (1 - ratio), 255 * ratio);
                    cv::line(result, curve[i], curve[i+1], color, 2);
                }

                // 标记起点和终点
                cv::circle(result, curve.front(), 6, cv::Scalar(255, 0, 0), -1);   // 起点：蓝色
                cv::circle(result, curve.back(), 6, cv::Scalar(0, 255, 255), -1);   // 终点：青色
            }

            std::string label = "Cable: " + std::to_string(curves.size()) + " curves";
            cv::putText(result, label, cv::Point(region.x, region.y - 5),
                       cv::FONT_HERSHEY_SIMPLEX, 0.6, cv::Scalar(0, 255, 0), 2);
        }

        // 全局检测备用
        if (cable_regions.empty()) {
            std::cout << "[步骤3] 全局曲线检测..." << std::endl;
            std::vector<std::vector<cv::Point>> global_curves = detectGlobalCurves(image);

            for (const auto& curve : global_curves) {
                if (curve.size() < 2) continue;
                for (size_t i = 0; i < curve.size() - 1; ++i) {
                    cv::line(result, curve[i], curve[i+1], cv::Scalar(255, 0, 0), 2);
                }
            }

            cv::putText(result, "Global: " + std::to_string(global_curves.size()) + " curves", 
                       cv::Point(10, 30), cv::FONT_HERSHEY_SIMPLEX, 0.7, cv::Scalar(255, 0, 0), 2);
        }

        return result;
    }

private:
    cv::dnn::Net net_;

    // 检测电线区域
    std::vector<cv::Rect> detectCableRegions(const cv::Mat& image) {
        std::vector<cv::Rect> regions;

        cv::Mat hsv, mask;
        cv::cvtColor(image, hsv, cv::COLOR_BGR2HSV);

        // 黄色范围（更宽松）
        cv::Scalar lower_yellow(15, 60, 60);
        cv::Scalar upper_yellow(45, 255, 255);
        cv::inRange(hsv, lower_yellow, upper_yellow, mask);

        // 形态学操作
        cv::Mat kernel = cv::getStructuringElement(cv::MORPH_RECT, cv::Size(9, 9));
        cv::morphologyEx(mask, mask, cv::MORPH_CLOSE, kernel);
        cv::morphologyEx(mask, mask, cv::MORPH_OPEN, kernel, cv::Point(-1,-1), 2);

        // 查找轮廓
        std::vector<std::vector<cv::Point>> contours;
        cv::findContours(mask, contours, cv::RETR_EXTERNAL, cv::CHAIN_APPROX_SIMPLE);

        // 筛选并合并相近区域
        for (const auto& contour : contours) {
            double area = cv::contourArea(contour);
            if (area > 200) {
                cv::Rect bbox = cv::boundingRect(contour);
                regions.push_back(bbox);
            }
        }

        std::cout << "  检测到 " << regions.size() << " 个电线区域" << std::endl;
        return regions;
    }

    // 曲线检测：使用轮廓跟踪 + 点采样
    std::vector<std::vector<cv::Point>> detectCurvesInROI(const cv::Mat& roi, const cv::Rect& offset) {
        std::vector<std::vector<cv::Point>> curves;

        cv::Mat gray;
        if (roi.channels() == 3) {
            cv::cvtColor(roi, gray, cv::COLOR_BGR2GRAY);
        } else {
            gray = roi.clone();
        }

        // 自适应阈值
        cv::Mat binary;
        cv::adaptiveThreshold(gray, binary, 255, cv::ADAPTIVE_THRESH_GAUSSIAN_C, 
                             cv::THRESH_BINARY_INV, 11, 2);

        // 查找轮廓（保留所有点）
        std::vector<std::vector<cv::Point>> contours;
        cv::findContours(binary, contours, cv::RETR_EXTERNAL, cv::CHAIN_APPROX_NONE);

        for (const auto& contour : contours) {
            if (contour.size() < 15) continue;  // 太短的忽略

            // 采样点（均匀间隔）
            std::vector<cv::Point> sampled;
            int step = std::max(1, static_cast<int>(contour.size() / 50));  // 最多50个点

            for (size_t i = 0; i < contour.size(); i += step) {
                cv::Point pt = contour[i];
                pt.x += offset.x;
                pt.y += offset.y;
                sampled.push_back(pt);
            }

            // 确保包含最后一个点
            if (!contour.empty()) {
                cv::Point last = contour.back();
                last.x += offset.x;
                last.y += offset.y;
                if (sampled.empty() || sampled.back() != last) {
                    sampled.push_back(last);
                }
            }

            if (sampled.size() >= 2) {
                curves.push_back(sampled);
            }
        }

        std::cout << "  区域内检测到 " << curves.size() << " 条曲线" << std::endl;
        return curves;
    }

    // 全局曲线检测
    std::vector<std::vector<cv::Point>> detectGlobalCurves(const cv::Mat& image) {
        std::vector<std::vector<cv::Point>> curves;

        cv::Mat gray;
        cv::cvtColor(image, gray, cv::COLOR_BGR2GRAY);

        cv::Mat edges;
        cv::Canny(gray, edges, 30, 100);

        std::vector<std::vector<cv::Point>> contours;
        cv::findContours(edges, contours, cv::RETR_LIST, cv::CHAIN_APPROX_NONE);

        for (const auto& contour : contours) {
            if (contour.size() > 25) {
                curves.push_back(contour);
            }
        }

        std::cout << "  全局检测到 " << curves.size() << " 条曲线" << std::endl;
        return curves;
    }

    cv::Mat preprocess(const cv::Mat& image) {
        cv::Mat resized;
        cv::resize(image, resized, cv::Size(320, 320));
        cv::Mat blob = cv::dnn::blobFromImage(resized, 1.0/255.0, cv::Size(320, 320),
                                             cv::Scalar(0.485, 0.456, 0.406), true, false);
        return blob;
    }
};

int main(int argc, char** argv) {
    std::string image_path = "/home/phj/Desktop/gimbal_ws/src/mobilenet_detector/training/data/images/train/cable10.jpg";
    std::string model_path = "/home/phj/Desktop/gimbal_ws/src/mobilenet_detector/models/cable_mobile_opencv.onnx";

    if (argc > 1) image_path = argv[1];
    if (argc > 2) model_path = argv[2];

    std::cout << "========================================" << std::endl;
    std::cout << "电线曲线检测程序（纯OpenCV版）" << std::endl;
    std::cout << "========================================" << std::endl;
    std::cout << "图像路径: " << image_path << std::endl;

    cv::Mat image = cv::imread(image_path);
    if (image.empty()) {
        std::cerr << "✗ 无法读取图像: " << image_path << std::endl;
        return -1;
    }
    std::cout << "✓ 图像读取成功: " << image.cols << "x" << image.rows << std::endl;

    try {
        CableDetector detector(model_path);
        cv::Mat result = detector.detect(image);

        std::cout << "\n========================================" << std::endl;
        std::cout << "显示结果（按任意键退出）" << std::endl;
        std::cout << "========================================" << std::endl;

        // 创建对比
        cv::Mat combined;
        cv::hconcat(image, result, combined);

        cv::putText(combined, "Original", cv::Point(10, 30),
                   cv::FONT_HERSHEY_SIMPLEX, 1, cv::Scalar(0, 0, 255), 2);
        cv::putText(combined, "Curve Detection", cv::Point(image.cols + 10, 30),
                   cv::FONT_HERSHEY_SIMPLEX, 1, cv::Scalar(0, 0, 255), 2);

        double scale = 800.0 / combined.cols;
        cv::Mat display;
        cv::resize(combined, display, cv::Size(), scale, scale);

        cv::imshow("Cable Curve Detection", display);
        cv::waitKey(0);

        std::string output_path = image_path.substr(0, image_path.find_last_of('.')) + "_curves.jpg";
        cv::imwrite(output_path, result);
        std::cout << "✓ 结果已保存: " << output_path << std::endl;

    } catch (const std::exception& e) {
        std::cerr << "✗ 检测失败: " << e.what() << std::endl;
        return -1;
    }

    return 0;
}