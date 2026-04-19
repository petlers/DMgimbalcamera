#include <rclcpp/rclcpp.hpp>
#include <sensor_msgs/msg/image.hpp>
#include <cv_bridge/cv_bridge.h>
#include <sensor_msgs/image_encodings.hpp>
#include <std_msgs/msg/header.hpp>
#include <opencv2/opencv.hpp>
#include <opencv2/dnn.hpp>
#include <vector>
#include <algorithm>
#include <cmath>

namespace mobilenet_detector
{

// ============ SSD配置结构体，超参数配置 ============
// 6层特征图feature_map_sizes对应6种Anchor尺寸（多尺度检测）
struct SSDConfig {
    int input_size = 320;    //网络输入320x320
    std::vector<int> feature_map_sizes = {20, 10, 5, 3, 2, 1};       // 6个特征层大小
    std::vector<std::vector<int>> aspect_ratios = {{2, 3}, {2, 3}, {2, 3}, {2, 3}, {2, 3}, {2, 3}};   // 每层的长宽比
    std::vector<float> min_sizes = {60.0f, 105.0f, 150.0f, 195.0f, 240.0f, 285.0f};   // 每层最小Anchor尺寸（像素）
    std::vector<float> max_sizes = {105.0f, 150.0f, 195.0f, 240.0f, 285.0f, 330.0f};  // 每层最大Anchor尺寸
    std::vector<float> box_coder_weights = {10.0f, 10.0f, 5.0f, 5.0f};                // 框编解码权重
    float confidence_threshold = 0.5f;       // 置信度阈值：低于0.5的检测丢弃
    float nms_threshold = 0.45f;              // NMS阈值：IoU>0.45认为是同一个目标
    int max_detections = 300;                // 最多保留300个候选框
};

struct Detection {
    int class_id;
    float confidence;
    cv::Rect bbox;
    std::string class_name;
};

class SSDAnchorGenerator {
public:
    explicit SSDAnchorGenerator(const SSDConfig& config) : config_(config) {
        generate_anchors();
    }

    const std::vector<std::vector<float>>& get_anchors() const {
        return anchors_;
    }

private:
    SSDConfig config_;
    std::vector<std::vector<float>> anchors_;

    void generate_anchors() {
        anchors_.clear();
        // 遍历6层特征层
        for (size_t k = 0; k < config_.feature_map_sizes.size(); ++k) {
            int f_size = config_.feature_map_sizes[k];

            // 遍历每个特征层下的所有特征点
            for (int i = 0; i < f_size; ++i) {
                for (int j = 0; j < f_size; ++j) {

                    // 中心点皈依花坐标
                    float cx = (j + 0.5f) / f_size;
                    float cy = (i + 0.5f) / f_size;
                    
                    // 小正方形 Anchor
                    float s_k = config_.min_sizes[k] / config_.input_size;
                    anchors_.push_back({cx, cy, s_k, s_k});

                    // 大正方形 Anchor
                    float s_k_prime = std::sqrt(config_.min_sizes[k] * config_.max_sizes[k]) / config_.input_size;
                    anchors_.push_back({cx, cy, s_k_prime, s_k_prime});
                    
                    for (int ar : config_.aspect_ratios[k]) {
                        float sqrt_ar = std::sqrt(static_cast<float>(ar));
                        float w = s_k * sqrt_ar;
                        float h = s_k / sqrt_ar;
                        anchors_.push_back({cx, cy, w, h});
                        anchors_.push_back({cx, cy, h, w});
                    }
                }
            }
        }
    }
};

class BoxCoder {
public:
    explicit BoxCoder(const std::vector<float>& weights) : weights_(weights) {}

