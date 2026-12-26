# Water Gate — 交接笔记

> 更新：2026-12-26（Asia/Shanghai）。压缩上下文后先读本文件，再按需要查看 `README.md`、源码和 `git status`。
> 当前：**v1.1.0 正式版（多种消防车型 + Striker 水炮随动）**。CMake/插件版本保持用户指定的 1.1.0；Release 构建、CTest、全新目录构建均通过，已部署本机 X-Plane 并完成用户实机验收：四款车型切换、左黄绿右红、三款 Striker 主车顶水炮水平/俯仰随动与喷口对齐、风阻/微调跟随、贴图恢复全部正常。发布 v1.1.0 Git tag 与 Windows 运行包；原 v1.0.0 tag/Release 保留。

## 1. 当前状态与 TODO

用户目标：Windows / X-Plane 12 的“过水门”插件。用游戏内置消防车、原生粒子水柱、顶部规划视角、设置窗和完整中英双语。水柱、连续过渡、风天表现及第一版艺术雾虹均已实机确认。

已记录的用户 TODO：

1. **阴天仍会显示雾虹，目前靠用户手动调节。** 现只有昼夜门控（太阳高度），没有云量/天空亮度/天气导致的自动衰减；阴天需手动调低或关闭“雾虹强度”。尚未决定是否用天气 dataref、云量或别的方案。
2. **更真实的光学版本尚未实现。** 当前是预着色 ADD billboard 的“艺术雾虹”：与视角、太阳方位和真实水滴无关，只跟随估算的水雾冠位置。真实版需按反日点/约 42° 散射角、太阳方位等做视角相关渲染，是独立的大改，未开工。
3. **UI 调整进行中。** v0.5.3 修复：设置页提示开关文字与选框重叠；设置页左右车圆点颜色（绿=左车 1 号、红=右车 2 号）；顶部消息框文字对齐；放置界面的底栏溢出（原 900 逻辑宽装不下实际 906 宽的内容）。v1.1.0 新增四选一消防车型后，设置窗逻辑尺寸为 760×1256，仍含原 14 个滑块，后续 UI 布局/交互仍可继续调整。v0.5.4 按用户要求将新安装/“恢复默认”/旧配置缺键时的雾虹强度默认值设为 100%。
4. **尚未模拟水粒子与机体的交互（以后再做）。** 目前没有粒子与飞机机体的碰撞、附着或遮挡模拟，粒子会穿过机体模型进入座舱，出现穿模。这是后续独立的粒子交互工作，不属于当前艺术雾虹的调参项。
5. 正式交付状态：public GitHub 仓库、`v1.0.0` tag/Release 已完成；**v1.1.0 已完成实机验收并发布 Git tag 与 Windows 运行包**。**项目自身许可证仍未选定**（用户选择暂不添加，README/Release 不应暗示已声明开源许可证）；`.cache` 中回滚备份/截图/临时 GitHub CLI 仅本地 gitignored，可后续清理。后续新功能需另立任务并重新验收。

协作：中文沟通；代码/注释/日志用英文。**用户负责启动 X-Plane 实机测试，agent 不自行启动游戏。**

## 2. 环境、路径、版本

