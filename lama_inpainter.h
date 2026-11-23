#ifndef LAMA_INPAINTER_H
#define LAMA_INPAINTER_H

#include <QImage>
#include <QString>
#include <string>

#include <onnxruntime/core/session/onnxruntime_c_api.h>

// LaMa 图像修复（inpainting）封装，纯 C API + QImage，无 OpenCV/Python 依赖。
// 常驻加载一次 model.onnx（外部权重 model.data 须与其同目录），供多次擦除复用。
class LamaInpainter
{
public:
    static LamaInpainter &instance();

    // 加载模型（model.onnx 的绝对路径），返回是否成功。model.data 须在同目录。
    bool loadModel(const QString &modelPath);

    bool isReady() const;

    // 对 image 中 mask 标记的区域（灰度图，非零像素=待修复）进行修复，
    // 返回与 image 同尺寸的修复后整图；失败返回空 QImage。
    QImage inpaint(const QImage &image, const QImage &maskGray);

private:
    LamaInpainter() = default;
    ~LamaInpainter();
    LamaInpainter(const LamaInpainter &) = delete;
    LamaInpainter &operator=(const LamaInpainter &) = delete;

    void releaseSession();

    const OrtApi *api_ = nullptr;
    OrtEnv *env_ = nullptr;
    OrtSessionOptions *sessionOptions_ = nullptr;
    OrtSession *session_ = nullptr;
    OrtMemoryInfo *memInfo_ = nullptr;
    OrtAllocator *allocator_ = nullptr; // 默认分配器为单例，不释放

    std::string inputNameImage_; // "image"
    std::string inputNameMask_;  // "mask"
    std::string outputName_;     // "painted_image"

    static constexpr int kModelSize = 512; // LaMa-Dilated 固定输入/输出尺寸
};

#endif // LAMA_INPAINTER_H