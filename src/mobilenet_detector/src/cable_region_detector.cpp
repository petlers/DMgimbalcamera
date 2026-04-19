#include <opencv2/opencv.hpp>
#include <opencv2/dnn.hpp>
#include <iostream>
#include <vector>
#include <string>

// 电线区域检测类（仅检测区域，不检测直线）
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

    // 主检测函数：只检测电线区域
    cv::Mat detect(const cv::Mat& image) {
        cv::Mat result = image.clone();

        std::cout << "\n[步骤1] 检测电线区域..." << std::endl;
        std::vector<CableRegion> cable_regions = detectCableRegions(image);

        std::cout << "[步骤2] 绘制检测结果..." << std::endl;
        for (const auto& region : cable_regions) {
            // 绘制检测框
            cv::Scalar color = (region.class_id == 1) ? cv::Scalar(0, 255, 0) : cv::Scalar(255, 0, 0);
            cv::rectangle(result, region.bbox, color, 2);

            // 标注信息
            std::string label = region.class_name + ": " + 
                              std::to_string(static_cast<int>(region.confidence * 100)) + "%";

            int baseline;
            cv::Size text_size = cv::getTextSize(label, cv::FONT_HERSHEY_SIMPLEX, 0.6, 2, &baseline);
            cv::rectangle(result, 
                         cv::Point(region.bbox.x, region.bbox.y - text_size.height - 4),
                         cv::Point(region.bbox.x + text_size.width, region.bbox.y),
                         color, -1);
            cv::putText(result, label, 
                       cv::Point(region.bbox.x, region.bbox.y - 5),
                       cv::FONT_HERSHEY_SIMPLEX, 0.6, cv::Scalar(255, 255, 255), 2);
        }

        // 显示统计信息
        std::string stats = "Total: " + std::to_string(cable_regions.size()) + " regions";
        cv::putText(result, stats, cv::Point(10, 30),
                   cv::FONT_HERSHEY_SIMPLEX, 0.7, cv::Scalar(0, 0, 255), 2);

        std::cout << "  检测到 " << cable_regions.size() << " 个电线区域" << std::endl;
        return result;
    }

private:
    struct CableRegion {
        cv::Rect bbox;
        int class_id;
        std::string class_name;
        float confidence;
    };

    cv::dnn::Net net_;

    // 检测电线区域（基于颜色）
    std::vector<CableRegion> detectCableRegions(const cv::Mat& image) {
        std::vector<CableRegion> regions;

        // 黄色电线颜色检测（HSV空间）
        cv::Mat hsv, mask;
        cv::cvtColor(image, hsv, cv::COLOR_BGR2HSV);

        // 黄色范围
        cv::Scalar lower_yellow(15, 60, 60);
        cv::Scalar upper_yellow(45, 255, 255);
        cv::inRange(hsv, lower_yellow, upper_yellow, mask);

        // 形态学操作
        cv::Mat kernel = cv::getStructuringElement(cv::MORPH_RECT, cv::Size(7, 7));
        cv::morphologyEx(mask, mask, cv::MORPH_CLOSE, kernel);
        cv::morphologyEx(mask, mask, cv::MORPH_OPEN, kernel);

        // 查找轮廓
        std::vector<std::vector<cv::Point>> contours;
        cv::findContours(mask, contours, cv::RETR_EXTERNAL, cv::CHAIN_APPROX_SIMPLE);

        // 筛选较大的区域
        for (const auto& contour : contours) {
            double area = cv::contourArea(contour);
            if (area > 300) {
                cv::Rect bbox = cv::boundingRect(contour);

                // 计算简单的"置信度"（基于面积和形状）
                float confidence = std::min(0.99f, static_cast<float>(area / 1000.0));

                CableRegion region;
                region.bbox = bbox;
                region.class_id = 1;  // cable
                region.class_name = "cable";
                region.confidence = confidence;
                regions.push_back(region);
            }
        }

        return regions;
    }
};

int main(int argc, char** argv) {
    std::string image_path = "/home/phj/Desktop/gimbal_ws/src/mobilenet_detector/training/data/images/train/mobile7.jpg";
    std::string model_path = "/home/phj/Desktop/gimbal_ws/src/mobilenet_detector/models/cable_mobile_opencv.onnx";

    if (argc > 1) image_path = argv[1];
    if (argc > 2) model_path = argv[2];

    std::cout << "========================================" << std::endl;
    std::cout << "电线区域检测程序（无直线检测）" << std::endl;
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

        // 创建对比窗口
        cv::Mat combined;
        cv::hconcat(image, result, combined);

        cv::putText(combined, "Original", cv::Point(10, 30),
                   cv::FONT_HERSHEY_SIMPLEX, 1, cv::Scalar(0, 0, 255), 2);
        cv::putText(combined, "Region Detection", cv::Point(image.cols + 10, 30),
                   cv::FONT_HERSHEY_SIMPLEX, 1, cv::Scalar(0, 0, 255), 2);

        double scale = 800.0 / combined.cols;
        cv::Mat display;
        cv::resize(combined, display, cv::Size(), scale, scale);

        cv::imshow("Cable Region Detection", display);
        cv::waitKey(0);

        std::string output_path = image_path.substr(0, image_path.find_last_of('.')) + "_regions.jpg";
        cv::imwrite(output_path, result);
        std::cout << "✓ 结果已保存: " << output_path << std::endl;

    } catch (const std::exception& e) {
        std::cerr << "✗ 检测失败: " << e.what() << std::endl;
        return -1;
    }

    return 0;
}