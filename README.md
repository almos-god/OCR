# DrawingPadPro

DrawingPadPro是一个功能丰富的图像处理与OCR识别工具，基于Qt框架开发，集成了绘图、图像编辑和文字识别等多种功能。以下是详细功能特性介绍：

---

# 功能特性

## 1. 截图功能
- **延迟截图**：支持三种延迟时间，避免干扰当前窗口操作。

## 2. 图像转文字功能（OCR）
- **引擎支持**：基于 Tesseract OCR 文本识别引擎，通过 Qt 调用实现。
- **跨平台依赖**：程序直接使用 Tesseract API 识别图像。OpenCV 4 为可选依赖：Linux/macOS/FreeBSD 通过 `pkg-config` 检测到 `opencv4` 时用于清晰度检测、锐化和 OCR 输入放大；未安装时使用 Qt 图像处理回退。Windows 使用项目提供的 Tesseract DLL；Linux/macOS 使用本机安装的 Tesseract 开发库。FreeBSD 15 amd64 可用 `scripts/build-freebsd.sh` 自动从 FreeBSD 包仓库获取运行库，并将运行所需的库和 Qt 插件放入构建输出目录。
- **语言数据**：启动时扫描程序目录和项目目录下的 `tessdata` 文件夹，只列出可用的 `.traineddata` 模型。构建时将 `bin/tessdata` 与项目 `tessdata` 中的有效模型复制到程序旁；Git LFS 指针文件会被忽略。模型采用 Apache License 2.0。
- **日漫竖排识别**：日语识别会用稀疏文字区域补充整页检测，并在 `jpn_vert.traineddata` 可用时对候选区域进行垂直文字复识别；模型不可用时回退到常规日语 OCR。
- **识别速度**：同一语言组合复用已初始化的 Tesseract 引擎，并使用不做自动方向检测的页面分割模式；Unix 构建产物请用 `run-drawing.sh` 启动，默认限制 OCR 为单线程以避免 OpenMP 过度并行。识别旋转文字时请先旋正图像。
- **Debian/Ubuntu 依赖安装**：`sudo apt install pkg-config libtesseract-dev`。项目使用仓库中已有的语言模型，不需要为模型额外安装 `tesseract-ocr` 语言包。Linux 构建时会自动下载并打包 Qt SVG 运行库和图标插件；Windows 发布时请使用 `windeployqt` 部署 Qt SVG 图像格式和图标引擎插件，以确保 SVG 按钮图标可显示。
- **FreeBSD 构建**：在 FreeBSD 15 amd64 上安装 C++ 编译器、Qt 6 开发工具、`pkg` 和 `pkg-config` 后运行 `scripts/build-freebsd.sh`。首次构建会从系统配置的 FreeBSD 包仓库下载依赖到项目 `bin/freebsd/15/amd64`，并在 `build/freebsd-15-amd64` 生成包含运行库、Qt 插件和 OCR 模型的输出。最终运行机器无需单独安装 Tesseract 或语言模型；从源码构建仍需要编译器和 Qt 开发工具。
- **语言支持**：
  - 内置英语、中文(简体/繁体)；安装其他 Tesseract 语言模型后可扩展到更多语言
  - 多语言同时识别
  - 语言设置持久化存储
- **交互设计**：
  - 隐藏式抽屉布局：默认折叠在窗口左侧，不占用显示区域。
  - 使用时展开：显示区域宽度缩小一半，右侧为可编辑文本框。
  - 翻译下拉框：选择目标语言后自动检测 OCR 原文语言并离线翻译；译文替换文本框内容，选择“不翻译”可恢复原文。
  - 功能按钮：
    - `关闭`：收起抽屉
    - `保存文件`：导出识别文本
    - `复制`：快速复制文本到剪贴板
- **离线翻译**：构建时自动获取 CTranslate2、SentencePiece、fastText 和 NLLB-200 distilled INT8 模型，并将运行库和模型放入应用的 `translation` 目录。模型约 623 MB，首次构建需联网；打包后的应用可离线翻译。模型采用 CC BY-NC 4.0，仅限非商业用途；fastText 语言识别模型采用 CC BY-SA 3.0。许可证随运行文件提供。
- **Windows 翻译依赖**：Qt/MinGW 构建时使用 PowerShell、CMake、curl、tar 和匹配的 MinGW make；Linux/macOS 使用 CMake、curl、tar、qmake 和 make。FreeBSD 构建脚本会在运行时依赖打包步骤中构建翻译组件。
- **性能优化**：
  - Tesseract API 实例复用，减少初始化开销
  - 移动语义优化，避免不必要的深拷贝
  - 异步处理，不阻塞主UI线程

## 3. 绘图功能
- **绘图模式**：
  - 基础绘图模式（自由绘制）
  - 固定图形模式（支持 20+ 预设形状）
- **色彩工具**：
  - 前景色/背景色自定义
  - 取色器（从图像中拾取颜色）
- **编辑功能**：
  - 局部擦除
  - 区域填充
  - 图像裁剪

## 4. 视图功能
- **缩放控制**：0.1x ~ 8x 无级缩放
- **自动校正**：智能保持图像显示位置

## 5. 操作历史
- **撤销/重做**：支持多步操作回溯
- **多窗口**：可同时打开多个工作窗口

## 6. 用户界面设计
- **布局优化**：
  - 功能分区明确
  - 操作路径扁平化
- **交互体验**：
  - 学习成本低
  - 操作效率高

## 7. 用户界面设计
- **视觉效果**：
  - 现代化UI设计
  - 彩色流动背景动画
  - Windows亚克力效果（毛玻璃效果）
  - 自定义控件样式
- **布局优化**：
  - 功能分区明确
  - 操作路径扁平化
- **交互体验**：
  - 学习成本低
  - 操作效率高
  - 浮动消息提示

## 8. 技术实现
- **框架与库**：
  - Qt框架：跨平台兼容（Windows/Linux/macOS）
  - Tesseract OCR：文字识别
- **技术特性**：
  - C++17 现代特性（移动语义、智能指针等）
  - 信号槽机制实现模块解耦
  - QtConcurrent 并发处理
  - 异常处理机制
- **扩展性**：
  - 代码可维护性强
  - 便于功能迭代

---
