# Water Gate（过水门）

一个面向 Windows / X-Plane 12 的过水门插件：在机场地面摆放两辆游戏内置消防车，让两股消防水柱在空中相接，形成飞机通过的水门。

当前版本为 **v1.1.0**。在 v1.0.0 的顶部规划、原生粒子水柱、风阻瞄准、艺术雾虹与双语设置基础上，新增四种可切换的成对消防车型，并让三种 Striker 的主车顶水炮跟随喷射方向转动。Windows 运行包和 SHA-256 校验值见 [GitHub Releases](https://github.com/ToothlessOS/water-gate-plugin/releases/latest)，详细工程状态见 [HANDOFF.md](HANDOFF.md)。

## 实机展示

![黄绿色与红色两辆 Striker 8×8 消防车相对喷水形成水门，Cessna 172 位于跑道上](media/water-gate-striker-pair.webp)

*多种消防车型：图为左右成对的 Striker 8×8，主车顶水炮随水柱的瞄准方向自动转动。*

Water Gate 从 v1.1.0 起支持 **四种 X-Plane 12 内置消防车型**：小型消防车（默认）、Striker 4×4、Striker 6×6 和 Striker 8×8。设置中可随时切换，左右两车成对更换并保持左车黄绿色 1 号、右车红色 2 号；三种 Striker 的主车顶水炮会自动对准水柱的初始喷射方向。

![两辆消防车与 Cessna 172——水门全貌与飞机进近视角](media/water-gate-cessna-172-approach.webp)

*水门全貌。*

![Cessna 172 通过水门——水雾中的艺术雾虹](media/water-gate-cessna-172-rainbow.webp)

*水雾中的艺术雾虹。*

## 开发

本插件由 **DeepSeek 4.1 Flash 1214** 与 **DSH（DeepSeek Harness）** 开发。

## 功能

- **水门规划**：顶部俯视规划视角；实时预览两辆内置消防车，支持鼠标、键盘和屏幕按钮调整位置、朝向、跨度与缩放。
- **原生粒子水效**：每辆车一个 X-Plane PSS 发射器，其中水柱、破碎水珠和水雾三层从同一喷口同轨发射，过顶前后连续交叉显影；不是旧式 OpenGL 点绘制。
- **风与独立微调**：根据实时风场和阻力弹道计算喷口瞄准；左右车可分别调整速度、仰角、水柱密度、水雾密度。
- **四种消防车型**：设置中可选择小型消防车（默认）、Striker 4×4、Striker 6×6 或 Striker 8×8；每次左右成对更换。四款均使用 X-Plane 12 自带的标准炮塔模型，左车为黄绿色 1 号、右车为红色 2 号，喷口位置按车型分别标定。已有水门在保存设置后就地切换车型，保留位置、朝向、跨度、喷雾状态与左右微调。
- **Striker 水炮随动**：三种 Striker 的主车顶水炮按最终瞄准方向做水平旋转和俯仰，炮口轴线与水柱刚离口的初速度方向一致。喷水粒子仍从实际的炮口中心发射；炮口随转动移动时，风阻瞄准会重新计算并保持水柱到达目标弧顶。角度变化以约 0.18 秒的时间常数平滑跟随；暂停时保持姿态，恢复喷水或切换车型时立即对齐。小型消防车保持原有近似喷口，不增加炮塔动画。
- **局部雾虹**：小型 ADD 弧段贴图，白天的亮度与画面方位无关；由实际水雾流量控制显隐，并跟随两侧水雾冠在风中的平均位置。
- **双语与设置保存**：设置窗口支持 Auto / 简体中文 / English；车型、自动停喷时间、视角速度、雾虹强度及全部车辆微调会保存到 X-Plane 偏好目录。以机头朝向为参照，左车为 1 号、右车为 2 号，设置页的圆点与实车一致。

## 环境要求

- Windows x64。
- X-Plane 12.4.4 或更新版本（开发/测试版本：12.4.4-r2）。
- 从源码构建：Visual Studio 2022（MSVC、C++17）、CMake 3.21+。
- 重新生成粒子贴图/定义（可选）：Python 3、NumPy、Pillow。

X-Plane SDK 4.4.0-r2 已放在 [third_party/xpsdk/SDK](third_party/xpsdk/SDK/)，其来源和校验值见 [third_party/README.md](third_party/README.md)。

## 构建与测试

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DBUILD_TESTING=ON
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

构建产物在 `build\stage\WaterGate\`：

```text
WaterGate/
  win_x64/WaterGate.xpl
  resources/particles/...
```

`win_x64` 中可能同时生成 `.lib`、`.exp` 等链接中间文件，**不要复制到发布包**。仅 `WaterGate.xpl` 和 `resources\particles\` 下的运行时资源属于插件。

## 安装与卸载

### 从 Release 安装（推荐）

1. 从 [GitHub Releases](https://github.com/ToothlessOS/water-gate-plugin/releases/latest) 下载 `WaterGate-v1.1.0-win64.zip`。
2. 完全退出 X-Plane。
3. 将压缩包中的 `WaterGate` 文件夹解压到 `<X-Plane 12>\Resources\plugins\`，确认存在 `<X-Plane 12>\Resources\plugins\WaterGate\win_x64\WaterGate.xpl`。
4. 启动 X-Plane，在 **Plugins → Water Gate / 过水门** 中使用。

### 从源码构建产物安装

1. 完全退出 X-Plane。
2. 将 `build\stage\WaterGate` 整个目录复制到 `<X-Plane 12>\Resources\plugins\WaterGate`。
3. 启动 X-Plane，在 **Plugins → Water Gate / 过水门** 中使用。

卸载时退出游戏并删除该插件目录即可。运行期设置保存在 `<X-Plane 12>\Output\preferences\WaterGate.cfg`，如无需保留可一并删除。

## 使用

### 菜单

- **放置水门… / Place Water Gate…**：进入顶部规划视角。
- **移除水门 / Remove Water Gate**：清除消防车、水柱和雾虹。
- **暂停喷水 / 继续喷水**：停止或重新开始喷水。
- **设置… / Settings…**：调整全局设置和左右车微调。

已有水门时需先移除再重新放置。切换飞机、加载机场或地景会取消规划并移除当前水门，但保留设置。

### 顶部规划视角

- 移动鼠标：移动水门中心。
- 左键单击：确认放置；按住左键拖动：平移视角。
- 滚轮：旋转水门；`Shift` + 滚轮：调整跨度。
- `W/A/S/D` 或方向键：平移；`+` / `-`：缩放；`[` / `]`：旋转。
- `Enter`：确认；`Esc`：取消。

底栏也提供缩放、宽度、旋转、取消和确认按钮。确认后水门会固定在机场所处世界位置，不会随飞机移动。v0.5.3 起底栏外框完整包住最右侧主按钮，并会对各文字行按实际字体宽度自适配。

### 设置

- 全局：消防车型（小型消防车／Striker 4×4／Striker 6×6／Striker 8×8）、水门跨度、水柱弧高、水柱强度（轻/标准/浓密）、自动停喷时间、视角平移速度、视角缩放速度、雾虹强度。
- 左右车各自：水柱速度倍率、仰角偏移、水柱密度、水雾密度。`1.00× / 0°` 表示自动风阻瞄准。
- 雾虹强度范围 0–100%，**默认 100%**，0 为关闭；白天 100% 档的发光标定为 500。新安装、“恢复默认”及缺少该键的旧配置会使用 100%，已经显式保存的强度值不会被覆盖。

设置文件是 `key=value` 格式的 `version=3`，车型由 `truck_model=small|striker_4x4|striker_6x6|striker_8x8` 保存。兼容读取较早版本，缺少 `truck_model` 的旧配置使用小型消防车，其余已保存设置和左右微调不变。规划时临时改过跨度/弧高后，打开设置不会把当前水门重置回旧值。

## 实现概览

| 路径                                                                                  | 内容                                |
| ----------------------------------------------------------------------------------- | --------------------------------- |
| [src/plugin.cpp](src/plugin.cpp)                                                    | 插件入口、菜单、规划器、设置窗、实例生命周期、粒子控制与彩虹锚点  |
| [src/bow_math.cpp](src/bow_math.cpp)                                                | 雾虹亮度/雾量模型、水雾冠轨迹采样与合并              |
| [src/gate_math.cpp](src/gate_math.cpp)                                              | 水门布局、风阻弹道、俯视屏幕与地面坐标映射             |
| [src/truck_catalog.cpp](src/truck_catalog.cpp)                                      | 四种消防车型的资产映射、左右颜色、喷口锚点与朝向换算        |
| [src/truck_turret.cpp](src/truck_turret.cpp)                                        | Striker 炮塔分件规则、运行时动画 OBJ 改写、关节运动学与耦合瞄准求解 |
| [src/settings.cpp](src/settings.cpp) / [src/localization.cpp](src/localization.cpp) | 设置解析/保存/裁剪、双语文本                   |
| [src/ui_layout.cpp](src/ui_layout.cpp)                                              | 文本宽度自适配、通知框尺寸、规划底栏共享宽度与车辆颜色标识     |
| [resources/particles](resources/particles/)                                         | 原生 PSS 定义、程序生成的粒子和雾虹贴图、emitter 对象 |
| [tools/generate_particles.py](tools/generate_particles.py)                          | 生成全部粒子贴图、PSS 和 emitter OBJ        |
| [tests](tests/)                                                                     | C++ 核心数值、设置与本地化回归测试               |

雾虹目前是**预着色、面向镜头的艺术叠加层**，不是按水滴视角相关散射计算出的真实雨虹。其几何和亮度细节、以及必须保持的水柱/粒子约束记录在 [HANDOFF.md](HANDOFF.md)。

修改粒子曲线或资源后：

```powershell
python tools/generate_particles.py
```

生成器会重建并检查全部六份粒子资源；然后重新构建、运行测试并部署。部分物理常量同时存在于生成器和 C++（见 HANDOFF），必须同步修改。

## 已知限制与 TODO

1. **阴天尚未自动衰减**：当前雾虹主要按太阳高度控制昼夜，没有按云量或天空亮度自动减弱；阴天仍会显示，需要用户手动调低或关闭“雾虹强度”。
2. **真实散射版尚未实现**：现在是与视角无关的局部薄弧贴图，不模拟反日点、约 42° 散射角、太阳方位或真实水滴分布。这是后续独立的较大渲染方案，不是当前艺术雾虹的调参项。
3. **UI 继续调整**：v0.5.3 已修复提示文字/选框、通知对齐、左右车标识与规划底栏溢出；v1.1.0 新增四选一车型选择行后，当前设置窗逻辑尺寸为 760×1256，仍按屏幕自动缩放，后续继续改进界面布局/交互。
4. **尚未模拟粒子与机体的交互**：目前没有水粒子与飞机机体的碰撞或遮挡模拟，粒子效果会穿过机体模型进入座舱，产生穿模；以后再做粒子与机体的交互模拟。
5. 暂停、自动停喷和移除通过销毁并重建发射器实例实现，粒子会立即消失而不是渐隐。
6. 仅支持 Windows x64 / X-Plane 12；实机画面与天气条件由用户手动测试。
7. **Striker 水炮动画是刚体关节**：从内置静态模型在**本机生成**动画缓存，不包含真实液压机构或独立的炮管软管物理；模型版本不符或缓存生成失败时会自动退回静态消防车，水门仍可正常使用。小型消防车不在此次动画范围内。

## 第三方与素材说明

- **X-Plane SDK**：4.4.0-r2 的本地副本放在 `third_party/xpsdk/SDK`，使用受其中的 [SDK license](third_party/xpsdk/SDK/license.txt) 约束；发布包内附 [THIRD_PARTY_NOTICES.txt](THIRD_PARTY_NOTICES.txt)。
- **消防车模型**：运行期直接调用 X-Plane 自带的 `fire_truck_small_1.obj` / `fire_truck_small_2.obj` 与三套标准炮塔 Striker（`striker_4x4`、`striker_6x6`、`striker_8x8` 的 `_1` / `_2` 涂装），本仓库和发布包不包含这些游戏资产。Striker 的动画副本及所需贴图副本只在本机插件缓存中生成，原始 X-Plane 文件不被修改。
- **粒子美术**：水柱、水珠、水雾和雾虹贴图全部由 [生成器](tools/generate_particles.py) 程序生成，没有使用第三方美术资源。
- **交互参考**：顶部规划视角参考 BetterPushback 的使用体验，未复制其代码。

本项目自身的许可证尚未选定，未声明开源许可证；第三方组件和素材仍适用各自的许可证与使用条款。[GitHub 仓库](https://github.com/ToothlessOS/water-gate-plugin)与 [Releases](https://github.com/ToothlessOS/water-gate-plugin/releases) 提供源码和可执行文件的下载。
