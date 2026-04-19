import torch
import torchvision
from torchvision.models.detection import ssdlite320_mobilenet_v3_large
from torch.utils.data import DataLoader, Dataset
import torchvision.transforms as T
import cv2
import os
import numpy as np
from tqdm import tqdm
import random
import warnings
warnings.filterwarnings('ignore')

class CableMobileDataset(Dataset):
    def __init__(self, img_dir, label_dir, transforms=None):
        self.img_dir = img_dir
        self.label_dir = label_dir
        self.transforms = transforms

        # 获取所有图片
        all_imgs = [f for f in os.listdir(img_dir) 
                    if f.lower().endswith(('.jpg', '.jpeg', '.png', '.bmp'))]

        # 过滤：只保留有对应标签文件的图片
        self.imgs = []
        for img_name in all_imgs:
            label_name = img_name.rsplit('.', 1)[0] + '.txt'
            label_path = os.path.join(label_dir, label_name)
            if os.path.exists(label_path):
                # 检查标签文件是否有效（非空且格式正确）
                try:
                    with open(label_path, 'r') as f:
                        lines = f.readlines()
                        valid_lines = 0
                        for line in lines:
                            parts = line.strip().split()
                            if len(parts) == 5:
                                valid_lines += 1
                        if valid_lines > 0:
                            self.imgs.append(img_name)
                except:
                    pass

        print(f"✓ 有效数据: {len(self.imgs)}/{len(all_imgs)} 张图片")

    def __len__(self):
        return len(self.imgs)

    def __getitem__(self, idx):
        img_name = self.imgs[idx]
        img_path = os.path.join(self.img_dir, img_name)
        label_path = os.path.join(self.label_dir, img_name.rsplit('.', 1)[0] + '.txt')

        # 读取图片
        img = cv2.imread(img_path)
        if img is None:
            print(f"⚠ 警告: 无法读取图片 {img_path}")
            img = np.zeros((320, 320, 3), dtype=np.uint8)

        img = cv2.cvtColor(img, cv2.COLOR_BGR2RGB)
        height, width = img.shape[:2]

        boxes = []
        labels = []

        # 读取标签
        try:
            with open(label_path, 'r') as f:
                lines = f.readlines()
                for line in lines:
                    parts = line.strip().split()
                    if len(parts) != 5:
                        continue

                    try:
                        class_id = int(parts[0]) + 1  # +1 for background
                        x_center = float(parts[1]) * width
                        y_center = float(parts[2]) * height
                        w = float(parts[3]) * width
                        h = float(parts[4]) * height

                        xmin = max(0, x_center - w/2)
                        ymin = max(0, y_center - h/2)
                        xmax = min(width, x_center + w/2)
                        ymax = min(height, y_center + h/2)

                        if xmax > xmin and ymax > ymin and w > 0 and h > 0:
                            boxes.append([xmin, ymin, xmax, ymax])
                            labels.append(class_id)
                    except ValueError:
                        continue
        except Exception as e:
            print(f"⚠ 警告: 读取标签失败 {label_path}: {e}")

        # 应用变换
        if self.transforms:
            img = self.transforms(img)
        else:
            img = T.ToTensor()(img)

        # 确保至少有一个目标，否则返回空tensor
        if len(boxes) == 0:
            boxes = torch.zeros((0, 4), dtype=torch.float32)
            labels = torch.zeros((0,), dtype=torch.int64)
        else:
            boxes = torch.as_tensor(boxes, dtype=torch.float32)
            labels = torch.as_tensor(labels, dtype=torch.int64)

        # 计算area（处理空boxes的情况）
        if len(boxes) > 0:
            area = (boxes[:, 3] - boxes[:, 1]) * (boxes[:, 2] - boxes[:, 0])
        else:
            area = torch.zeros((0,), dtype=torch.float32)

        target = {
            "boxes": boxes,
            "labels": labels,
            "image_id": torch.tensor([idx]),
            "area": area,
            "iscrowd": torch.zeros((len(boxes),), dtype=torch.int64)
        }

        return img, target

def collate_fn(batch):
    return tuple(zip(*batch))

def get_transform(train):
    transforms = [T.ToTensor()]
    if train:
        transforms.append(T.RandomHorizontalFlip(0.5))
        transforms.append(T.ColorJitter(brightness=0.2, contrast=0.2, saturation=0.2))
    transforms.append(T.Normalize(mean=[0.485, 0.456, 0.406], std=[0.229, 0.224, 0.225]))
    return T.Compose(transforms)

