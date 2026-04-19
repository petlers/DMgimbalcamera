#!/usr/bin/env python3
"""
OpenCV兼容的SSD ONNX导出脚本（修复版）
匹配训练时的模型结构
"""
import torch
import torch.nn as nn
import torch.nn.functional as F
import torchvision
from torchvision.models.detection import ssdlite320_mobilenet_v3_large
from torchvision.models.detection.ssd import SSDClassificationHead
import os
import sys

# ============ OpenCV兼容的激活函数 ============

def hard_sigmoid_opencv(x, inplace=False):
    return F.relu6(x + 3, inplace=inplace) / 6

def hard_swish_opencv(x, inplace=False):
    return x * hard_sigmoid_opencv(x, inplace=inplace)

class OpenCVHardSigmoid(nn.Module):
    def __init__(self, inplace=False):
        super().__init__()
        self.inplace = inplace
    def forward(self, x):
        return hard_sigmoid_opencv(x, self.inplace)

class OpenCVHardSwish(nn.Module):
    def __init__(self, inplace=False):
        super().__init__()
        self.inplace = inplace
    def forward(self, x):
        return hard_swish_opencv(x, self.inplace)

def replace_hardsigmoid_hardswish(model):
    for name, module in model.named_children():
        if isinstance(module, nn.Hardsigmoid):
            setattr(model, name, OpenCVHardSigmoid(inplace=module.inplace))
            print(f"  替换 Hardsigmoid -> OpenCVHardSigmoid: {name}")
        elif isinstance(module, nn.Hardswish):
            setattr(model, name, OpenCVHardSwish(inplace=module.inplace))
            print(f"  替换 Hardswish -> OpenCVHardSwish: {name}")
        else:
            replace_hardsigmoid_hardswish(module)

# ============ SSD OpenCV兼容包装器 ============

class OpenCVCompatibleSSD(nn.Module):
    def __init__(self, original_model):
        super().__init__()
        self.backbone = original_model.backbone
        self.head = original_model.head
        self.anchor_generator = original_model.anchor_generator

    def forward(self, images):
        features = self.backbone(images)
        if isinstance(features, torch.Tensor):
            features = [features]
        elif isinstance(features, dict):
            features = list(features.values())

        head_outputs = self.head(features)
        bbox_regression = head_outputs['bbox_regression']
        cls_logits = head_outputs['cls_logits']
        cls_probs = torch.softmax(cls_logits, dim=-1)
        return bbox_regression, cls_probs

def export_for_opencv():
    print("=" * 60)
    print("OpenCV兼容的SSD ONNX导出（修复版）")
    print("=" * 60)

    training_dir = "/home/phj/Desktop/gimbal_ws/src/mobilenet_detector/training"
    model_path = os.path.join(training_dir, "models/best_cable_mobile.pth")
    output_path = os.path.join(training_dir, "../models/cable_mobile_opencv.onnx")

    if not os.path.exists(model_path):
        print(f"❌ 错误：找不到模型文件: {model_path}")
        return False

    print(f"✓ 找到模型文件: {model_path}")

    print("\n[1/5] 创建模型（与训练时结构一致）...")

    # 关键：创建与训练时完全相同的模型结构
    # 1. 先加载COCO预训练模型（获取正确的backbone）
    try:
        model = ssdlite320_mobilenet_v3_large(weights='DEFAULT')
        print("  ✓ 加载COCO预训练模型获取backbone结构")
    except:
        model = ssdlite320_mobilenet_v3_large(num_classes=91)
        print("  ⚠ 使用默认模型结构")

    # 2. 获取anchor数量
    num_anchors = model.anchor_generator.num_anchors_per_location()[0]

    # 3. 替换分类头为3类（与训练时一致）
    # SSD-Lite320的特征层通道数
    in_channels_list = [672, 480, 512, 256, 256, 128]
    num_anchors_list = [num_anchors] * 6

    model.head.classification_head = SSDClassificationHead(
        in_channels=in_channels_list,
        num_anchors=num_anchors_list,
        num_classes=3  # background + cable + mobile
    )

    print(f"  ✓ 创建3类分类头（background + cable + mobile）")
    print(f"  ✓ Anchor数量: {num_anchors}")

    print("[2/5] 加载训练权重...")
    try:
        state_dict = torch.load(model_path, map_location='cpu')

        # 检查权重是否匹配
        model_state = model.state_dict()
        matched = 0
        unmatched = []

        for key in state_dict:
            if key in model_state and model_state[key].shape == state_dict[key].shape:
                matched += 1
            else:
                unmatched.append(key)

        print(f"  ✓ 权重匹配: {matched}/{len(state_dict)} 个参数")
        if unmatched:
            print(f"  ⚠ 不匹配的参数: {len(unmatched)} 个")
            for key in unmatched[:5]:  # 只显示前5个
                print(f"    - {key}")

        # 使用strict=False加载，忽略不匹配的参数
        model.load_state_dict(state_dict, strict=False)
        print("  ✓ 权重加载成功（忽略不匹配参数）")

    except Exception as e:
        print(f"  ✗ 加载失败: {e}")
        import traceback
        traceback.print_exc()
        return False

    model.eval()

    print("[3/5] 替换HardSigmoid/HardSwish...")
    replace_hardsigmoid_hardswish(model)

    print("[4/5] 包装为OpenCV兼容版本...")
    cv_model = OpenCVCompatibleSSD(model)
    cv_model.eval()

    dummy_input = torch.randn(1, 3, 320, 320)
    with torch.no_grad():
        bbox_out, cls_out = cv_model(dummy_input)
        print(f"  ✓ 输出形状: bbox={bbox_out.shape}, cls={cls_out.shape}")

    print("[5/5] 导出ONNX...")
    try:
        torch.onnx.export(
            cv_model,
            dummy_input,
            output_path,
            export_params=True,
            opset_version=10,
            do_constant_folding=True,
            input_names=['input'],
            output_names=['bbox_regression', 'class_probs'],
            dynamic_axes={
                'input': {0: 'batch_size'},
                'bbox_regression': {0: 'batch_size'},
                'class_probs': {0: 'batch_size'}
            },
            dynamo=False,
        )

        if os.path.exists(output_path):
            size_mb = os.path.getsize(output_path) / 1024 / 1024
            print(f"\n{'='*60}")
            print(f"✅ OpenCV兼容模型导出成功！")
            print(f"{'='*60}")
            print(f"文件路径: {output_path}")
            print(f"文件大小: {size_mb:.2f} MB")
            print(f"\n注意: 此模型不包含NMS和Anchor解码")
            print(f"      需要在ROS2节点中手动实现后处理")
            print(f"{'='*60}")
            return True

    except Exception as e:
        print(f"\n❌ 导出失败: {e}")
        import traceback
        traceback.print_exc()
        return False

def verify_onnx():
    output_path = "/home/phj/Desktop/gimbal_ws/src/mobilenet_detector/models/cable_mobile_opencv.onnx"
    print("\n验证ONNX文件...")
    try:
        import onnx
        model = onnx.load(output_path)
        onnx.checker.check_model(model)
        print("✓ ONNX文件格式正确")
        return True
    except ImportError:
        print("⚠ 未安装onnx包，跳过验证")
        return True
    except Exception as e:
        print(f"✗ ONNX验证失败: {e}")
        return False

if __name__ == '__main__':
    success = export_for_opencv()
    if success:
        verify_onnx()
    sys.exit(0 if success else 1)