- 仓库：`D:\Projects\water-gate-plugin`，分支 `main`；公开远程 [ToothlessOS/water-gate-plugin](https://github.com/ToothlessOS/water-gate-plugin)。`v1.0.0` 与 `v1.1.0` tag/Release 均已发布；v1.1.0 发布页 <https://github.com/ToothlessOS/water-gate-plugin/releases/tag/v1.1.0>。
- README 实机展示：`media/water-gate-cessna-172-approach.webp`（303544 bytes）、`media/water-gate-cessna-172-rainbow.webp`（181872 bytes）与 v1.1.0 新增 `media/water-gate-striker-pair.webp`（433734 bytes，SHA-256 `E11605FB2D13D9801F0877267F0E107A089774FD0977E2748137367F1B1B91E2`），均为原始用户截图的 2560×1440 静态单帧 WebP 图片，使用普通 Markdown 图片语法嵌入。新图展示两辆黄绿色/红色 Striker 8×8 对喷，README 同时说明四种可选消防车型与炮塔随动。发布 zip 的 `WaterGate/media/` 也带齐三张图，使包内 README 的图片链接可用。
- X-Plane：`D:\SteamLibrary\steamapps\common\X-Plane 12`，12.4.4-r2。
- 部署：`<X-Plane 12>\Resources\plugins\WaterGate\{win_x64\WaterGate.xpl, resources\particles\...}`。
- 配置：`<X-Plane 12>\Output\preferences\WaterGate.cfg`；日志：`<X-Plane 12>\Log.txt`（`[WaterGate]` 前缀）。
- 构建环境：VS 2022 MSVC x64、C++17、CMake 3.21+；SDK 4.4.0-r2 已解压在 `third_party/xpsdk/SDK`（来源见 `third_party/README.md`）。
- 调参/重生成粒子：`python tools/generate_particles.py`，需要 NumPy、Pillow。
- 最近的验证备份（均 gitignored，最终清理）：`.cache/rollback_v030/`、`rollback_v040/`、`rollback_v050/`、`rollback_v051/`、`rollback_v052/`（v0.5.2）、`rollback_v053/`（v0.5.3）、`rollback_v054/`（v0.5.4 xpl=`8C7E6E50…5A3CC7`）、`.cache/rollback_v110_predeploy/WaterGate.xpl`（v1.0.0 xpl=`C56BDA90…FB7E9650`）、`.cache/rollback_v110_selector/WaterGate.xpl`（车型选择候选、无炮塔动画，xpl=`94EEAC8C…D8148578`）、`.cache/rollback_v110_anim_broken_textures/WaterGate.xpl`（动画首版，炮口/动画已获实机认可但缓存贴图路径有空格，xpl=`6806273A…DD2107`）。`.cache/tools/gh/` 与 `.cache/gh_config/` 是发布时便携 GitHub CLI 与登录配置，同样 ignored，绝不进仓库/发布包。

当前已部署 **v1.1.0 正式版**产物（与 `build\stage\WaterGate` 全部 7 个运行文件哈希一致；xpl 194560 bytes）：

| 文件 | SHA-256 |
| --- | --- |
| `win_x64/WaterGate.xpl` | `A4BD5254DE10F91BA3F4899A8CAC4A22F72142FF49D04C722AA44D1740DA25BE` |
| `resources/particles/water_gate_rainbow.pss` | `A1803FC29C6E429B80430BF103285367584D43113BC67E2054270913CD0A8773` |
| `resources/particles/water_gate.pss` | `02472C82C3F069BC6EBD884E889B53D7A5591AB6DF1F307605EEF9ADDBFBCFBA` |

v1.1.0 发布包（gitignored `.cache/releases/v1.1.0/`）：

| 文件 | 大小 | SHA-256 |
| --- | --- | --- |
| `WaterGate-v1.1.0-win64.zip` | 1420956 bytes | `024c26be3233960c16ab9307c0f7923a3f36f8de66684155f938b4176151ec98` |
| 包内 `win_x64/WaterGate.xpl` | 194560 bytes | `a4bd5254de10f91ba3f4899a8cac4a22f72142ff49d04c722aa44d1740da25be` |

## 3. 构建、测试、部署

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DBUILD_TESTING=ON
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

- 最近一次（v1.1.0 正式版）：Release 构建成功，CTest `watergate_core_tests` 通过；xpl 194560 bytes、SHA-256 `A4BD5254DE10F91BA3F4899A8CAC4A22F72142FF49D04C722AA44D1740DA25BE`。`test_truck_turret` 新增断言：生成记录必须为无空格的 `TEXTURE\ttextures/striker_a_ALB.dds` 与 `TEXTURE_NORMAL\ttextures/striker_NML.png`，缓存文件存在且内容正确；动画 OBJ 文本改写、真实4×4源模型索引、静止/转动姿态、0风全范围、12组风求解和原有测试仍全部通过。粒子6份资源未变。部署前确认 X-Plane 未运行、备份上一候选，部署后核对 stage/deploy xpl及6资源哈希一致。**用户已实机确认三款 Striker 动画、风阻/左右微调跟随以及贴图恢复均正常**；实机日志确认缓存 `textures/` 均生成、无 `E/SCN` 贴图错误。
- 额外在 `.cache/build_verify_v110` 做了全新配置/Release 构建并运行全部 CTest，全部通过；全新构建 xpl 同为 194560 bytes（MSVC 非确定性时间戳/调试路径使哈希 `477E4D73…B7F91F4B` 与已部署的增量构建不同，属预期，功能源码相同）。
- 输出在 `build\stage\WaterGate`；`win_x64` 中的 `.lib/.exp` 不是运行文件，发布时排除。
- 改生成器或资源后必须重跑生成器。CMake POST_BUILD 用 `copy_directory`，**不会删除 staging 中先前遗留的文件**，改资源集合时手动核对清理。
- 部署目录在工作区外：写前确认 `Get-Process X-Plane` 不存在；覆盖用提权复制并核对哈希。**不要在 X-Plane 运行时覆盖 `.xpl`。**

## 4. 代码地图与必须保持的行为

| 文件 | 职责/易踩点 |
| --- | --- |
| `src/plugin.cpp` | 入口、Plugins 菜单、规划器、设置窗、实例生命周期、风阻瞄准、彩虹调用。PanelGraphics 自绘坐标是 **desktop 全局坐标**（local + window origin），窗口在 FlightOverlay/FloatingWindows/GrowlNotifications 层。 |
| `src/bow_math.{h,cpp}` | 雾虹亮度/雾量模型、水雾冠轨迹积分/合并。用于 `test_bow_math.cpp`，保持纯函数。 |
| `src/gate_math.{h,cpp}` | 布局、`drag_apex_aim`/`drag_apex_state`、俯视映射；Vec3 有算术运算符。 |
| `src/truck_catalog.{h,cpp}` | 四种 `TruckModel` 的配置键、左右 OBJ 资产名、喷口锚点/车长，以及按朝向把喷口位移换算成 X-Plane 本地 x/z。纯数据/纯函数，不依赖 XPlane SDK。 |
| `src/truck_turret.{h,cpp}` | v1.1.0 Striker 炮塔：按 X-Plane 12.4.4-r2 内置 OBJ 的索引范围，把主车顶水炮除固定插座外的三角形包进 yaw/pitch 动画；把纹理路径改到本机缓存；`evaluate_turret_pose` 计算实际炮口与轴向；`solve_turret_aim` 求“炮口位置↔风阻瞄准”的耦合不动点。纯函数/文本变换，单元测试不依赖 X-Plane。 |
| `src/settings.{h,cpp}` | Settings、范围裁剪、解析/序列化、`settings_for_editor`。 |
| `src/localization.{h,cpp}` | X-macro 双语表；中文 `UiText::Chinese` 简中/英文需同时填、占位符顺序一致。 |
| `src/ui_layout.{h,cpp}` | 纯布局辅助：文字实测宽度超限时等比缩字号、消息框尺寸、底栏共享宽度表（外框 920）、绿/红车标记语义；`test_ui_layout.cpp` 覆盖。 |
| `resources/particles/` | 6 份生成资源：水粒子图集/PSS/OBJ，彩虹 PNG/PSS/OBJ。 |
| `tools/generate_particles.py` | 生成全部粒子美术/PSS/OBJ，含格式/非空断言。**是曲线数值的源文件。** |
| `tests/` | 一个可执行文件，含 `test_gate_math`、`test_bow_math`、`test_localization_settings`、`test_ui_layout`、`test_truck_catalog`、`test_truck_turret`。炮塔测试覆盖静态锚点、动画 OBJ 文本改写、纹理重定向、运动学、0–18 m/s 风况、跨度/弧高/用户左右微调的全范围固定点求解；若本机存在实际内建 OBJ，还验证真实索引布局。 |

### 4.1 菜单、规划器、设置

- 菜单：放置水门…、移除水门、暂停/继续喷水、设置…。有活动门时须先移除才能再放；规划中 Settings 可打开并取消规划；切飞机/机场/地景会移除水门但保留设置。
- 规划：鼠标移动预览，左键确认，拖过 5px 平移；滚轮旋转 ±3°，Shift+滚轮跨度 ±2 m；WASD/方向键平移，`+/-` 缩放，`[`/`]` 旋转，Enter/Esc。底部 8 个按钮提供缩放/宽度/旋转/取消/确认。UI 面板区域阻挡放置，防止隔着 UI 误点。
- 水门确认后用 `XPLMLocalToWorld` 存 lat/lon/alt，实例 auto-shift；飞机移动不会带走水门。四款车型的原始资产均在 X-Plane `Resources\default scenery\airport scenery\Common_Elements\fire_department` 下，只读不修改；每款按“左车 `_1` 黄绿色、右车 `_2` 红色”成对加载；默认小型，三种 Striker 都用不带 `_hret` 的标准炮塔文件。小型直接加载原 OBJ；三种 Striker 在 `g_plugin_root/cache/turret_rig/*_watergate_rig.obj` 生成本机动画缓存，并把所需原始贴图复制到 `g_plugin_root/cache/turret_rig/textures/` 后再加载，既不在仓库也不进发布包。
- 喷水中 flight loop 约 20 Hz：风向量变化 >0.12 m/s 重算；自动停喷用 wall-clock `XPLMGetElapsedTime`（非暂停模拟时间），0=关。
- **暂停、自动停喷、移除均销毁发射器实例**（立即消失，无渐隐）；恢复时重建并重新瞄准。设置变更调用 `update_gate_instances`。
- 设置默认：span 50 m (24–90)、arc 24 m (12–40)、strength intensity=1/标准（0轻,1标准,2浓）、auto-stop 0 s (0–300)、pan/zoom speed 1、**rainbow_strength 1.0 / 100%（自 v0.5.4，0–1）**、hints on、language Auto。每车：speed_scale 1 (.5–1.5)、elevation_offset 0° (−15..+15)、stream_scale 1 (0–2)、mist_scale 1 (0–2)。默认常量在 `settings.h` 的成员默认值与 `kDefaultRainbowStrength`，以及 `bow_math.h` 的 `BowVisualInput::strength` 必须一致；`default_settings()` 不修改已有配置文件，保存过 `.25` 的配置仍尊重其已选值。
- 设置窗逻辑 760×1256，按屏幕 `min((sw−60)/760,(sh−100)/1256)` 等比，clamp .55–1.0；新增“消防车型”四选一按钮行（小型/Striker 4×4/6×6/8×8），下方左右两列各 4 个滑块及后续控件整体下移 86 逻辑像素。**以机头朝向为参照：左车始终是内置 `_1` 黄绿色/1 号，右车始终是 `_2` 红色/2 号**；初始 `gate_yaw=aircraft_heading+90°`，左端点=飞机左侧、右端点=飞机右侧，`trucks[0]`/左列控制左车，`trucks[1]`/右列控制右车；旋转是刚性转动。v0.5.3 起设置页圆点为绿左/红右，与实车及列含义一致。标题版本显示 v1.1.0。
- v0.5.3 的 UI 锚点：`Canvas::text_center` 仅用于 x 也是框中心的情况；“Show control hints”标签在选框右侧 13·s 处**左对齐**（`box.x+box.w+13s`，旧代码错把它居中在 x=77s）；顶部通知文字在整窗中心 `c.w*0.5` 居中（旧代码把 28 当中心导致向左出框），`layout_notice_box` 按实测宽度给框并缩放长文案。规划器标题/数据/三行提示用 `fit_font_px` 对信息卡内宽做实测自适配（所给截图的文字本来在卡内；溢出的实际是底栏）。规划底栏按 `kPlannerButtonLogicalWidths`+7 个 8 间距+两侧 14 内边距 = **920** 逻辑宽，旧 900 会让主按钮右框超出 6；按钮整体位置/字号/文案不变，居中重新排。
- **回归约束**：打开设置时用 `settings_for_editor(saved, live active, span, arc)` 取活动门实际跨度/弧高；否则会退回旧保存值、把规划时改过的门缩回去。对应断言在 `tests/test_localization_settings.cpp`，不要删。保存才应用/改菜单语言；取消/Esc/X 丢弃。
- INI 现写 `version=3`，新增 `truck_model=small|striker_4x4|striker_6x6|striker_8x8`。缺键/旧 v1/v2 配置默认小型，非法/未知车型值不改设置并回退默认；其余键：`gate_span_m, arc_height_m, spray_intensity, auto_stop_seconds, pan_speed, zoom_speed, rainbow_strength, show_hints, language, left_truck_*/right_truck_*`（speed_scale, elevation_offset_deg, stream_scale, mist_scale）。四款共用左右微调，旧数值继续绑定左右位置，**不因切换车型而交换或清零**。
- 车型切换（v1.1.0）：`truck_catalog` 是唯一车型资产/喷口来源。`g_truck_assets[kTruckModelCount]` 按车型懒加载并缓存两个 `XPLMObjectRef`；`XPLMCreateInstance` 仍每对独立持有，实例销毁不卸载缓存。设置窗仍编辑 `g_edit_settings` 副本，只有保存时 `commit_edit_settings` 才切换；活动门先创建新车型的实例对，保存配置成功后再销毁旧车实例并替换 `g_gate.trucks`，接着 `update_gate_instances(true)` 用新喷口重算水量/雾锚。新资产不可用/实例创建失败时返回错误并保留旧车，不改已保存设置；`save_settings_file` 失败则销毁临时实例。已有发射器实例不重建，切换时旧粒子可按寿命自然消散。未有活动门时只保存选择，下次规划 `create_truck_pair(g_settings.truck_model, …)` 使用它。
- **Striker 炮塔动画（v1.1.0 新增，已实机验收）**：
  - 内置 Striker OBJ 无任何 `ANIM_`。`kTurretRigs` 对 4×4/6×6/8×8 分别记录 `ATTR_LOD 0 500` 中主车顶水炮的 `TRIS` 起点（15030 / 20994 / 21342）和长度 6978 索引（2326 三角形）；8×8 的炮塔 z 坐标整体前移 1.6 m。源文件大小必须等于 `1981214 / 2086331 / 2223944`，否则警告并回退静态，防止 X-Plane 更新后错套索引。
  - 主水炮范围被拆成 4 段：移动 `[0,1106)`、固定插座 `[1106,1226)`、移动 `[1226,2316)`、固定插座 `[2316,2326)`（局部三角形，半开）。固定插座是 130 个三角形（底筒），其余 2196 个三角形全部随塔体运动。`rig_truck_obj_text` 只改写目标 `TRIS` 行并插入动画块；其余所有行/VT/索引原样复制。`rewrite_rig_texture_paths` 定位 `TEXTURE`/`TEXTURE_NORMAL` 的原贴图（ALB 的 `.png` 若不存在则用同名 `.dds`），复制到 `<cache>/turret_rig/textures/`，并把 OBJ 内记录改成无空格的 `TEXTURE\ttextures/<文件名>`。**不能再写回指向原目录的相对路径**：X-Plane 的 `TEXTURE` 记录在首个空白处截断，`../../../../default scenery/...` 会被读成 `../../../../default` 并让整辆 Striker 无材质（首版动画实测到的问题，见 Log.txt 的 `E/SCN: Failed to find resource '../../../../default'`）。
  - 动画 OBJ 用 X-Plane OBJ8 的 `ANIM_begin/ANIM_trans/ANIM_rotate/ANIM_end`；自定义浮点数据引用 `watergate/turret/yaw_deg`、`watergate/turret/pitch_deg`（`kCustomDatarefCount` 已 9→11），必须在载入 OBJ 前注册；`create_truck_pair` 把这两个名字作为实例数据引用表传给 `XPLMCreateInstance`，每帧在 `XPLMInstanceSetPosition` 的 float[2] 里按 `{yaw,pitch}` 推送；左右实例共享 dref 名但各自拥有独立实例内存。`TruckAssets/TruckPair.turret_animated` 标明是否加载了动画派生模型；动画加载失败则回退成静态原模型并仍设 false。
  - 枢轴为底座插座包围盒中心：x=0,y=3.27914095,z=-4.3696489（8×8 z=-5.9696489）。嵌套顺序为外层 yaw（绕 +Y）→内层 pitch（绕 +X）；正 yaw 是朝车头左转，正 pitch 是抬炮口。`ANIM_rotate` 映射用恒等 `[-180,180]`（yaw）和 `[-90,90]`（pitch）。静止姿态的轴向从黄色喷口圈平面实测为本地 −Z、炮口中心仍为 `lateral=-0.01575,height=3.57945,z=-forward`。
  - `evaluate_turret_pose` 按 `Ry(yaw)·Rx(pitch)` 绕枢轴刚体变换静止炮口/轴，输出实际炮口中心与方向；`solve_turret_aim` 每侧从 0° 开始迭代：实际炮口→`drag_apex_aim`→速度倍率/仰角偏移（clamp5–88°）→`drag_apex_state` 回写 TTL→把最终 `aim.heading/elevation` 转为关节目标 yaw=`truck_heading-aim_heading`（归一化 ±180）、pitch=`aim_elevation`，最多 32 次/容差 1e-4°，测试覆盖所有标称极值及 ±18 m/s 风。稳定点处发射器位置按实际炮口、初速方向与炮口轴一致；**粒子和雾虹的 PSS 资源、阻力/重力曲线不变**，速度与仰角仍由同一风阻求解按新炮口位置算出。
  - `GateState.turret[2]` 保存 current/target 角度（度），`turret_motion_initialized` 控制首帧对齐。初次放置、从暂停恢复、切换车型时 snap 到目标；运行中目标变化用时间常数 0.18 s 的指数跟随（flight loop 20 Hz），暂停保持。几何/求解成功才更新目标；求解失败沿用 emitter 不动的保守行为。日志 `Water aim ... | turret L yaw=... pitch=... iters=... R ...`。水柱在动画平滑过渡的短暂期间使用目标姿态，炮塔视觉在约0.2–0.5 s 内追平，稳态一致。

### 4.2 水柱粒子/风阻不变量

- 每车 **1 个 `water_gate_jet` emitter、3 个 SUB_EMITTER**：`water_stream`(type0,轴向水柱纤维)、`water_breakup`(type1,破碎水珠)、`water_mist`(type2,水雾蓬)。**三层都从喷口同轨发射**；雾/水珠上升段透明，过顶前后与渐淡水柱交叉显影，之后才提高 drag、改变有效重力/湍流。**不要再加入顶点独立 crown 点源**（v0.3 曾因此出现断层，v0.4 已修并获认可）。
- 贴图：`water_gate.png` 8×8/1024²，0–15 纤维、16–31 破碎、32–63 水雾。三类型共享池 `MAX_PARTICLES 16384`。
- emitter `DATAREFS 6` 顺序必须与 `create_emitter_pair_for` 和两车实例 float 数组一致：0 `watergate/spray/speed_mps`、1 `elevation_deg`、2 `core_rate`、3 `mist_rate`、4 `jet_ttl_s`、5 `breakup_rate`。标准每车速率 core700 / mist150 / breakup460；轻 380/90/260，浓1100/220/720；breakup/mist 随 `mist_scale`，core 随 `stream_scale`。共享池预算超过15500时 `cap_rate_pair` 会同步降该层两车速率。
- 基准寿命 `S = clamp(T_apex*1.08+0.05, .6, 9.8)`，`T_apex` 来自微调后 `drag_apex_state.time_s`。PSS TTL 倍率：水柱 **1.0×S**、破碎 **2.05×S**、雾 **2.25×S**，各 ±4% 随机。`kJetLifeMultiplier=1.08`、padding .05、倍率常量必须与生成器一致。
- 线性阻力 `dv/dt = −drag*(v−wind) − gravity`，核心及雾上升段 drag `0.16/s`；`kJetDragPerSecond=0.16`、生成器 `JET_DRAG_PER_S`、PSS曲线、bow锚点积分要同步。`gate_math::drag_apex_aim` 解到指定顶点的初速；微调保留 base heading、速度×speed_scale、仰角加 offset（clamp5–88°），再以 `drag_apex_state` 算实际 T_apex 写回。
- 风读 `sim/weather/aircraft/wind_now_x/y/z_msc`（本地 x东/y上/z南，m/s），每次截到18m/s。瞄准风场变化才更新喷口；水雾锚点也用这个风。
- 发射喷口：车中心 ±span/2。目标水顶 `centre_ground+arc_height`；两车地面独立 probe。小型车继续用固定近似锚点：+0.25 m 向前、0 lateral、2.70 m 高，已验收水柱/雾虹不变。三种标准 Striker 的**静止姿态**取主车顶水炮正面的黄色喷口圈中心：4×4/6×6 为 forward=5.0173 m、lateral=-0.01575 m、height=3.57945 m；8×8 同高同 lateral、forward=6.6173 m（从内置 OBJ 实测，左/右 `_1`/`_2` 几何相同，反推前向取 `-z`）。v1.1.0 动画迭代后，Striker 的运行时发射点由 `solve_turret_aim` 按实际 yaw/pitch 绕枢轴变换得到，不再固定为 catalog 静止值；小型分支仍走 `truck_nozzle_offset`。HRET 版本不在此次四选项内。
- 最小跨度 24 m 的离线间距核对（各车中心到水门中心 12 m）：两车顶点沿各自前向的最大占用为小型 3.7736 m、Striker 4×4/6×6 6.373 m、Striker 8×8 7.973 m，故车头之间仍有约 16.45 / 11.25 / 8.05 m，静态模型不会互相重叠；车身宽度（小型 2.83 m、Striker 3.52 m）不改变沿水门轴的中心距。实机仍需观察翼子板/探照灯等与飞机、地面的观感。
- 水雾过顶后的平均曲线（归一化寿命）：alpha在age<.30为0，.43=.105、.50=.20峰值、.58=.18、.65≈.152、.68=.14，后衰减；drag .16保持到.43→.56=.22→.72=.42→.75=.42→1=.74；gravity 1到.43→.56=.86→.75=.78→1=.90。完整数值仍以生成器为准。

### 4.3 当前“艺术雾虹”（自 v0.5.2，用户已认可第一版）

- 独立 `water_gate_rainbow` PSS/OBJ：1个 ATTACH 粒子，`BILLBOARD`、`BLEND_MODE ADD`、`DIFFUSE=AMBIENT=0`；`MAX_PARTICLES 2`，TTL 3600s，静止固定相对 billboard 原点位置由插件设。纹理由生成器绘制：上半弧 46°–134°、9°软端、厚约外半径5.5%、内紫到外红、峰值 alpha .76。**不是体积散射，不是真实雨虹。**半径 `R=max(4, .78*arc_height)`、`size=2R/.92` 不变；颜色/几何未获准调整。
- `water_gate_rainbow.pss` `DATAREFS 3` 顺序：`watergate/bow/strength`→SLOT0 `INITIAL_ALPHA`；`watergate/bow/size_m`→SLOT1 INITIAL_SIZE；`watergate/bow/radiance`→SLOT2 `EMISSIVE`（表0→0..500→500）。总计 `kCustomDatarefCount=9`（6 spray+3 bow），`g_custom_drs[9]`。**改顺序/数量要同步 PSS、create_bow_instance、register/unregister。**
- `bow_math::evaluate_bow_visual` 分离透明与辐射：
  - `daylight=smoothstep(2.5°,10°,sun_pitch)`：太阳高度≥10°=1，≤2.5°=0，中间平滑。
  - 跟踪有效且 slider>0、daylight>0、mist>0时：`opacity=daylight*mist_presence`；`emissive=500*strength²*daylight`（`strength`为0–1滑块）。因此100%=500、90%=405、50%=125、25%=31.25；**自 v0.5.4 默认 100%（500）**，中间值仍按平方曲线更暗。`kBowPeakEmissive=500`、`kBowEmissiveTableMax=500`、生成器`BOW_EMISSIVE_KEY=500`同步，曲线/资源未因默认值改变。
  - **没有**facing/镜头水平朝向/镜头俯仰折扣；所有水平朝向同样亮。缺失 sun_pitch 或未跟踪时关闭。太阳高度**不是天气/云量**：阴天仍显示，靠手动滑条（TODO-1）。
- 雾量：最终（cap_rate_pair后）L/R mist rate → `mist_presence=clamp(0.5*(L+R)/kEmitterMistRates[1](150),0,1)`。标准150/150=1；light90/90=.6；dense220/220→1；一侧0另一侧150=.5；都0→0隐藏。`update_bow_effect`每50ms用此乘alpha。
- **动态位置**（`bow_math::evaluate_mist_crown`）：以每车实际微调、含风瞄准后的 `launch_velocity` 和 `wind`，按 water_mist 的平均 drag/gravity 曲线从喷口做360步中点积分到归一化age .65；取age **.43..65** 内按alpha加权的轨迹重心（average age≈.5412）。只跟随高可见性的细雾冠，不取后来巨大透明尾迹质心；未模拟随机turbulence/±4%TTL/面积膨胀。**bow_math.cpp 中镜像的 mist alpha/drag/gravity数组必须和生成器同步。**
- 两车各自 `nozzle + sample.displacement` 得 L/R 冠；`combine_mist_crowns` 按最终实际 mist 发射率加权（一侧0只跟另一侧，两0隐藏）。存 `GateState.bow_anchor_local`/`bow_anchor_valid`；`update_gate_instances`在算完rates后更新，风变化或设置保存都会刷新。
- 放置：把锚点当作彩色弧**顶**。billboard origin = `(anchor.x, max(centre_ground+.05, anchor.y−R), anchor.z)`。旧版origin在ground+.05、顶仅R；当前arc21时约从16.4m升至18.56m（span68、L+3°/R−4°、无风基准），动态微调/风会变；极端下压trim有地面下限。非法样本回退 nominal apex `{cx,ground+arc,cz}` 并打警告。
- 日志：`Water aim: ...`、`Bow fx: slider=.. sun=.. daylight=.. mist=.. alpha=.. emissive=.. size=.. anchor=(x,y,z) rel-gate...`（参数显著变化且≥0.5s节流）。**回放冻结会把白天HDR发光保留到夜间曝光，不能用来评判实时亮度；正常时间推进会按daylight隐藏。**

## 5. 已验收里程碑与排查要点

- v0.1：菜单/规划/内置消防车/PSS水柱/设置/双语；修复保存重置live span。用户确认功能正常。
- v0.2：重画64格图集、修PSS键域外插，厚实水柱+雾化+风阻；用户确认水效好，初版大灰彩虹被拒。
- v0.3：改局部细弧+强度控制，设置窗加左右车各4滑块；用户认可水效/设置，但指出衔接断层。
- v0.4：删除crown点源，三层同喷口同轨；用户确认“现在的过渡没问题了”，不同天气/风力下水柱符合预期。
- v0.5.0：雾虹拆alpha/HDR辐射通道、去方位折扣、绑定水雾量；100%仅隐约可见。
- v0.5.1：100%→400，用户确认“现在清晰可见了”。
- **v0.5.2：100%→500；新增水雾冠动态锚点。用户确认“OK 彩虹对于第一个版本没问题了”，但记录阴天手动调节TODO与真实版TODO。**
- **v0.5.3：已部署的纯 UI 修复（用户随后转入默认值调整，未明确验收）：设置页提示标签不再覆盖选框；绿/红车标识改正；通知文字真正居中；规划底栏 920 逻辑宽包住主按钮；规划文字增加宽度自适配和回归测试。无资源或水效/雾虹改动。**
- **v0.5.4：应用户要求把默认雾虹强度从25%改为100%；改了 `Settings`/`kDefaultRainbowStrength`/`BowVisualInput::strength` 默认并加显式测试，部署时用户配置里已是 `rainbow_strength=1`，无需也不应迁移其他已保存的自选值。未改资源、亮度标定或几何。**
- **v1.0.0：首个公开版本。统一 CMake/插件版本/README/HANDOFF 为 1.0.0；首次 Git commit、推送 public GitHub 仓库、打 `v1.0.0` annotated tag 并发布 `WaterGate-v1.0.0-win64.zip` 运行包（GitHub 另提供自动源码归档）。未改水效/几何/资源；项目自身许可证按用户决定暂不添加。**
- **v1.1.0 车型选择候选（2026-12-26，本轮迭代前状态）：新增 4 种成对消防车型（小型默认、Striker 4×4/6×6/8×8 标准炮塔）、`truck_model` 配置键/版本 3、四选一设置行、逐车型静止喷口锚点、按车型缓存/活动门事务式切换与失败回退。用户已实机切换四款，反馈“水柱的位置基本没问题”；原水效/粒子/雾虹资源与曲线不变。**
- **v1.1.0 正式版（2026-12-26）：新增三种 Striker 主车顶水炮随动。本机从内置静态 OBJ 生成带 yaw/pitch 嵌套动画的缓存副本；保留固定底座，只转上层炮体；两自定义数据引用按实例传入；用最终风阻+微调后的瞄准方向驱动，并求炮口随动后的耦合瞄准；炮口/发射器/雾虹同步；0.18s 跟随；暂停保持，首次/恢复/换车型对齐；静态回退。用户要求版本号保留1.1.0，最终版保持1.1.0。用户已实机确认四款切换、喷口位置、炮塔动画、风天/左右微调跟随均正常。开发中首版派生 OBJ 因贴图相对路径经过带空格的 `default scenery` 被 X-Plane 截断，导致三种 Striker 全白无材质；已复制原贴图到缓存 `textures/` 并改用无空格相对路径，加回归断言，用户重测三款材质均正常。README 新增 2560×1440 静态 WebP 实机截图并说明多种消防车型；已构建 Windows 运行包、发布 v1.1.0 tag 与 Release。**

排查：正常启动日志有 `WaterGate 1.1.0 starting`、`Loaded nozzle jet emitter`、`Loaded rainbow emitter`、`Water aim`、`Bow fx`，无 PSS/资产加载错误；选择车型后有 `Loaded built-in fire truck model=... side=left/green|right/red mode=static|animated-rig: ...` 与 `Truck pair ready: model=... turret=animated|static nozzle ...`。Striker 生成缓存会打 `Built local animated turret OBJ (...)`；若模型版本/缓存/资源失败，查找 `Unsupported built-in Striker revision` / `Could not rig` / `falling back to the stock static pair` 且水门继续可用。切换已激活水门有 `Active gate switched to fire truck model ...`；`Water aim ... | turret L yaw=... pitch=... iters=... R ...` 记录给喷口/粒子的目标姿态。历史日志会被覆盖；`Select-String ... Log.txt -Pattern '\[WaterGate\]'`。用户已在 2026-12-26 实机确认动画、炮口对准、位置调整和贴图恢复均正常；最终版实机日志确认三种 Striker 的缓存 `textures/` 生成且无 `E/SCN` 贴图错误。若日志出现 `Failed to find resource '../../../../default'`，说明读到了旧的含空格缓存或未使用修复版。实机亮度/天气观感由用户观察，单元测试只验证数学、状态与纯布局计算。