    std::vector<float> decode(const std::vector<float>& rel_codes, const std::vector<float>& anchor) {
        float cx = anchor[0], cy = anchor[1], w = anchor[2], h = anchor[3];
        float dx = rel_codes[0], dy = rel_codes[1], dw = rel_codes[2], dh = rel_codes[3];
        float pred_cx = dx / weights_[0] * w + cx;
        float pred_cy = dy / weights_[1] * h + cy;
        float pred_w = std::exp(dw / weights_[2]) * w;
        float pred_h = std::exp(dh / weights_[3]) * h;
        float x1 = pred_cx - 0.5f * pred_w;
        float y1 = pred_cy - 0.5f * pred_h;
        float x2 = pred_cx + 0.5f * pred_w;
        float y2 = pred_cy + 0.5f * pred_h;
        return {x1, y1, x2, y2};
    }

private:
    std::vector<float> weights_;
};

// ============ MobileNet检测节点（添加订阅提示） ============
class MobileNetDetector : public rclcpp::Node
{
public:
    MobileNetDetector() : Node("mobilenet_detector"),
        anchor_gen_(config_),
        box_coder_(config_.box_coder_weights),
        first_frame_received_(false)
    {
        config_.input_size = declare_parameter<int>("input_size", 320);
        config_.confidence_threshold = declare_parameter<double>("confidence_threshold", 0.5);
        config_.nms_threshold = declare_parameter<double>("nms_threshold", 0.45);
        model_path_ = declare_parameter<std::string>("model_path", 
            "/home/phj/Desktop/gimbal_ws/src/mobilenet_detector/models/cable_mobile_opencv.onnx");

        class_names_ = {"background", "cable", "mobile"};

        RCLCPP_INFO(get_logger(), "========================================");
        RCLCPP_INFO(get_logger(), "SSD-Lite320 检测节点启动");
        RCLCPP_INFO(get_logger(), "========================================");
        RCLCPP_INFO(get_logger(), "输入尺寸: %dx%d", config_.input_size, config_.input_size);
        RCLCPP_INFO(get_logger(), "Anchor数量: %zu", anchor_gen_.get_anchors().size());
        RCLCPP_INFO(get_logger(), "类别: background, cable, mobile");

        loadNetwork();

        // 创建订阅
        image_sub_ = create_subscription<sensor_msgs::msg::Image>(
            "/image_raw", 10,
            std::bind(&MobileNetDetector::imageCallback, this, std::placeholders::_1));

        image_pub_ = create_publisher<sensor_msgs::msg::Image>("/detection_result", 10);

        RCLCPP_INFO(get_logger(), "----------------------------------------");
        RCLCPP_INFO(get_logger(), "✓ 已订阅话题: /image_raw");
        RCLCPP_INFO(get_logger(), "✓ 等待图像输入...");
        RCLCPP_INFO(get_logger(), "----------------------------------------");
    }

private:
    void loadNetwork()
    {
        try {
            net_ = cv::dnn::readNetFromONNX(model_path_);
            net_.setPreferableBackend(cv::dnn::DNN_BACKEND_OPENCV);
            net_.setPreferableTarget(cv::dnn::DNN_TARGET_CPU);
            RCLCPP_INFO(get_logger(), "✓ 模型加载成功: %s", model_path_.c_str());
        } catch (const cv::Exception& e) {
            RCLCPP_ERROR(get_logger(), "✗ 模型加载失败: %s", e.what());
            rclcpp::shutdown();
        }
    }

