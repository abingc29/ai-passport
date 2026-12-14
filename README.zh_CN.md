<p align="right">
  <strong>简体中文</strong> · <a href="README.md">English</a>
</p>

# Daniel's Passport — 离线每日习惯手册

专为 **FoloToy AI Passport**（ESP32-C3、8 MB Flash、无 PSRAM、240×320 ST7789P3 圆角显示屏与三颗共用 ADC 实体按键）打造的完全离线每日习惯记录手册，面向香港哈罗国际学校（Harrow International School Hong Kong）9 岁男生 **Daniel** 定制设计（设备端界面为纯英文）。

## 设计与核心特性

- **哈罗学院手册视觉风格**：深海军蓝底色（`#0A1F44`）、古典金色（`#D4AF37`）与细金线分隔边框、温暖羊皮纸米白字体（`#F4EFE1`）、与 `r=30` 硬件圆角遮罩同心对齐的 `r=24` 细金护照内框，以及克制端庄的几何线条盾徽轮廓。
- **四项每日习惯**：
  1. `Homework checked`
  2. `Reading 30 min`
  3. `Piano practice`
  4. `Chinese 10 chars`
- **365 句每日格言**：按一年中的第几天（`1..365`）每日选出一句不重复短格言；在 **Today** 页底部以精致小号金字展示，四项全部完成后自动进入 **Completion** 页，以金色双环圆章配大号金字与 `"All done today."` 呈现。
- **每周进度总览**：**Today** 页底部配有 7 日进度方格，选中后短按确认即可进入 **Week** 页（7 天 × 4 枚小金点），并支持翻阅最近 90 天的历史记录。
- **家长管理页（Today 页长按确认键约 0.5 秒）**：支持设置年/月/日日期、使用三键字符轮修改任意习惯名称，以及按单日单项或整日清除误操作记录。
- **防断电双槽 NVS 持久化**：仅在状态真正发生变化时触发写入，通过 IEEE CRC-32 校验交替写入 `"slot_a"` / `"slot_b"`，持久化保存 90 天历史记录（满足并超过 60 天要求）。
- **开机日期确认与分级自动休眠**：冷启动或隔夜唤醒时优先展示上次保存日期并支持 `UP`/`DOWN` 快速调整；无操作 25 秒自动调暗背光、60 秒熄屏待机（任意键瞬时点亮）、3 分钟完成外设安全关断并进入硬件深度睡眠（任意按键通过 GPIO0 低电平唤醒）。

## 三键交互说明

| 按键与手势 | 功能行为 |
| --- | --- |
| `UP` / `DOWN` | 移动焦点、开机日期页加减天数、翻阅历史周记录或循环选择字符 |
| `Confirm`（`OK`）短按 | 进入习惯确认页（`Done` / `Skip today` / `Back`）、从 7 日进度条进入 `Week` 页或执行当前选项 |
| `Confirm`（`OK`）长按（约 0.5 秒） | 返回上一页、在 **Today** 页打开家长管理页，或在开机日期页打开完整年/月/日编辑器 |
| 任意按键（休眠态） | 从熄屏待机或硬件深度睡眠唤醒设备 |

## 验证与烧录

激活 **ESP-IDF v5.5.3** 环境后（详见 [环境配置](docs/development/engineering/environment-setup.zh_CN.md) 与 [构建与测试](docs/development/engineering/build-and-test.zh_CN.md)）：

```bash
./tools/validate.sh --static    # 仓库检查、字形覆盖检查及主机 C/Python 单元测试
./tools/validate.sh --firmware  # 隔离环境 ESP-IDF v5.5.3 编译与 0x0 合并镜像校验
./tools/validate.sh             # 完整验证门禁
```

从偏移 `0x0` 烧录已校验的合并固件镜像（关于合并烧录对 NVS 数据的影响，详见 [固件布局规范](docs/development/engineering/firmware-layout.zh_CN.md)）：

```bash
python -m esptool --chip esp32c3 -p <PORT> -b 460800 \
    write-flash 0x0 build/FoloToy-AI-Passport-full.bin
```

AI 代理开发规范请从 [`AGENTS.zh_CN.md`](AGENTS.zh_CN.md) 开始阅读。
