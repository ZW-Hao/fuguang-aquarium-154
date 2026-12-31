# 许可和署名

Copyright (c) 2026 浮光实景鱼缸项目作者

本项目的程序、工具、文档、蓝焰斗鱼动作素材和预览沿用 [MIT 许可](LICENSE)。分发请保留版权和许可声明。动作与巡游算法源自浮光实景鱼缸社区版项目作者的原创内容。板载 FGS2 数据为 240 像素版本的双向滑行、悬停和转身姿态。

- 固件使用 ESP-IDF v6.1.1、Wi-Fi 与射频组件、lwIP、wpa_supplicant、FreeRTOS、Picolibc、Mbed TLS 和 TF-PSA-Crypto。随附许可原文在 [licenses](licenses) 目录。
- 微雪 33866 的显示参数按厂商出厂示例和原理图核对。产品名仅用于识别硬件。
- 主机测试使用系统 C++ 标准库和 CommonCrypto 或 OpenSSL。预览视频使用 FFmpeg 离线编码。开发工具链和烧录工具由使用者另行安装。
- 手机控制和连接码模块在浮光社区版代码基础上改编。手机页面鱼图同属社区版蓝焰素材。内嵌控制页面由开发板本地提供。
- vendor/cJSON 为 cJSON 1.7.19，采用 MIT 许可。vendor/qrcodegen 源自 LVGL 9.4.0 附带的 Project Nayuki QR Code generator library，使用标准 C 头文件和断言，保留 MIT 声明。许可见 [cJSON](licenses/cJSON.txt) 与 [qrcodegen](licenses/qrcodegen.txt)。
- 主机侧预览工具可选用 Pillow、FFmpeg 和系统字体，macOS 的界面及扫码测试使用系统 WebKit 与 Core Image。这些工具和字体文件不在包内。