    void imageCallback(const sensor_msgs::msg::Image::SharedPtr msg)
    {
        // 第一次收到图像时的提示
        if (!first_frame_received_) {
            first_frame_received_ = true;
            RCLCPP_INFO(get_logger(), "========================================");
            RCLCPP_INFO(get_logger(), "✓✓✓ 图像输入成功！开始检测 ✓✓✓");
            RCLCPP_INFO(get_logger(), "图像尺寸: %dx%d", msg->width, msg->height);
            RCLCPP_INFO(get_logger(), "编码格式: %s", msg->encoding.c_str());
            RCLCPP_INFO(get_logger(), "========================================");
        }

        try {
            cv_bridge::CvImagePtr cv_ptr = cv_bridge::toCvCopy(msg, sensor_msgs::image_encodings::BGR8);
            cv::Mat frame = cv_ptr->image;

            cv::Mat blob = preprocess(frame);
            net_.setInput(blob);
            std::vector<cv::Mat> outputs;
            net_.forward(outputs, net_.getUnconnectedOutLayersNames());

            std::vector<Detection> detections = postprocess(outputs, frame.cols, frame.rows);
            cv::Mat result = visualizeDetections(frame, detections);

            cv_bridge::CvImage out_msg;
            out_msg.header = msg->header;
            out_msg.encoding = "bgr8";
            out_msg.image = result;
            auto msg_ptr = out_msg.toImageMsg();
            image_pub_->publish(*msg_ptr);

            // 检测日志
            if (!detections.empty()) {
                std::string det_str;
                for (const auto& d : detections) {
                    det_str += d.class_name + "(" + std::to_string(static_cast<int>(d.confidence * 100)) + "%) ";
                }
                RCLCPP_INFO(get_logger(), "[检测] %zu 个目标: %s", detections.size(), det_str.c_str());
            }

        } catch (const cv_bridge::Exception& e) {
            RCLCPP_ERROR(get_logger(), "图像转换失败: %s", e.what());
        } catch (const std::exception& e) {
            RCLCPP_ERROR(get_logger(), "处理失败: %s", e.what());
        }
    }

    cv::Mat preprocess(const cv::Mat& frame)
    {
        cv::Mat resized;
        cv::resize(frame, resized, cv::Size(config_.input_size, config_.input_size));
        cv::Mat blob = cv::dnn::blobFromImage(
            resized, 1.0 / 255.0,
            cv::Size(config_.input_size, config_.input_size),
            cv::Scalar(0.485, 0.456, 0.406),
            true, false);
        float std[3] = {0.229f, 0.224f, 0.225f};
        for (int c = 0; c < 3; ++c) {
            float* data = blob.ptr<float>(0, c);
            for (int i = 0; i < config_.input_size * config_.input_size; ++i) {
                data[i] /= std[c];
            }
        }
        return blob;
    }

