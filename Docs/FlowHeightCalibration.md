# 光流高度标定（手动推车 30cm）

## 初始位置（2026-12-31 晚）

- 状态：`control IDLE`、`EKF off`、四轮 disable、未再发运动命令；
- EKF 快照：pose `x=81, y=281, yaw=73.6°`；odom `x=124, y=405, yaw=73.0°`；
- flow 基线：`frames=25246`、`invalid=550`、`q=245`、`timespan=20000us`；
- CAN1/CAN2：TEC=0、REC=0、LEC=0、BOFF=0。

**这是手动推 30cm 的起点；flow 原始数据从 `frames > 25246` 开始累加。**

## 方法

1. 我发 `flow test 10000`（10 秒逐帧打印 `flow_x/flow_y/wx/wy/q/valid/t`）；
2. 用户在这 10 秒内手动匀速推车**前进约 300mm**（尽量直线、不转 yaw、不急停）；
3. 只累加 `valid=1` 帧的原始 `flow_x/flow_y`；
4. 手册公式：`位移(mm) = raw/10000 × height(mm)`，因此
   - 纯前向：`height_mm = 300 × 10000 / sum_raw_y`
   - 含横移/角度：`height_mm = 300 × 10000 / sqrt(sum_x² + sum_y²)`，
     `夹角 = atan2(sum_x, sum_y)`
5. 对照用户实测高度 **6.164cm**，得到真实高度与安装轴夹角。

## 结果

（待手动推车后填写）
