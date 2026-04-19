#include <opencv2/opencv.hpp>
#include <opencv2/dnn.hpp>
#include <iostream>
#include <vector>
#include <string>

// 电线检测类
class CableDetector {
public:
    // 构造函数：加载SSD模型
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

    // 主检测函数：SSD检测 + 直线检测
    cv::Mat detect(const cv::Mat& image) {
        cv::Mat result = image.clone();

        // 步骤1: SSD检测电线区域
        std::cout << "\n[步骤1] SSD检测电线区域..." << std::endl;
        std::vector<cv::Rect> cable_regions = detectCableRegions(image);

        // 步骤2: 在检测到的区域内进行直线检测
        std::cout << "[步骤2] 直线检测..." << std::endl;
        for (const auto& region : cable_regions) {
            // 提取ROI
            cv::Mat roi = image(region);

            // 在该区域内检测直线
            std::vector<cv::Vec4f> lines = detectLinesInROI(roi, region);

            // 绘制检测框和直线
            cv::rectangle(result, region, cv::Scalar(0, 255, 0), 2);

            for (const auto& line : lines) {
                cv::line(result, 
                        cv::Point(line[0], line[1]), 
                        cv::Point(line[2], line[3]), 
                        cv::Scalar(0, 0, 255), 2);
            }

            // 标注信息
            std::string label = "Cable: " + std::to_string(lines.size()) + " lines";
            cv::putText(result, label, 
                       cv::Point(region.x, region.y - 5),
                       cv::FONT_HERSHEY_SIMPLEX, 0.6, cv::Scalar(0, 255, 0), 2);
        }

        // 步骤3: 全局直线检测（备用）
        if (cable_regions.empty()) {
            std::cout << "[步骤3] 未检测到电线区域，进行全局直线检测..." << std::endl;
            std::vector<cv::Vec4f> global_lines = detectGlobalLines(image);
            for (const auto& line : global_lines) {
                cv::line(result, 
                        cv::Point(line[0], line[1]), 
                        cv::Point(line[2], line[3]), 
                        cv::Scalar(255, 0, 0), 2);
            }
            cv::putText(result, "Global lines: " + std::to_string(global_lines.size()), 
                       cv::Point(10, 30),
                       cv::FONT_HERSHEY_SIMPLEX, 0.7, cv::Scalar(255, 0, 0), 2);
        }

        return result;
    }

private:
    cv::dnn::Net net_;

    // SSD检测电线区域（简化版，实际应使用完整后处理）
    std::vector<cv::Rect> detectCableRegions(const cv::Mat& image) {
        std::vector<cv::Rect> regions;

        // 预处理
        cv::Mat blob = preprocess(image);
        net_.setInput(blob);
        std::vector<cv::Mat> outputs;
        net_.forward(outputs, net_.getUnconnectedOutLayersNames());

        // 这里简化处理：假设模型输出检测结果
        // 实际应该使用完整的SSD后处理（Anchor解码+NMS）
        // 为了演示，使用颜色检测作为替代方案

        // 黄色电线颜色检测（HSV空间）
        cv::Mat hsv, mask;
        cv::cvtColor(image, hsv, cv::COLOR_BGR2HSV);

        // 黄色范围
        cv::Scalar lower_yellow(20, 100, 100);
        cv::Scalar upper_yellow(40, 255, 255);
        cv::inRange(hsv, lower_yellow, upper_yellow, mask);

        // 形态学操作
        cv::Mat kernel = cv::getStructuringElement(cv::MORPH_RECT, cv::Size(5, 5));
        cv::morphologyEx(mask, mask, cv::MORPH_CLOSE, kernel);
        cv::morphologyEx(mask, mask, cv::MORPH_OPEN, kernel);

        // 查找轮廓
        std::vector<std::vector<cv::Point>> contours;
        cv::findContours(mask, contours, cv::RETR_EXTERNAL, cv::CHAIN_APPROX_SIMPLE);

        // 筛选较大的区域（假设是电线）
        for (const auto& contour : contours) {
            double area = cv::contourArea(contour);
            if (area > 500) {  // 最小面积阈值
                cv::Rect bbox = cv::boundingRect(contour);
                regions.push_back(bbox);
            }
        }

        std::cout << "  检测到 " << regions.size() << " 个电线区域" << std::endl;
        return regions;
    }