    std::vector<Detection> postprocess(const std::vector<cv::Mat>& outputs, int orig_w, int orig_h)
    {
        std::vector<Detection> detections;
        if (outputs.size() < 2) return detections;

        cv::Mat bbox_reg = outputs[0];
        cv::Mat cls_probs = outputs[1];
        if (bbox_reg.dims == 3) bbox_reg = bbox_reg.reshape(1, bbox_reg.size[1]);
        if (cls_probs.dims == 3) cls_probs = cls_probs.reshape(1, cls_probs.size[1]);

        int num_anchors = bbox_reg.rows;
        const auto& anchors = anchor_gen_.get_anchors();
        if (num_anchors != static_cast<int>(anchors.size())) {
            RCLCPP_ERROR(get_logger(), "Anchor数量不匹配: %d vs %zu", num_anchors, anchors.size());
            return detections;
        }

        struct Candidate { float score; int class_id; int anchor_idx; };
        std::vector<Candidate> candidates;

        for (int i = 0; i < num_anchors; ++i) {
            const float* probs = cls_probs.ptr<float>(i);
            for (int c = 1; c < 3; ++c) {
                float score = probs[c];
                if (score > config_.confidence_threshold) {
                    candidates.push_back({score, c, i});
                }
            }
        }

        std::sort(candidates.begin(), candidates.end(),
                  [](const Candidate& a, const Candidate& b) { return a.score > b.score; });
        if (candidates.size() > static_cast<size_t>(config_.max_detections)) {
            candidates.resize(config_.max_detections);
        }

        std::vector<bool> suppressed(candidates.size(), false);
        for (int cls = 1; cls < 3; ++cls) {
            std::vector<cv::Rect> class_boxes;
            std::vector<float> class_scores;
            std::vector<int> class_indices;

            for (size_t i = 0; i < candidates.size(); ++i) {
                if (suppressed[i] || candidates[i].class_id != cls) continue;
                int idx = candidates[i].anchor_idx;
                std::vector<float> rel_codes = {
                    bbox_reg.ptr<float>(idx)[0], bbox_reg.ptr<float>(idx)[1],
                    bbox_reg.ptr<float>(idx)[2], bbox_reg.ptr<float>(idx)[3]
                };
                std::vector<float> box = box_coder_.decode(rel_codes, anchors[idx]);
                int x1 = static_cast<int>(box[0] * orig_w);
                int y1 = static_cast<int>(box[1] * orig_h);
                int x2 = static_cast<int>(box[2] * orig_w);
                int y2 = static_cast<int>(box[3] * orig_h);
                x1 = std::max(0, std::min(x1, orig_w - 1));
                y1 = std::max(0, std::min(y1, orig_h - 1));
                x2 = std::max(0, std::min(x2, orig_w - 1));
                y2 = std::max(0, std::min(y2, orig_h - 1));
                if (x2 > x1 && y2 > y1) {
                    class_boxes.push_back(cv::Rect(x1, y1, x2 - x1, y2 - y1));
                    class_scores.push_back(candidates[i].score);
                    class_indices.push_back(i);
                }
            }
            if (class_boxes.empty()) continue;

            std::vector<int> nms_indices;
            cv::dnn::NMSBoxes(class_boxes, class_scores, config_.confidence_threshold,
                             config_.nms_threshold, nms_indices);
            for (int idx : nms_indices) {
                Detection det;
                det.class_id = cls;
                det.class_name = class_names_[cls];
                det.confidence = class_scores[idx];
                det.bbox = class_boxes[idx];
                detections.push_back(det);
                suppressed[class_indices[idx]] = true;
            }
        }
        return detections;
    }

    cv::Mat visualizeDetections(const cv::Mat& frame, const std::vector<Detection>& detections)
    {
        cv::Mat result = frame.clone();
        for (const auto& det : detections) {
            cv::Scalar color = (det.class_id == 1) ? cv::Scalar(0, 255, 0) : cv::Scalar(255, 0, 0);
            cv::rectangle(result, det.bbox, color, 2);
            std::string label = det.class_name + ": " + std::to_string(static_cast<int>(det.confidence * 100)) + "%";
            int baseline;
            cv::Size text_size = cv::getTextSize(label, cv::FONT_HERSHEY_SIMPLEX, 0.5, 2, &baseline);
            cv::rectangle(result,
                         cv::Point(det.bbox.x, det.bbox.y - text_size.height - 4),
                         cv::Point(det.bbox.x + text_size.width, det.bbox.y),
                         color, -1);
            cv::putText(result, label,
                       cv::Point(det.bbox.x, det.bbox.y - 4),
                       cv::FONT_HERSHEY_SIMPLEX, 0.5, cv::Scalar(255, 255, 255), 2);
        }
        return result;
    }

    SSDConfig config_;
    SSDAnchorGenerator anchor_gen_;
    BoxCoder box_coder_;
    cv::dnn::Net net_;
    std::vector<std::string> class_names_;
    std::string model_path_;
    rclcpp::Subscription<sensor_msgs::msg::Image>::SharedPtr image_sub_;
    rclcpp::Publisher<sensor_msgs::msg::Image>::SharedPtr image_pub_;
    bool first_frame_received_;  // 标记是否收到第一帧
};

}  // namespace mobilenet_detector

int main(int argc, char **argv)
{
    rclcpp::init(argc, argv);
    auto node = std::make_shared<mobilenet_detector::MobileNetDetector>();
    rclcpp::spin(node);
    rclcpp::shutdown();
    return 0;
}