def train():
    # 设置随机种子
    torch.manual_seed(42)
    random.seed(42)
    np.random.seed(42)

    device = torch.device('cuda' if torch.cuda.is_available() else 'cpu')
    print(f"使用设备: {device}")

    data_dir = "/home/phj/Desktop/gimbal_ws/src/mobilenet_detector/training/data"

    # 数据集
    train_dataset = CableMobileDataset(
        os.path.join(data_dir, 'images/train'),
        os.path.join(data_dir, 'labels/train'),
        get_transform(train=True)
    )

    if len(train_dataset) == 0:
        print("❌ 错误：没有找到有效的训练数据！")
        print("请检查:")
        print("  1. 图片文件是否在 images/train/ 目录")
        print("  2. 标签文件是否在 labels/train/ 目录")
        print("  3. 标签文件名是否与图片名对应（如 image.jpg -> image.txt）")
        return

    # DataLoader
    batch_size = 2
    train_loader = DataLoader(
        train_dataset, 
        batch_size=batch_size,
        shuffle=True, 
        collate_fn=collate_fn, 
        num_workers=0,
        drop_last=True
    )

    # 加载预训练模型
    print("✓ 加载预训练模型...")
    try:
        # 加载COCO预训练模型（80类）
        model = ssdlite320_mobilenet_v3_large(weights='DEFAULT')
        print("✓ 成功加载COCO预训练权重")
    except Exception as e:
        print(f"⚠ 无法加载预训练权重: {e}")
        print("⚠ 使用随机初始化")
        model = ssdlite320_mobilenet_v3_large(num_classes=91)  # COCO有91类（含背景）

    # 修改分类头为3类（background + cable + mobile）
    # 获取原始分类头的配置
    num_anchors = model.anchor_generator.num_anchors_per_location()[0]

    # 创建新的分类头
    model.head.classification_head = torchvision.models.detection.ssd.SSDClassificationHead(
        in_channels=[672, 480, 512, 256, 256, 128],  # SSD-Lite320的特征层通道数
        num_anchors=[num_anchors] * 6,
        num_classes=3  # background + cable + mobile
    )

    model.to(device)

    # 优化器
    params = [p for p in model.parameters() if p.requires_grad]
    optimizer = torch.optim.AdamW(params, lr=0.0001, weight_decay=0.0005)
    lr_scheduler = torch.optim.lr_scheduler.StepLR(optimizer, step_size=10, gamma=0.5)

    # 训练
    num_epochs = 50
    best_loss = float('inf')
    patience = 10
    patience_counter = 0

    model_save_path = os.path.join(data_dir, '../models')
    os.makedirs(model_save_path, exist_ok=True)

    print(f"✓ 开始训练: {num_epochs} epochs, batch_size={batch_size}")
    print(f"✓ 数据加载器: {len(train_loader)} batches/epoch")
    print("="*50)

    for epoch in range(num_epochs):
        model.train()
        epoch_loss = 0
        batch_count = 0
        error_count = 0

        pbar = tqdm(train_loader, desc=f"Epoch {epoch+1}/{num_epochs}")
        for images, targets in pbar:
            if len(images) < 2:
                continue

            images = [img.to(device) for img in images]
            targets = [{k: v.to(device) for k, v in t.items()} for t in targets]

            # 过滤空目标
            valid_targets = [t for t in targets if len(t['boxes']) > 0]
            if len(valid_targets) == 0:
                continue

            try:
                loss_dict = model(images, valid_targets)
                losses = sum(loss for loss in loss_dict.values())

                if torch.isnan(losses) or torch.isinf(losses):
                    continue

                optimizer.zero_grad()
                losses.backward()
                torch.nn.utils.clip_grad_norm_(model.parameters(), max_norm=1.0)
                optimizer.step()

                epoch_loss += losses.item()
                batch_count += 1

                loss_str = {k: f"{v.item():.3f}" for k, v in loss_dict.items()}
                pbar.set_postfix(loss_str)

            except Exception as e:
                error_count += 1
                if error_count <= 3:  # 只显示前3个错误
                    print(f"\n⚠ 批次错误: {e}")
                continue

        lr_scheduler.step()
        current_lr = optimizer.param_groups[0]['lr']

        if batch_count > 0:
            avg_loss = epoch_loss / batch_count
            print(f"\nEpoch {epoch+1} - 损失: {avg_loss:.4f}, LR: {current_lr:.6f}, 错误批次: {error_count}")

            if avg_loss < best_loss:
                best_loss = avg_loss
                patience_counter = 0
                torch.save(model.state_dict(), 
                          os.path.join(model_save_path, 'best_cable_mobile.pth'))
                print(f"  ✓ 保存最佳模型 (损失: {best_loss:.4f})")
            else:
                patience_counter += 1
                print(f"  → 损失未改善 ({patience_counter}/{patience})")

            if patience_counter >= patience:
                print(f"\n⚠ 早停: {patience}个epoch未改善")
                break

    print(f"\n{'='*50}")
    print(f"✓ 训练完成！最佳损失: {best_loss:.4f}")
    print(f"✓ 模型保存在: {model_save_path}/best_cable_mobile.pth")
    print(f"{'='*50}")

if __name__ == '__main__':
    train()