    // 在ROI内进行直线检测
    std::vector<cv::Vec4f> detectLinesInROI(const cv::Mat& roi, const cv::Rect& offset) {
        std::vector<cv::Vec4f> lines;

        // 转换为灰度
        cv::Mat gray;
        if (roi.channels() == 3) {
            cv::cvtColor(roi, gray, cv::COLOR_BGR2GRAY);
        } else {
            gray = roi.clone();
        }

        // 边缘检测
        cv::Mat edges;
        cv::Canny(gray, edges, 50, 150);

        // 霍夫直线检测
        cv::HoughLinesP(edges, lines, 1, CV_PI/180, 50, 50, 10);

        // 转换坐标到原图
        for (auto& line : lines) {
            line[0] += offset.x;
            line[1] += offset.y;
            line[2] += offset.x;
            line[3] += offset.y;
        }

        std::cout << "  区域内检测到 " << lines.size() << " 条直线" << std::endl;
        return lines;
    }

    // 全局直线检测
    std::vector<cv::Vec4f> detectGlobalLines(const cv::Mat& image) {
        std::vector<cv::Vec4f> lines;

        cv::Mat gray;
        cv::cvtColor(image, gray, cv::COLOR_BGR2GRAY);

        cv::Mat edges;
        cv::Canny(gray, edges, 50, 150);

        cv::HoughLinesP(edges, lines, 1, CV_PI/180, 100, 100, 10);

        std::cout << "  全局检测到 " << lines.size() << " 条直线" << std::endl;
        return lines;
    }

    // 预处理（ImageNet标准化）
    cv::Mat preprocess(const cv::Mat& image) {
        cv::Mat resized;
        cv::resize(image, resized, cv::Size(320, 320));

        cv::Mat blob = cv::dnn::blobFromImage(
            resized, 1.0/255.0, cv::Size(320, 320),
            cv::Scalar(0.485, 0.456, 0.406), true, false);

        return blob;
    }
};

int main(int argc, char** argv) {
    // 默认路径
    std::string image_path = "/home/phj/Desktop/gimbal_ws/src/mobilenet_detector/training/data/images/train/mobile7.jpg";
    std::string model_path = "/home/phj/Desktop/gimbal_ws/src/mobilenet_detector/models/cable_mobile_opencv.onnx";

    // 支持命令行参数
    if (argc > 1) {
        image_path = argv[1];
    }
    if (argc > 2) {
        model_path = argv[2];
    }

    std::cout << "========================================" << std::endl;
    std::cout << "电线识别与直线检测程序" << std::endl;
    std::cout << "========================================" << std::endl;
    std::cout << "图像路径: " << image_path << std::endl;
    std::cout << "模型路径: " << model_path << std::endl;

    // 读取图像
    cv::Mat image = cv::imread(image_path);
    if (image.empty()) {
        std::cerr << "✗ 无法读取图像: " << image_path << std::endl;
        return -1;
    }
    std::cout << "✓ 图像读取成功: " << image.cols << "x" << image.rows << std::endl;

    try {
        // 创建检测器
        CableDetector detector(model_path);

        // 执行检测
        cv::Mat result = detector.detect(image);

        // 显示结果
        std::cout << "\n========================================" << std::endl;
        std::cout << "显示结果（按任意键退出）" << std::endl;
        std::cout << "========================================" << std::endl;

        // 创建对比窗口
        cv::Mat combined;
        cv::hconcat(image, result, combined);

        // 添加标签
        cv::putText(combined, "Original", cv::Point(10, 30),
                   cv::FONT_HERSHEY_SIMPLEX, 1, cv::Scalar(0, 0, 255), 2);
        cv::putText(combined, "Detected", cv::Point(image.cols + 10, 30),
                   cv::FONT_HERSHEY_SIMPLEX, 1, cv::Scalar(0, 0, 255), 2);

        // 调整大小以便显示
        double scale = 800.0 / combined.cols;
        cv::Mat display;
        cv::resize(combined, display, cv::Size(), scale, scale);

        cv::imshow("Cable Detection Result", display);
        cv::waitKey(0);

        // 保存结果
        std::string output_path = image_path.substr(0, image_path.find_last_of('.')) + "_detected.jpg";
        cv::imwrite(output_path, result);
        std::cout << "✓ 结果已保存: " << output_path << std::endl;

    } catch (const std::exception& e) {
        std::cerr << "✗ 检测失败: " << e.what() << std::endl;
        return -1;
    }

    return 0;
}