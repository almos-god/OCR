#include "QCustomImage.h"
#include "lama_inpainter.h"
#include <QDebug>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QInputMethod>
#include <QtConcurrent/QtConcurrent>
#include <QGraphicsScene>

// 构造函数
QCustomImage::QCustomImage(int width, int height)
    : rect(QRectF(0, 0, width, height))
{
    this->width = width;
    this->height = height;
    // 图像初始化设置为灰色
    originalImage = QImage(width, height, QImage::Format_ARGB32);
    originalImage.fill(Qt::white);

    image = QImage(width, height, QImage::Format_ARGB32);
    image.fill(Qt::white);
    foregroundColor = QColor(0, 0, 0);
    backgroundColor = QColor(0, 0, 0);
    borderWidth = 1;
    image_factor=1;
    function1=func_painting;
    graphics1=basic;

    erase_location.setX(-100);
    erase_location.setY(-100);
    r.setTopLeft(QPoint(1000,1000));
    rect.setRect(0,0,100,60);
    now=0;
    buffer.reserve(50);
    buffer.push_back(originalImage);

    offset=20;
    // 更新四条线条的位置
    up_line.setLine(rect.left(), rect.top() - offset, rect.right(), rect.top() - offset);
    down_line.setLine(rect.left(), rect.bottom() + offset, rect.right(), rect.bottom() + offset);
    left_line.setLine(rect.left() - offset, rect.top(), rect.left() - offset, rect.bottom());
    right_line.setLine(rect.right() + offset, rect.top(), rect.right() + offset, rect.bottom());

    expand=true;

    // 文字工具需要接收键盘事件（打字、回车换行）与输入法事件（中文输入）
    setFlag(QGraphicsItem::ItemIsFocusable, true);
    setFlag(QGraphicsItem::ItemAcceptsInputMethod, true);

    textFont = QFont(QStringLiteral("宋体"));
    textFont.setPixelSize(24);
    textColor = QColor(0, 0, 0);

    // Initialize the graphics and function maps
    initializeGraphicsFunctionMap();
    initializeFunctionFunctionMap();

    // 后台 inpaint 完成后回到主线程更新图像
    connect(&eraseWatcher, &QFutureWatcher<QImage>::finished, this, &QCustomImage::onEraseFinished);
}

    // Implementation of initializeGraphicsFunctionMap
    void QCustomImage::initializeGraphicsFunctionMap()
    {
        graphicsFunctionMap[all_my_graphics::basic] = &QCustomImage::painting_basic;
        graphicsFunctionMap[all_my_graphics::straight_line] = &QCustomImage::painting_straight_line;
        graphicsFunctionMap[all_my_graphics::right_circle] = &QCustomImage::painting_right_circle;
        graphicsFunctionMap[all_my_graphics::ellipse] = &QCustomImage::painting_ellipse;
        graphicsFunctionMap[all_my_graphics::isosceles_triangle] = &QCustomImage::painting_isosceles_triangle;
        graphicsFunctionMap[all_my_graphics::right_triangle] = &QCustomImage::painting_right_triangle;
        graphicsFunctionMap[all_my_graphics::right_rectangle] = &QCustomImage::painting_right_rectangle;
        graphicsFunctionMap[all_my_graphics::rounded_rectangle] = &QCustomImage::painting_rounded_rectangle;
        graphicsFunctionMap[all_my_graphics::diamond] = &QCustomImage::painting_diamond;
        graphicsFunctionMap[all_my_graphics::hexagon] = &QCustomImage::painting_hexagon;
        graphicsFunctionMap[all_my_graphics::four_pointed_star] = &QCustomImage::painting_four_pointed_star;
        graphicsFunctionMap[all_my_graphics::five_pointed_star] = &QCustomImage::painting_five_pointed_star;
        graphicsFunctionMap[all_my_graphics::six_pointed_star] = &QCustomImage::painting_six_pointed_star;
        graphicsFunctionMap[all_my_graphics::lightning] = &QCustomImage::painting_lightning;
        graphicsFunctionMap[all_my_graphics::left] = &QCustomImage::painting_left;
        graphicsFunctionMap[all_my_graphics::right] = &QCustomImage::painting_right;
        graphicsFunctionMap[all_my_graphics::top] = &QCustomImage::painting_top;
        graphicsFunctionMap[all_my_graphics::bottom] = &QCustomImage::painting_bottom;
        graphicsFunctionMap[all_my_graphics::rounded_rectangle_annotation] = &QCustomImage::painting_rounded_rectangle_annotation;
        graphicsFunctionMap[all_my_graphics::cloud_annotation] = &QCustomImage::painting_cloud_annotation;
        graphicsFunctionMap[all_my_graphics::circle_annotation] = &QCustomImage::printing_circle_annotation;
    }

    // Implementation of initializeFunctionFunctionMap
    void QCustomImage::initializeFunctionFunctionMap()
    {
        functionFunctionMap[all_my_function::func_painting] = &QCustomImage::choice_painting;
        functionFunctionMap[all_my_function::func_color_extractor] = &QCustomImage::color_extractor;
        functionFunctionMap[all_my_function::func_my_erase] = &QCustomImage::my_erase;
        functionFunctionMap[all_my_function::func_fill] = &QCustomImage::fill;
        functionFunctionMap[all_my_function::func_crop] = &QCustomImage::crop;
        functionFunctionMap[all_my_function::func_text] = &QCustomImage::text_tool;
        functionFunctionMap[all_my_function::func_ai_free_select] = &QCustomImage::ai_free_select;
    }

    //添加新文件
    int QCustomImage::addimage()
    {
        if (now == 49)
        {
            for (int i = 0; i < 49; i++)
            {
                buffer[i] = buffer[i + 1]; // 每个元素向前移动一位
            }
            buffer.pop_back();
            now--;
        }
        buffer.push_back(originalImage);
        width=originalImage.width();
        height=originalImage.height();
        rect.setSize(QSizeF(width, height));
        qDebug() << "纳入新文件";
        now++;
        return 0;
    }
    //重做
    int QCustomImage::undoimage()
    {
        if(now < buffer.size()-1&&now<49)
        {
            originalImage = buffer[++now];
            width = originalImage.width();
            height = originalImage.height();
            rect.setSize(QSizeF(width, height));
            int newWidth = static_cast<int>(this->width * image_factor);
            int newHeight = static_cast<int>(this->height * image_factor);
            image = originalImage.scaled(newWidth, newHeight, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
            update();
            emit refresh_signals();
            qDebug()<<"后一个文件";
            return 0;
        }
        return -1;
    }
    //撤销
    int QCustomImage::redoimage()
    {
        if(now!=0)
        {
            originalImage=buffer[--now];
            width=originalImage.width();
            height=originalImage.height();
            rect.setSize(QSizeF(width, height));
            int newWidth = static_cast<int>(this->width * image_factor);
            int newHeight = static_cast<int>(this->height * image_factor);
            image = originalImage.scaled(newWidth, newHeight, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
            update();
            emit refresh_signals();
            qDebug()<<"前一个文件";
            return 0;
        }
        return -1;
    }
    void QCustomImage::set_expansion(bool expand)
    {
        this->expand=expand;
        if(this->expand==true)
            function1=all_my_function::func_expansion;
    }
    //保存
    void QCustomImage::imageredraw()
    {
        image=image.scaled(width*image_factor, height*image_factor, Qt::IgnoreAspectRatio, Qt::SmoothTransformation); // Update the image reference
    }
    //改变功能
    void QCustomImage::changefunction(all_my_function function)
    {
        this->function1=function;
        if (function != all_my_function::func_my_erase) {
            // 切离 AI 擦除时丢弃尚未提交的涂改笔画
            eraseMask = QImage();
            eraseMaskHasContent = false;
        }
        if (function != all_my_function::func_text) {
            activeTextIndex = -1;
        }
        if(this->function1==all_my_function::func_size)
        {
            size();
        }
        else if(this->function1==all_my_function::func_right_rotation)
        {
            right_rotation();
        }
        else if(this->function1==all_my_function::func_left_rotation)
        {
            left_rotation();
        }
        else if(this->function1==all_my_function::func_flip_horizontally)
        {
            flip_horizontally();
        }
        else if(this->function1==all_my_function::func_flip_vertically)
        {
            flip_vertically();
        }
    }
    //改变图形
    void QCustomImage::changegraphics(all_my_graphics graphics)
    {
        this->graphics1=graphics;
        this->function1=func_painting;
    }
    void QCustomImage::setforegroundColor(QColor color,bool foregroundcolor)
    {
        foregroundColor = color;
        if(foregroundcolor==false)
            foregroundColor.setAlpha(0); // 设置为透明
        else
            foregroundColor.setAlpha(255); //
        qDebug() << "修改前景色";
    }
    QColor QCustomImage::getforegroundColor()
    {
        return foregroundColor;
    }
    void QCustomImage::setbackgroundColor(QColor color,bool backgroundcolor)
    {
        backgroundColor = color;
        if(backgroundcolor==false)
            backgroundColor.setAlpha(0); // 设置为透明
        else
            backgroundColor.setAlpha(255); //
        qDebug() << "修改背景色";
    }
    QColor QCustomImage::getbackgroundColr()
    {
        return backgroundColor;
    }
    void QCustomImage::setborderWidth(int width)
    {
        borderWidth = width;
    }
    void QCustomImage::setimage(QImage newimage)
    {
        newimage.setDevicePixelRatio(1.0);
        prepareGeometryChange();
        // 切换图片时清空上一张图片的文字框，避免旧文字残留在新图上
        textItems.clear();
        activeTextIndex = -1;
        this->originalImage = newimage;
        buffer.clear();
        now=0;
        buffer.push_back(originalImage);
        width = originalImage.width();
        height = originalImage.height();
        int newWidth = static_cast<int>(this->width * image_factor);
        int newHeight = static_cast<int>(this->height * image_factor);

        // 添加错误处理，检查缩放是否成功
        QImage scaledImage = newimage.scaled(newWidth, newHeight, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        if (!scaledImage.isNull()) {
            this->image = scaledImage;
            rect.setSize(QSizeF(newWidth, newHeight));
            update();
            emit refresh_signals();
        } else {
            // 处理缩放失败的情况，比如显示错误信息
            qDebug() << "图像缩放失败";
            // 可以选择显示默认图像或者采取其他措施
        }
    }
    void QCustomImage::applyEditedImage(const QImage &newimage)
    {
        if (newimage.isNull())
            return;

        QImage pixelImage = newimage;
        pixelImage.setDevicePixelRatio(1.0);
        prepareGeometryChange();
        originalImage = pixelImage;
        addimage();
        const int scaledWidth = static_cast<int>(width * image_factor);
        const int scaledHeight = static_cast<int>(height * image_factor);
        image = originalImage.scaled(scaledWidth, scaledHeight,
                                     Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        rect.setSize(QSizeF(scaledWidth, scaledHeight));
        update();
        emit refresh_signals();
    }
    QImage QCustomImage::sharpenImage(const QImage &source)
    {
        if (source.isNull())
            return {};

        const QImage input = source.convertToFormat(QImage::Format_ARGB32);
        if (input.isNull())
            return {};

        // 用 5x5 高斯模糊做 unsharp mask（比 3x3 半径更大，对模糊的漫画文字更有效），
        // 并叠加轻度对比度增强，让文字边缘更清晰。
        const int w = input.width();
        const int h = input.height();
        const int weights[5] = {1, 4, 6, 4, 1};
        const double sharpenAmount = 0.8; // 锐化强度
        const double contrast = 1.15;     // 对比度（以 128 为中心）

        QImage sharpened(input.size(), QImage::Format_ARGB32);
        for (int y = 0; y < h; ++y) {
            QRgb *outputLine = reinterpret_cast<QRgb *>(sharpened.scanLine(y));
            const QRgb *rows[5];
            for (int dy = -2; dy <= 2; ++dy) {
                rows[dy + 2] = reinterpret_cast<const QRgb *>(
                    input.constScanLine(qBound(0, y + dy, h - 1)));
            }
            for (int x = 0; x < w; ++x) {
                int blurredRed = 0;
                int blurredGreen = 0;
                int blurredBlue = 0;
                for (int row = 0; row < 5; ++row) {
                    for (int column = 0; column < 5; ++column) {
                        const int sampleX = qBound(0, x + column - 2, w - 1);
                        const QRgb sample = rows[row][sampleX];
                        const int weight = weights[row] * weights[column];
                        blurredRed += qRed(sample) * weight;
                        blurredGreen += qGreen(sample) * weight;
                        blurredBlue += qBlue(sample) * weight;
                    }
                }
                const QRgb center = rows[2][x];
                const auto sharpenChannel = [sharpenAmount, contrast](int value, int blurred) {
                    // 5x5 高斯核权重和为 256
                    const double blur = blurred / 256.0;
                    double v = value + sharpenAmount * (value - blur);
                    v = (v - 128.0) * contrast + 128.0;
                    return qBound(0, static_cast<int>(v + 0.5), 255);
                };
                outputLine[x] = qRgba(
                    sharpenChannel(qRed(center), blurredRed),
                    sharpenChannel(qGreen(center), blurredGreen),
                    sharpenChannel(qBlue(center), blurredBlue),
                    qAlpha(center));
            }
        }

        sharpened.setDevicePixelRatio(1.0);
        return sharpened;
    }
    // 进行缩放
    void QCustomImage::doScaling(qreal factor)
    {
        if (!originalImage.isNull())
        {
            image_factor=factor;
            int newWidth = static_cast<int>(this->width* factor);
            int newHeight = static_cast<int>(this->height* factor);
            image=originalImage.scaled(newWidth,newHeight,Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
            // 更新矩形尺寸
            rect.setSize(QSizeF(newWidth, newHeight));
            emit refresh_signals();

        }
    }
    void QCustomImage::painting_basic(QGraphicsSceneMouseEvent *event,int mouse)
    {
        event->accept();
        if(mouse==1)
        {
            QPointF point = event->scenePos();

            // 获取当前图像和原始图像的尺寸
            QSize currentSize = image.size();
            QSize originalSize = originalImage.size();

            // 计算当前图像和原始图像的中心点坐标
            QPointF currentCenter(currentSize.width() / 2.0, currentSize.height() / 2.0);
            QPointF originalCenter(originalSize.width() / 2.0, originalSize.height() / 2.0);

            // 计算鼠标点击位置距离当前图像中心点的距离
            QPointF distanceToCurrentCenter = point - currentCenter;

            // 将距离除以 image_factor
            QPointF adjustedDistance(distanceToCurrentCenter.x() / image_factor, distanceToCurrentCenter.y() / image_factor);

            // 计算真实坐标，即减去原始图像中心点坐标
            QPointF realPoint = adjustedDistance + originalCenter;
            drawPoint(realPoint, foregroundColor, borderWidth);

        }
        else if(mouse==2)
        {

            QPointF startPoint, endPoint;
            startPoint = event->lastScenePos();
            endPoint = event->scenePos();

            // 获取当前图像和原始图像的尺寸
            QSize currentSize = image.size();
            QSize originalSize = originalImage.size();

            // 计算当前图像和原始图像的中心点坐标
            QPointF currentCenter(currentSize.width() / 2.0, currentSize.height() / 2.0);
            QPointF originalCenter(originalSize.width() / 2.0, originalSize.height() / 2.0);

            // 计算鼠标移动起始位置距离当前图像中心点的距离
            QPointF startDistanceToCurrentCenter = startPoint - currentCenter;
            // 将距离除以 image_factor
            QPointF startAdjustedDistance(startDistanceToCurrentCenter.x() / image_factor, startDistanceToCurrentCenter.y() / image_factor);
            // 计算真实起始坐标，即减去原始图像中心点坐标
            QPointF realStartPoint = startAdjustedDistance + originalCenter;

            // 计算鼠标移动结束位置距离当前图像中心点的距离
            QPointF endDistanceToCurrentCenter = endPoint - currentCenter;
            // 将距离除以 image_factor
            QPointF endAdjustedDistance(endDistanceToCurrentCenter.x() / image_factor, endDistanceToCurrentCenter.y() / image_factor);
            // 计算真实结束坐标，即减去原始图像中心点坐标
            QPointF realEndPoint = endAdjustedDistance + originalCenter;

            drawLine(realStartPoint, realEndPoint, foregroundColor, borderWidth);
        }
        else if(mouse==3)
        {
            addimage();
        }
    }
    void QCustomImage::painting_straight_line(QGraphicsSceneMouseEvent *event,int mouse)
    {
        static QPointF startPoint;

        if (mouse == 1)
        {
            startPoint = event->pos() / image_factor;  // 将坐标除以 image_factor
            backup = originalImage;
        }
        else if (mouse == 2)
        {
            QPointF endPoint = event->scenePos() / image_factor;  // 将坐标除以 image_factor
            originalImage=backup;
            drawLine(startPoint, endPoint, foregroundColor, borderWidth);
            //update();
        } else if (mouse == 3) {
            backup=originalImage;
            addimage();
        }
        qDebug()<<"画直线";
    }
    void QCustomImage::painting_right_circle(QGraphicsSceneMouseEvent *event, int mouse)
    {
        static QPointF startPoint;
        static QImage tempImage;

        if (mouse == 1)
        {
            startPoint = event->pos()/image_factor;
            backup = originalImage;
        }
        else if (mouse == 2)
        {
            QPointF endPoint = event->scenePos()/image_factor;
            originalImage = backup;

            // 计算边长
            qreal width = qAbs(endPoint.x() - startPoint.x());
            qreal height = qAbs(endPoint.y() - startPoint.y());
            qreal sideLength = qMin(width, height);

            // 创建临时图像并绘制矩形和圆
            tempImage = QImage(sideLength + borderWidth * 2, sideLength + borderWidth * 2, QImage::Format_ARGB32);
            tempImage.fill(Qt::transparent);
            QPainter painter(&tempImage);

            QPen pen = QPen(foregroundColor, borderWidth);
            // 改为实线
            pen.setStyle(Qt::SolidLine);
            painter.setPen(pen);

            qreal radius = sideLength / 2;
            // 设置填充颜色为 backgroundColor
            painter.setBrush(backgroundColor);
            painter.drawEllipse(radius - radius + borderWidth / 2, radius - radius + borderWidth / 2, radius * 2, radius * 2);

            // 将临时图像绘制到原始图像上，相对于 startPoint 的位置
            QPainter oriPainter(&originalImage);
            oriPainter.drawImage(startPoint.x(), startPoint.y(), tempImage);

            //update();
        }
        else if (mouse == 3)
        {
            backup = originalImage;
            addimage();
            update();
        }
        qDebug() << "画正圆（现在是随矩形边长变化且位置在左上角与边相切的圆）";
    }
    void QCustomImage::painting_ellipse(QGraphicsSceneMouseEvent *event, int mouse)
    {
        static QPointF startPoint;
        static QImage tempImage;

        if (mouse == 1)
        {
            startPoint = event->pos()/image_factor;
            backup = originalImage;
        }
        else if (mouse == 2)
        {
            QPointF endPoint = event->pos()/image_factor;
            originalImage = backup;

            // 计算矩形范围
            qreal left = qMin(startPoint.x(), endPoint.x());
            qreal top = qMin(startPoint.y(), endPoint.y());
            qreal right = qMax(startPoint.x(), endPoint.x());
            qreal bottom = qMax(startPoint.y(), endPoint.y());

            qreal width = right - left;
            qreal height = bottom - top;

            // 创建临时图像并绘制椭圆
            tempImage = QImage(width+borderWidth * 2, height+borderWidth * 2, QImage::Format_ARGB32);
            tempImage.fill(Qt::transparent);
            QPainter painter(&tempImage);

            QPen pen = QPen(foregroundColor, borderWidth);
            pen.setStyle(Qt::SolidLine);
            painter.setPen(pen);

            // 设置画刷为背景颜色，用于填充椭圆
            painter.setBrush(backgroundColor);

            // 绘制内切椭圆
            painter.drawEllipse(0+borderWidth / 2, 0+borderWidth / 2, width, height);

            // 将临时图像绘制到原始图像上，相对于 startPoint 的位置
            QPainter oriPainter(&originalImage);
            oriPainter.drawImage(left, top, tempImage);

            //update();
        }
        else if (mouse == 3)
        {
            backup = originalImage;
            addimage();
        }
        qDebug() << "画椭圆";
    }
    void QCustomImage::painting_isosceles_triangle(QGraphicsSceneMouseEvent *event, int mouse)
    {
        static QPointF startPoint;
        static QImage tempImage;

        if (mouse == 1)
        {
            startPoint = event->pos()/image_factor;
            backup = originalImage;
        }
        else if (mouse == 2)
        {
            QPointF endPoint = event->pos()/image_factor;
            originalImage = backup;

            // 计算矩形范围
            qreal left = qMin(startPoint.x(), endPoint.x());
            qreal top = qMin(startPoint.y(), endPoint.y());
            qreal right = qMax(startPoint.x(), endPoint.x());
            qreal bottom = qMax(startPoint.y(), endPoint.y());

            qreal width = right - left;
            qreal height = bottom - top;

            // 创建临时图像并绘制等腰三角形
            tempImage = QImage(width + borderWidth * 2, height + borderWidth * 2, QImage::Format_ARGB32);
            tempImage.fill(Qt::transparent);
            QPainter painter(&tempImage);

            QPen pen = QPen(foregroundColor, borderWidth);
            pen.setStyle(Qt::SolidLine);
            painter.setPen(pen);

            // 设置画刷为背景颜色，用于填充三角形
            painter.setBrush(backgroundColor);

            QPointF trianglePoints[3];
            trianglePoints[0] = QPointF(width / 2 + borderWidth / 2, borderWidth / 2);
            trianglePoints[1] = QPointF(borderWidth / 2, height + borderWidth / 2);
            trianglePoints[2] = QPointF(width + borderWidth / 2, height + borderWidth / 2);

            painter.drawPolygon(trianglePoints, 3);

            // 将临时图像绘制到原始图像上，相对于 startPoint 的位置
            QPainter oriPainter(&originalImage);
            oriPainter.drawImage(left, top, tempImage);

            //update();
        }
        else if (mouse == 3)
        {
            backup = originalImage;
            addimage();
        }
        qDebug() << "画等腰三角形";
    }
    void QCustomImage::painting_right_triangle(QGraphicsSceneMouseEvent *event, int mouse)
    {
        static QPointF startPoint;
        static QImage tempImage;

        if (mouse == 1)
        {
            startPoint = event->pos()/image_factor;
            backup = originalImage;
        }
        else if (mouse == 2)
        {
            QPointF endPoint = event->pos()/image_factor;
            originalImage = backup;

            // 计算矩形范围
            qreal left = qMin(startPoint.x(), endPoint.x());
            qreal top = qMin(startPoint.y(), endPoint.y());
            qreal right = qMax(startPoint.x(), endPoint.x());
            qreal bottom = qMax(startPoint.y(), endPoint.y());

            qreal width = right - left;
            qreal height = bottom - top;

            // 创建临时图像并绘制直角三角形
            tempImage = QImage(width + borderWidth * 2, height + borderWidth * 2, QImage::Format_ARGB32);
            tempImage.fill(Qt::transparent);
            QPainter painter(&tempImage);

            QPen pen = QPen(foregroundColor, borderWidth);
            pen.setStyle(Qt::SolidLine);
            painter.setPen(pen);

            // 设置画刷为背景颜色，用于填充三角形
            painter.setBrush(backgroundColor);

            QPointF trianglePoints[3];
            trianglePoints[0] = QPointF(borderWidth / 2, height + borderWidth / 2);
            trianglePoints[1] = QPointF(width + borderWidth / 2, height + borderWidth / 2);
            trianglePoints[2] = QPointF(width + borderWidth / 2, borderWidth / 2);

            painter.drawPolygon(trianglePoints, 3);

            // 将临时图像绘制到原始图像上，相对于 startPoint 的位置
            QPainter oriPainter(&originalImage);
            oriPainter.drawImage(left, top, tempImage);

            //update();
        }
        else if (mouse == 3)
        {
            backup = originalImage;
            addimage();
        }
        qDebug() << "画直角三角形";
    }
    void QCustomImage::painting_right_rectangle(QGraphicsSceneMouseEvent *event, int mouse)
    {
        static QPointF startPoint;
        static QImage tempImage;

        if (mouse == 1)
        {
            startPoint = event->pos()/image_factor;
            backup = originalImage;
        }
        else if (mouse == 2)
        {
            QPointF endPoint = event->pos()/image_factor;
            originalImage = backup;

            // 计算矩形范围
            qreal left = qMin(startPoint.x(), endPoint.x());
            qreal top = qMin(startPoint.y(), endPoint.y());
            qreal right = qMax(startPoint.x(), endPoint.x());
            qreal bottom = qMax(startPoint.y(), endPoint.y());

            qreal width = right - left;
            qreal height = bottom - top;

            // 创建临时图像并绘制直角矩形
            tempImage = QImage(width + borderWidth * 2, height + borderWidth * 2, QImage::Format_ARGB32);
            tempImage.fill(Qt::transparent);
            QPainter painter(&tempImage);

            QPen pen = QPen(foregroundColor, borderWidth);
            pen.setStyle(Qt::SolidLine);
            painter.setPen(pen);

            // 设置画刷为背景颜色，用于填充矩形
            painter.setBrush(backgroundColor);

            painter.drawRect(borderWidth / 2, borderWidth / 2, width, height);

            // 将临时图像绘制到原始图像上，相对于 startPoint 的位置
            QPainter oriPainter(&originalImage);
            oriPainter.drawImage(left, top, tempImage);

            // update();
        }
        else if (mouse == 3)
        {
            backup = originalImage;
            addimage();
        }
        qDebug() << "画直角矩形";
    }
    void QCustomImage::painting_rounded_rectangle(QGraphicsSceneMouseEvent *event, int mouse)
    {
        static QPointF startPoint;
        static QImage tempImage;

        if (mouse == 1)
        {
            startPoint = event->pos()/image_factor;
            backup = originalImage;
        }
        else if (mouse == 2)
        {
            QPointF endPoint = event->pos()/image_factor;
            originalImage = backup;

            // 计算矩形范围
            qreal left = qMin(startPoint.x(), endPoint.x());
            qreal top = qMin(startPoint.y(), endPoint.y());
            qreal right = qMax(startPoint.x(), endPoint.x());
            qreal bottom = qMax(startPoint.y(), endPoint.y());

            qreal width = right - left;
            qreal height = bottom - top;

            // 创建临时图像并绘制圆角矩形
            tempImage = QImage(width + borderWidth * 2, height + borderWidth * 2, QImage::Format_ARGB32);
            tempImage.fill(Qt::transparent);
            QPainter painter(&tempImage);

            QPen pen = QPen(foregroundColor, borderWidth);
            pen.setStyle(Qt::SolidLine);
            painter.setPen(pen);

            // 设置画刷为背景颜色，用于填充矩形
            painter.setBrush(backgroundColor);

            painter.drawRoundedRect(borderWidth / 2, borderWidth / 2, width, height, 10, 10);

            // 将临时图像绘制到原始图像上，相对于 startPoint 的位置
            QPainter oriPainter(&originalImage);
            oriPainter.drawImage(left, top, tempImage);

            //update();
        }
        else if (mouse == 3)
        {
            backup = originalImage;
            addimage();
        }
        qDebug() << "画圆角矩形";
    }
    void QCustomImage::painting_diamond(QGraphicsSceneMouseEvent *event, int mouse)
    {
        static QPointF startPoint;
        static QImage tempImage;

        if (mouse == 1)
        {
            startPoint = event->pos()/image_factor;
            backup = originalImage;
        }
        else if (mouse == 2)
        {
            QPointF endPoint = event->pos()/image_factor;
            originalImage = backup;

            // 计算矩形范围
            qreal left = qMin(startPoint.x(), endPoint.x());
            qreal top = qMin(startPoint.y(), endPoint.y());
            qreal right = qMax(startPoint.x(), endPoint.x());
            qreal bottom = qMax(startPoint.y(), endPoint.y());

            qreal width = right - left;
            qreal height = bottom - top;

            // 创建临时图像并绘制菱形
            tempImage = QImage(width + borderWidth * 2, height + borderWidth * 2, QImage::Format_ARGB32);
            tempImage.fill(Qt::transparent);
            QPainter painter(&tempImage);

            QPen pen = QPen(foregroundColor, borderWidth);
            pen.setStyle(Qt::SolidLine);
            painter.setPen(pen);

            // 设置画刷为背景颜色，用于填充菱形
            painter.setBrush(backgroundColor);

            QPointF diamondPoints[4];
            diamondPoints[0] = QPointF(width / 2 + borderWidth / 2, borderWidth / 2);
            diamondPoints[1] = QPointF(width + borderWidth / 2, height / 2 + borderWidth / 2);
            diamondPoints[2] = QPointF(width / 2 + borderWidth / 2, height + borderWidth / 2);
            diamondPoints[3] = QPointF(borderWidth / 2, height / 2 + borderWidth / 2);

            painter.drawPolygon(diamondPoints, 4);

            // 将临时图像绘制到原始图像上，相对于 startPoint 的位置
            QPainter oriPainter(&originalImage);
            oriPainter.drawImage(left, top, tempImage);

            //update();
        }
        else if (mouse == 3)
        {
            backup = originalImage;
            addimage();
        }
        qDebug() << "画菱形";
    }
    void QCustomImage::painting_hexagon(QGraphicsSceneMouseEvent *event, int mouse)
    {
        static QPointF startPoint;
        static QImage tempImage;

        if (mouse == 1)
        {
            startPoint = event->pos()/image_factor;
            backup = originalImage;
        }
        else if (mouse == 2)
        {
            QPointF endPoint = event->pos()/image_factor;
            originalImage = backup;

            // 计算矩形范围
            qreal left = qMin(startPoint.x(), endPoint.x());
            qreal top = qMin(startPoint.y(), endPoint.y());
            qreal right = qMax(startPoint.x(), endPoint.x());
            qreal bottom = qMax(startPoint.y(), endPoint.y());

            qreal width = right - left;
            qreal height = bottom - top;
            qreal sideLength = qMin(width, height);

            // 创建临时图像并绘制六边形
            tempImage = QImage(sideLength + borderWidth * 2, sideLength + borderWidth * 2, QImage::Format_ARGB32);
            tempImage.fill(Qt::transparent);
            QPainter painter(&tempImage);

            QPen pen = QPen(foregroundColor, borderWidth);
            pen.setStyle(Qt::SolidLine);
            painter.setPen(pen);

            // 设置画刷为背景颜色，用于填充六边形
            painter.setBrush(backgroundColor);

            qreal radius = sideLength / 2;
            qreal centerX = radius + borderWidth / 2;
            qreal centerY = radius + borderWidth / 2;
            QPointF hexagonPoints[6];
            qreal angleStep = (2 * M_PI) / 6;
            for (int i = 0; i < 6; ++i)
            {
                qreal angle = i * angleStep;
                qreal x = centerX + radius * qCos(angle);
                qreal y = centerY + radius * qSin(angle);
                QPointF point(x, y);
                if (i == 0)
                    hexagonPoints[0] = point;
                else if (i == 1)
                    hexagonPoints[1] = point;
                else if (i == 2)
                    hexagonPoints[2] = point;
                else if (i == 3)
                    hexagonPoints[3] = point;
                else if (i == 4)
                    hexagonPoints[4] = point;
                else if (i == 5)
                    hexagonPoints[5] = point;
            }

            painter.drawPolygon(hexagonPoints, 6);

            // 将临时图像绘制到原始图像上，相对于 startPoint 的位置
            QPainter oriPainter(&originalImage);
            oriPainter.drawImage(left, top, tempImage);

            //update();
        }
        else if (mouse == 3)
        {
            backup = originalImage;
            addimage();
        }
        qDebug() << "画六边形";
    }
    void QCustomImage::painting_four_pointed_star(QGraphicsSceneMouseEvent *event, int mouse)
    {
        static QPointF startPoint;
        static QImage tempImage;

        if (mouse == 1)
        {
            startPoint = event->pos()/image_factor;
            backup = originalImage;
        }
        else if (mouse == 2)
        {
            QPointF endPoint = event->pos()/image_factor;
            originalImage = backup;

            // 计算矩形范围
            qreal left = qMin(startPoint.x(), endPoint.x());
            qreal top = qMin(startPoint.y(), endPoint.y());
            qreal right = qMax(startPoint.x(), endPoint.x());
            qreal bottom = qMax(startPoint.y(), endPoint.y());

            qreal width = right - left;
            qreal height = bottom - top;

            // 创建临时图像并绘制四角星
            tempImage = QImage(width + borderWidth * 2, height + borderWidth * 2, QImage::Format_ARGB32);
            tempImage.fill(Qt::transparent);
            QPainter painter(&tempImage);

            QPen pen = QPen(foregroundColor, borderWidth);
            pen.setStyle(Qt::SolidLine);
            painter.setPen(pen);

            // 设置画刷为背景颜色，用于填充四角星
            painter.setBrush(backgroundColor);

            // 将角度转换为弧度
            double degrees = 15.0;
            double radians = degrees * M_PI / 180.0;
            double tan15 = tan(radians);
            //double cot15 = 1.0 / tan15;

            QPointF starPoints[8];
            starPoints[0] = QPointF(width / 2 + borderWidth / 2, borderWidth / 2);
            starPoints[1] = QPointF(width/2+width *1/2*tan15 + borderWidth / 2, height*1/2-height*1/2*tan15 + borderWidth / 2);
            starPoints[2] = QPointF(width + borderWidth / 2, height / 2 + borderWidth / 2);
            starPoints[3] = QPointF(width/2+width*1/2*tan15 + borderWidth / 2, height/2+height*1/2*tan15 + borderWidth / 2);
            starPoints[4] = QPointF(width / 2 + borderWidth / 2, height + borderWidth / 2);
            starPoints[5] = QPointF(width/2-width*1/2*tan15 + borderWidth / 2, height/2+height*1/2*tan15 + borderWidth / 2);
            starPoints[6] = QPointF(borderWidth / 2, height / 2 + borderWidth / 2);
            starPoints[7] = QPointF(width/2-width*1/2*tan15 + borderWidth / 2, height/2-height*1/2*tan15 + borderWidth / 2);

            painter.drawPolygon(starPoints, 8);

            // 将临时图像绘制到原始图像上，相对于 startPoint 的位置
            QPainter oriPainter(&originalImage);
            oriPainter.drawImage(left, top, tempImage);

            //update();
        }
        else if (mouse == 3)
        {
            backup = originalImage;
            addimage();
        }
        qDebug() << "画四角星";
    }
    void QCustomImage::painting_five_pointed_star(QGraphicsSceneMouseEvent *event, int mouse)
    {
        static QPointF startPoint;
        static QImage tempImage;

        if (mouse == 1)
        {
            startPoint = event->pos()/image_factor;
            backup = originalImage;
        }
        else if (mouse == 2)
        {
            QPointF endPoint = event->pos()/image_factor;
            originalImage = backup;

            // 计算矩形范围
            qreal left = qMin(startPoint.x(), endPoint.x());
            qreal top = qMin(startPoint.y(), endPoint.y());
            qreal right = qMax(startPoint.x(), endPoint.x());
            qreal bottom = qMax(startPoint.y(), endPoint.y());

            qreal width = right - left;
            qreal height = bottom - top;

            // 创建临时图像并绘制五角星
            tempImage = QImage(width + borderWidth * 2, height + borderWidth * 2, QImage::Format_ARGB32);
            tempImage.fill(Qt::transparent);
            QPainter painter(&tempImage);

            QPen pen = QPen(foregroundColor, borderWidth);
            pen.setStyle(Qt::SolidLine);
            painter.setPen(pen);

            // 设置画刷为背景颜色，用于填充五角星
            painter.setBrush(backgroundColor);

            qreal radius = qMin(width, height) / 2;
            qreal centerX = radius + borderWidth / 2;
            qreal centerY = radius + borderWidth / 2;

            QPointF starPoints[10]; // 声明 starPoints 数组

            qreal angleStep = (2 * M_PI) / 5;
            for (int i = 0; i < 5; ++i)
            {
                qreal angle = i * angleStep;
                qreal x = centerX + radius * qCos(angle);
                qreal y = centerY + radius * qSin(angle);
                QPointF outerPoint(x, y);

                // 计算内点位置
                qreal innerRadius = radius * 0.382;
                qreal innerAngle = angle + angleStep / 2;
                qreal innerX = centerX + innerRadius * qCos(innerAngle);
                qreal innerY = centerY + innerRadius * qSin(innerAngle);
                QPointF innerPoint(innerX, innerY);

                if (i == 0)
                {
                    starPoints[0] = outerPoint;
                    starPoints[1] = innerPoint;
                }
                else
                {
                    starPoints[(i * 2)] = outerPoint;
                    starPoints[(i * 2) + 1] = innerPoint;
                }
            }

            painter.drawPolygon(starPoints, 10);

            // 将临时图像绘制到原始图像上，相对于 startPoint 的位置
            QPainter oriPainter(&originalImage);
            oriPainter.drawImage(left, top, tempImage);

            //update();
        }
        else if (mouse == 3)
        {
            backup = originalImage;
            addimage();
        }
        qDebug() << "画五角星";
    }
    void QCustomImage::painting_six_pointed_star(QGraphicsSceneMouseEvent *event, int mouse)
    {
        static QPointF startPoint;
        static QImage tempImage;

        if (mouse == 1)
        {
            startPoint = event->pos()/image_factor;
            backup = originalImage;
        }
        else if (mouse == 2)
        {
            QPointF endPoint = event->pos()/image_factor;
            originalImage = backup;

            // 计算矩形范围
            qreal left = qMin(startPoint.x(), endPoint.x());
            qreal top = qMin(startPoint.y(), endPoint.y());
            qreal right = qMax(startPoint.x(), endPoint.x());
            qreal bottom = qMax(startPoint.y(), endPoint.y());

            qreal width = right - left;
            qreal height = bottom - top;

            // 创建临时图像并绘制六角星
            tempImage = QImage(width + borderWidth * 2, height + borderWidth * 2, QImage::Format_ARGB32);
            tempImage.fill(Qt::transparent);
            QPainter painter(&tempImage);

            QPen pen = QPen(foregroundColor, borderWidth);
            pen.setStyle(Qt::SolidLine);
            painter.setPen(pen);

            // 设置画刷为背景颜色，用于填充六角星
            painter.setBrush(backgroundColor);

            qreal radius = qMin(width, height) / 2;
            qreal centerX = radius + borderWidth / 2;
            qreal centerY = radius + borderWidth / 2;

            QPointF starPoints[12]; // 声明 starPoints 数组

            qreal angleStep = (2 * M_PI) / 6;
            for (int i = 0; i < 6; ++i)
            {
                qreal angle = i * angleStep;
                qreal x = centerX + radius * qCos(angle);
                qreal y = centerY + radius * qSin(angle);
                QPointF outerPoint(x, y);

                // 计算内点位置
                qreal innerRadius = radius * 0.5;
                qreal innerAngle = angle + angleStep / 2;
                qreal innerX = centerX + innerRadius * qCos(innerAngle);
                qreal innerY = centerY + innerRadius * qSin(innerAngle);
                QPointF innerPoint(innerX, innerY);

                if (i == 0)
                {
                    starPoints[0] = outerPoint;
                    starPoints[1] = innerPoint;
                }
                else
                {
                    starPoints[(i * 2)] = outerPoint;
                    starPoints[(i * 2) + 1] = innerPoint;
                }
            }

            painter.drawPolygon(starPoints, 12);

            // 将临时图像绘制到原始图像上，相对于 startPoint 的位置
            QPainter oriPainter(&originalImage);
            oriPainter.drawImage(left, top, tempImage);

            //update();
        }
        else if (mouse == 3)
        {
            backup = originalImage;
            addimage();
        }
        qDebug() << "画六角星";
    }
    /*
    void painting_heart(QGraphicsSceneMouseEvent *event, int mouse)
    {
        static QPointF startPoint;
        static QImage tempImage;

        if (mouse == 1)
        {
            startPoint = event->pos() / image_factor;
            backup = originalImage;
        }
        else if (mouse == 2)
        {
            QPointF endPoint = event->pos() / image_factor;
            originalImage = backup;

            // 计算矩形范围
            qreal left = qMin(startPoint.x(), endPoint.x());
            qreal top = qMin(startPoint.y(), endPoint.y());
            qreal right = qMax(startPoint.x(), endPoint.x());
            qreal bottom = qMax(startPoint.y(), endPoint.y());

            qreal width = right - left;
            qreal height = bottom - top;

            // 创建临时图像并绘制心形
            tempImage = QImage(width + borderWidth * 2, height + borderWidth * 2, QImage::Format_ARGB32);
            tempImage.fill(Qt::transparent);
            QPainter painter(&tempImage);

            // 启用抗锯齿
            painter.setRenderHint(QPainter::Antialiasing);

            QPen pen = QPen(foregroundColor, borderWidth);
            pen.setStyle(Qt::SolidLine);
            painter.setPen(pen);

            // 设置画刷为背景颜色，用于填充心形
            painter.setBrush(backgroundColor);

            // 计算心形中心点和大小
            qreal centerX = width / 2 + borderWidth;
            qreal centerY = height / 2 + borderWidth;
            qreal size = qMin(width, height) / 4;

            QPainterPath heartPath;
            heartPath.moveTo(centerX, centerY +size); // 心形底部
            // 微调左侧贝塞尔曲线控制点，使心形更圆润
            heartPath.cubicTo(centerX - size * 0.5, centerY - size * 0.866, centerX - size * 0.5, centerY + size * 0.866, centerX, centerY);
            // 微调右侧贝塞尔曲线控制点
            heartPath.cubicTo(centerX + size * 0.5, centerY + size * 0.866, centerX + size * 0.5, centerY - size * 0.866, centerX, centerY + size);
            heartPath.closeSubpath();

            // 绘制心形
            painter.drawPath(heartPath);

            // 将临时图像绘制到原始图像上，相对于 startPoint 的位置
            QPainter oriPainter(&originalImage);
            oriPainter.drawImage(left, top, tempImage);

            update();
        }
        else if (mouse == 3)
        {
            backup = originalImage;
        }
        qDebug() << "画心形";
    }
*/
    void QCustomImage::painting_lightning(QGraphicsSceneMouseEvent *event, int mouse)
    {
        static QPointF startPoint;
        static QImage tempImage;

        if (mouse == 1)
        {
            startPoint = event->pos()/image_factor;
            backup = originalImage;
        }
        else if (mouse == 2)
        {
            QPointF endPoint = event->pos()/image_factor;
            originalImage = backup;

            // 计算矩形范围
            qreal left = qMin(startPoint.x(), endPoint.x());
            qreal top = qMin(startPoint.y(), endPoint.y());
            qreal right = qMax(startPoint.x(), endPoint.x());
            qreal bottom = qMax(startPoint.y(), endPoint.y());

            qreal width = right - left;
            qreal height = bottom - top;

            // 创建临时图像并绘制闪电
            tempImage = QImage(width + borderWidth * 2, height + borderWidth * 2, QImage::Format_ARGB32);
            tempImage.fill(Qt::transparent);
            QPainter painter(&tempImage);

            QPen pen = QPen(foregroundColor, borderWidth);
            pen.setStyle(Qt::SolidLine);
            painter.setPen(pen);

            // 设置画刷为背景颜色，用于填充闪电
            painter.setBrush(backgroundColor);

            QPointF lightningPoints[6];
            lightningPoints[0] = QPointF(width*216/320 + borderWidth / 2, borderWidth / 2);
            lightningPoints[1] = QPointF(width *180/320+ borderWidth / 2, height*130/320 + borderWidth / 2);
            lightningPoints[2] = QPointF(width * 270/320 + borderWidth / 2, height*150/320 + borderWidth / 2);
            lightningPoints[3] = QPointF(width * 100/320 + borderWidth / 2, height + borderWidth / 2);
            lightningPoints[4] = QPointF(width *130/320+ borderWidth / 2, height * 190/320 + borderWidth / 2);
            lightningPoints[5] = QPointF(width*40/320 + borderWidth / 2, height *170/320 + borderWidth / 2);

            painter.drawPolygon(lightningPoints, 6);

            // 将临时图像绘制到原始图像上，相对于 startPoint 的位置
            QPainter oriPainter(&originalImage);
            oriPainter.drawImage(left, top, tempImage);

            //update();
        }
        else if (mouse == 3)
        {
            backup = originalImage;
            addimage();
        }
        qDebug() << "画闪电";
    }
    void QCustomImage::painting_left(QGraphicsSceneMouseEvent *event, int mouse)
    {
        static QPointF startPoint;
        static QImage tempImage;

        if (mouse == 1)
        {
            startPoint = event->pos()/image_factor;
            backup = originalImage;
        }
        else if (mouse == 2)
        {
            QPointF endPoint = event->pos()/image_factor;
            originalImage = backup;

            // 计算矩形范围
            qreal left = qMin(startPoint.x(), endPoint.x());
            qreal top = qMin(startPoint.y(), endPoint.y());
            qreal right = qMax(startPoint.x(), endPoint.x());
            qreal bottom = qMax(startPoint.y(), endPoint.y());

            qreal width = right - left;
            qreal height = bottom - top;

            // 创建临时图像并绘制左箭头
            tempImage = QImage(width + borderWidth * 2, height + borderWidth * 2, QImage::Format_ARGB32);
            tempImage.fill(Qt::transparent);
            QPainter painter(&tempImage);

            QPen pen = QPen(foregroundColor, borderWidth);
            pen.setStyle(Qt::SolidLine);
            painter.setPen(pen);
            // 设置画刷为背景颜色，用于填充箭头
            painter.setBrush(backgroundColor);

            QPointF leftArrowPoints[7];
            leftArrowPoints[0] = QPointF(width+borderWidth/2, height*90/320+borderWidth / 2);
            leftArrowPoints[1] = QPointF(width *160/320+ borderWidth / 2, height*90/320+borderWidth / 2);
            leftArrowPoints[2] = QPointF(width *160/320+ borderWidth / 2,borderWidth / 2);
            leftArrowPoints[3] = QPointF( borderWidth / 2, height/2 + borderWidth / 2);
            leftArrowPoints[4] = QPointF(width*160/320 + borderWidth / 2, height + borderWidth / 2);
            leftArrowPoints[5] = QPointF(width *160/320 + borderWidth / 2, height *240/320 + borderWidth / 2);
            leftArrowPoints[6] = QPointF(width+borderWidth / 2, height*240/320+borderWidth / 2);

            painter.drawPolygon(leftArrowPoints, 7);

            // 将临时图像绘制到原始图像上，相对于 startPoint 的位置
            QPainter oriPainter(&originalImage);
            oriPainter.drawImage(left, top, tempImage);

            //update();
        }
        else if (mouse == 3)
        {
            backup = originalImage;
            addimage();
        }
        qDebug() << "画左箭头";
    }
    void QCustomImage::painting_right(QGraphicsSceneMouseEvent *event, int mouse)
    {
        static QPointF startPoint;
        static QImage tempImage;

        if (mouse == 1)
        {
            startPoint = event->pos()/image_factor;
            backup = originalImage;
        }
        else if (mouse == 2)
        {
            QPointF endPoint = event->pos()/image_factor;
            originalImage = backup;

            // 计算矩形范围
            qreal left = qMin(startPoint.x(), endPoint.x());
            qreal top = qMin(startPoint.y(), endPoint.y());
            qreal right = qMax(startPoint.x(), endPoint.x());
            qreal bottom = qMax(startPoint.y(), endPoint.y());

            qreal width = right - left;
            qreal height = bottom - top;

            // 创建临时图像并绘制右箭头
            tempImage = QImage(width + borderWidth * 2, height + borderWidth * 2, QImage::Format_ARGB32);
            tempImage.fill(Qt::transparent);
            QPainter painter(&tempImage);

            QPen pen = QPen(foregroundColor, borderWidth);
            pen.setStyle(Qt::SolidLine);
            painter.setPen(pen);
            // 设置画刷为背景颜色，用于填充箭头
            painter.setBrush(backgroundColor);

            QPointF rightArrowPoints[7];
            rightArrowPoints[0] = QPointF(borderWidth/2, height*90/320+borderWidth / 2);
            rightArrowPoints[1] = QPointF(width *160/320+ borderWidth / 2, height*90/320+borderWidth / 2);
            rightArrowPoints[2] = QPointF(width *160/320+ borderWidth / 2,borderWidth / 2);
            rightArrowPoints[3] = QPointF(width + borderWidth / 2, height/2 + borderWidth / 2);
            rightArrowPoints[4] = QPointF(width*160/320 + borderWidth / 2, height + borderWidth / 2);
            rightArrowPoints[5] = QPointF(width *160/320 + borderWidth / 2, height *240/320 + borderWidth / 2);
            rightArrowPoints[6] = QPointF(borderWidth / 2, height*240/320+borderWidth / 2);

            painter.drawPolygon(rightArrowPoints, 7);

            // 将临时图像绘制到原始图像上，相对于 startPoint 的位置
            QPainter oriPainter(&originalImage);
            oriPainter.drawImage(left, top, tempImage);

            //update();
        }
        else if (mouse == 3)
        {
            backup = originalImage;
            addimage();
        }
        qDebug() << "画右箭头";
    }
    void QCustomImage::painting_top(QGraphicsSceneMouseEvent *event, int mouse)
    {
        static QPointF startPoint;
        static QImage tempImage;

        if (mouse == 1)
        {
            startPoint = event->pos()/image_factor;
            backup = originalImage;
        }
        else if (mouse == 2)
        {
            QPointF endPoint = event->pos()/image_factor;
            originalImage = backup;

            // 计算矩形范围
            qreal left = qMin(startPoint.x(), endPoint.x());
            qreal top = qMin(startPoint.y(), endPoint.y());
            qreal right = qMax(startPoint.x(), endPoint.x());
            qreal bottom = qMax(startPoint.y(), endPoint.y());

            qreal width = right - left;
            qreal height = bottom - top;

            // 创建临时图像并绘制上箭头
            tempImage = QImage(width + borderWidth * 2, height + borderWidth * 2, QImage::Format_ARGB32);
            tempImage.fill(Qt::transparent);
            QPainter painter(&tempImage);

            QPen pen = QPen(foregroundColor, borderWidth);
            pen.setStyle(Qt::SolidLine);
            painter.setPen(pen);

            // 设置画刷为背景颜色，用于填充箭头
            painter.setBrush(backgroundColor);

            QPointF topArrowPoints[7];
            topArrowPoints[0] = QPointF(width / 2 + borderWidth / 2, borderWidth / 2);
            topArrowPoints[1] = QPointF(width + borderWidth / 2, height / 2+ borderWidth / 2);
            topArrowPoints[2] = QPointF(width * 3 / 4 + borderWidth / 2, height / 2 + borderWidth / 2);
            topArrowPoints[3] = QPointF(width * 3 / 4 + borderWidth / 2, height + borderWidth / 2);
            topArrowPoints[4] = QPointF(width*1/4 + borderWidth / 2, height+ borderWidth / 2);
            topArrowPoints[5] = QPointF(width*1/4+borderWidth / 2, height * 1/2+ borderWidth / 2);
            topArrowPoints[6] = QPointF(borderWidth / 2, height / 2 + borderWidth / 2);

            painter.drawPolygon(topArrowPoints, 7);

            // 将临时图像绘制到原始图像上，相对于 startPoint 的位置
            QPainter oriPainter(&originalImage);
            oriPainter.drawImage(left, top, tempImage);

            //update();
        }
        else if (mouse == 3)
        {
            backup = originalImage;
            addimage();
        }
        qDebug() << "画上箭头";
    }
    void QCustomImage::painting_bottom(QGraphicsSceneMouseEvent *event, int mouse)
    {
        static QPointF startPoint;
        static QImage tempImage;

        if (mouse == 1)
        {
            startPoint = event->pos()/image_factor;
            backup = originalImage;
        }
        else if (mouse == 2)
        {
            QPointF endPoint = event->pos()/image_factor;
            originalImage = backup;

            // 计算矩形范围
            qreal left = qMin(startPoint.x(), endPoint.x());
            qreal top = qMin(startPoint.y(), endPoint.y());
            qreal right = qMax(startPoint.x(), endPoint.x());
            qreal bottom = qMax(startPoint.y(), endPoint.y());

            qreal width = right - left;
            qreal height = bottom - top;

            // 创建临时图像并绘制下箭头
            tempImage = QImage(width + borderWidth * 2, height + borderWidth * 2, QImage::Format_ARGB32);
            tempImage.fill(Qt::transparent);
            QPainter painter(&tempImage);

            QPen pen = QPen(foregroundColor, borderWidth);
            pen.setStyle(Qt::SolidLine);
            painter.setPen(pen);

            // 设置画刷为背景颜色，用于填充箭头
            painter.setBrush(backgroundColor);

            QPointF bottomArrowPoints[7];
            bottomArrowPoints[0] = QPointF(width / 2 + borderWidth / 2,height+ borderWidth / 2);
            bottomArrowPoints[1] = QPointF(width + borderWidth / 2, height / 2+ borderWidth / 2);
            bottomArrowPoints[2] = QPointF(width * 3 / 4 + borderWidth / 2, height / 2 + borderWidth / 2);
            bottomArrowPoints[3] = QPointF(width * 3 / 4 + borderWidth / 2,  borderWidth / 2);
            bottomArrowPoints[4] = QPointF(width*1/4 + borderWidth / 2,  borderWidth / 2);
            bottomArrowPoints[5] = QPointF(width*1/4+borderWidth / 2, height * 1/2+ borderWidth / 2);
            bottomArrowPoints[6] = QPointF(borderWidth / 2, height / 2 + borderWidth / 2);

            painter.drawPolygon(bottomArrowPoints, 7);

            // 将临时图像绘制到原始图像上，相对于 startPoint 的位置
            QPainter oriPainter(&originalImage);
            oriPainter.drawImage(left, top, tempImage);

            //update();
        }
        else if (mouse == 3)
        {
            backup = originalImage;
            addimage();
        }
        qDebug() << "画下箭头";
    }
    void QCustomImage::painting_rounded_rectangle_annotation(QGraphicsSceneMouseEvent *event, int mouse)
    {
        static QPointF startPoint;
        static QImage tempImage;

        if (mouse == 1)
        {
            startPoint = event->pos()/image_factor;
            backup = originalImage;
        }
        else if (mouse == 2)
        {
            QPointF endPoint = event->pos()/image_factor;
            originalImage = backup;

            // 计算矩形范围
            qreal left = qMin(startPoint.x(), endPoint.x());
            qreal top = qMin(startPoint.y(), endPoint.y());
            qreal right = qMax(startPoint.x(), endPoint.x());
            qreal bottom = qMax(startPoint.y(), endPoint.y());

            qreal width = right - left;
            qreal height = bottom - top;

            // 创建临时图像并绘制圆角矩形注释
            tempImage = QImage(width + borderWidth * 2, height + borderWidth * 2, QImage::Format_ARGB32);
            tempImage.fill(Qt::transparent);
            QPainter painter(&tempImage);

            QPen pen = QPen(foregroundColor, borderWidth);
            pen.setStyle(Qt::SolidLine);
            painter.setPen(pen);

            // 设置画刷为背景颜色，用于填充圆角矩形
            painter.setBrush(backgroundColor);

            painter.drawRoundedRect(borderWidth / 2, borderWidth / 2, width, height * 3/4, 10, 10);

            // 绘制指向下方的第一个三角形
            QPointF firstTrianglePoints[3];
            firstTrianglePoints[0] = QPointF(width / 2-width/8+borderWidth/2, height * 3/4 + borderWidth/2);
            firstTrianglePoints[1] = QPointF(width / 2 + width /8+borderWidth/2, height * 3/4 + borderWidth/2);
            firstTrianglePoints[2] = QPointF(width / 2+borderWidth/2, height + borderWidth/2);

            painter.setBrush(backgroundColor);
            painter.drawPolygon(firstTrianglePoints, 3);

            // 绘制覆盖的第二个三角形
            QPointF secondTrianglePoints[3];
            secondTrianglePoints[0] = QPointF(width / 2 - width/8+borderWidth/2, height * 3 / 4-1);
            secondTrianglePoints[1] = QPointF(width / 2 + width /8+borderWidth/2, height * 3 / 4-1);
            secondTrianglePoints[2] = QPointF(width / 2+borderWidth/2, height-1);

            // 不设置边框，直接用背景色填充三角形
            painter.setPen(Qt::NoPen);
            painter.setBrush(backgroundColor);
            painter.drawPolygon(secondTrianglePoints, 3);

            // 将临时图像绘制到原始图像上，相对于 startPoint 的位置
            QPainter oriPainter(&originalImage);
            oriPainter.drawImage(left, top, tempImage);

            //update();
        }
        else if (mouse == 3)
        {
            backup = originalImage;
            addimage();
        }
        qDebug() << "画圆角矩形注释";
    }
    void QCustomImage::painting_cloud_annotation(QGraphicsSceneMouseEvent *event, int mouse)
    {
        static QPointF startPoint;
        static QImage tempImage;

        if (mouse == 1)
        {
            startPoint = event->pos()/image_factor;
            backup = originalImage;
        }
        else if (mouse == 2)
        {
            QPointF endPoint = event->pos()/image_factor;
            originalImage = backup;

            // 计算矩形范围
            qreal left = qMin(startPoint.x(), endPoint.x());
            qreal top = qMin(startPoint.y(), endPoint.y());
            qreal right = qMax(startPoint.x(), endPoint.x());
            qreal bottom = qMax(startPoint.y(), endPoint.y());

            qreal width = right - left;
            qreal height = bottom - top;

            // 创建临时图像并绘制云注释（三个椭圆）
            tempImage = QImage(width + borderWidth * 2, height + borderWidth * 2, QImage::Format_ARGB32);
            tempImage.fill(Qt::transparent);
            QPainter painter(&tempImage);

            QPen pen = QPen(foregroundColor, borderWidth);
            pen.setStyle(Qt::SolidLine);
            painter.setPen(pen);

            // 设置画刷为背景颜色，用于填充椭圆
            painter.setBrush(backgroundColor);

            // 最小椭圆在左下角
            qreal smallEllipseWidth = width / 15;
            qreal smallEllipseHeight = height / 10;
            painter.drawEllipse(width/10+borderWidth/2+smallEllipseWidth, height*8/9 - borderWidth-smallEllipseHeight, smallEllipseWidth, smallEllipseHeight);

            // 中等椭圆在最小椭圆左上
            qreal mediumEllipseWidth = width / 8;
            qreal mediumEllipseHeight = height / 6;
            painter.drawEllipse(width/8+borderWidth/2+smallEllipseWidth, height*7/9 - borderWidth-smallEllipseHeight, mediumEllipseWidth, mediumEllipseHeight);

            // 最大椭圆在正中间
            qreal largeEllipseWidth = width / 2;
            qreal largeEllipseHeight = height / 2;
            painter.drawEllipse(width / 2 - largeEllipseWidth / 2 + borderWidth, height / 2 - largeEllipseHeight / 2 + borderWidth, largeEllipseWidth, largeEllipseHeight);

            // 将临时图像绘制到原始图像上，相对于 startPoint 的位置
            QPainter oriPainter(&originalImage);
            oriPainter.drawImage(left, top, tempImage);

            // update();
        }
        else if (mouse == 3)
        {
            backup = originalImage;
            addimage();
        }
        qDebug() << "画云注释";
    }
    void  QCustomImage::printing_circle_annotation(QGraphicsSceneMouseEvent *event, int mouse)
    {
        static QPointF startPoint;
        static QImage tempImage;

        if (mouse == 1)
        {
            startPoint = event->pos()/image_factor;
            backup = originalImage;
        }
        else if (mouse == 2)
        {
            QPointF endPoint = event->pos()/image_factor;
            originalImage = backup;

            // 计算矩形范围
            qreal left = qMin(startPoint.x(), endPoint.x());
            qreal top = qMin(startPoint.y(), endPoint.y());
            qreal right = qMax(startPoint.x(), endPoint.x());
            qreal bottom = qMax(startPoint.y(), endPoint.y());

            qreal width = right - left;
            qreal height = bottom - top;

            // 创建临时图像并绘制圆形注释
            tempImage = QImage(width + borderWidth * 2, height + borderWidth * 2, QImage::Format_ARGB32);
            tempImage.fill(Qt::transparent);
            QPainter painter(&tempImage);

            QPen pen = QPen(foregroundColor, borderWidth);
            pen.setStyle(Qt::SolidLine);
            painter.setPen(pen);

            // 设置画刷为背景颜色，用于填充圆形
            painter.setBrush(backgroundColor);

            qreal circleRadius = qMin(width, height) / 3;
            painter.drawEllipse(width / 2 - circleRadius + borderWidth, height / 2 - circleRadius + borderWidth, circleRadius * 2, circleRadius * 2);

            // 计算三角形的尺寸，确保上面两个角在圆内，第三个角在圆外
            qreal triangleHeight = circleRadius * 0.6;
            qreal triangleBase = triangleHeight * 2;
            QPointF firstTrianglePoints[3];
            firstTrianglePoints[0] = QPointF(width / 2 - triangleBase / 2/2 + borderWidth / 2, height / 2 + circleRadius - triangleHeight / 2/2 + borderWidth / 2);
            firstTrianglePoints[1] = QPointF(width / 2 + triangleBase / 2/2 + borderWidth / 2, height / 2 + circleRadius - triangleHeight / 2/2 + borderWidth / 2);
            firstTrianglePoints[2] = QPointF(width / 2 + borderWidth / 2, height*45/100 + circleRadius + triangleHeight + borderWidth / 2);

            painter.setBrush(backgroundColor);
            painter.drawPolygon(firstTrianglePoints, 3);

            // 在圆内画一个稍小的无边框圆，覆盖第一个圆的填充部分
            painter.setPen(Qt::NoPen);
            painter.setBrush(backgroundColor);
            painter.drawEllipse(width / 2 - circleRadius + borderWidth*2, height / 2 - circleRadius + borderWidth*2*1.3, circleRadius * 2-borderWidth*2-1, circleRadius * 2-borderWidth*2-1);

            // 将临时图像绘制到原始图像上，相对于 startPoint 的位置
            QPainter oriPainter(&originalImage);
            oriPainter.drawImage(left, top, tempImage);

            //update();
        }
        else if (mouse == 3)
        {
            backup = originalImage;
            addimage();
        }
        qDebug() << "画圆形注释";
    }
    void QCustomImage::size()
    {
        QWidget *dialogParent = nullptr;
        if (scene() && !scene()->views().isEmpty())
            dialogParent = scene()->views().constFirst()->window();

        size_Dialog dialog(dialogParent);
        dialog.setWindowModality(dialogParent ? Qt::WindowModal : Qt::ApplicationModal);
        dialog.setpixel_x(width);
        dialog.setpixel_y(height);

        if (dialog.exec() == QDialog::Accepted) {
            if (dialog.getstate() == true) {
                // 根据百分比计算新的尺寸
                width = static_cast<int>(static_cast<double>(dialog.getpercentage_x()) / 100 * width);
                height = static_cast<int>(static_cast<double>(dialog.getpercentage_y()) / 100 * height);
                qDebug() << "比率" << width;
                qDebug() << "比率" << height;
            }
            else {
                // 获取用户输入的像素尺寸
                width = dialog.getpixel_x();
                height = dialog.getpixel_y();
                qDebug() << "像素" << width;
                qDebug() << "像素" << height;
            }

            // 缩放原始图像，注意这里可能需要考虑是否要保留原始图像的备份
            originalImage = originalImage.scaled(width, height, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
            // 根据可能存在的image_factor缩放image，这里不清楚image_factor的来源和作用，如果有问题需要进一步检查
            image = image.scaled(width * image_factor, height * image_factor, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
            addimage();
            rect.setSize(QSizeF(width, height));
            emit refresh_signals();
        }
    }

    void QCustomImage::color_extractor(QGraphicsSceneMouseEvent *event, int mouse) {
        if (mouse == 1||mouse==2) {
            QPointF color_lacotion = event->pos();

            // 确保坐标在图像范围内
            if (color_lacotion.x() >= 0 && color_lacotion.x() < originalImage.width()*image_factor &&
                color_lacotion.y() >= 0 && color_lacotion.y() < originalImage.height()*image_factor) {
                QColor color = originalImage.pixel(color_lacotion.rx(), color_lacotion.ry());
                qDebug() << "颜色值：" << color.red() << color.green() << color.blue();
                emit change_color_signals(color);
            } else {
                qDebug() << "点击位置超出图像范围";
            }
        }
    }
    void QCustomImage::my_erase(QGraphicsSceneMouseEvent *event, int mouse)
    {

        if(mouse==2||mouse==1)
        {
            QPointF startPoint, endPoint;
            startPoint = event->lastScenePos();
            endPoint = event->scenePos();
            erase_location=startPoint;
            // 获取当前图像和原始图像的尺寸
            QSize currentSize = image.size();
            QSize originalSize = originalImage.size();

            // 计算当前图像和原始图像的中心点坐标
            QPointF currentCenter(currentSize.width() / 2.0, currentSize.height() / 2.0);
            QPointF originalCenter(originalSize.width() / 2.0, originalSize.height() / 2.0);

            // 计算鼠标移动起始位置距离当前图像中心点的距离
            QPointF startDistanceToCurrentCenter = startPoint - currentCenter;
            // 将距离除以 image_factor
            QPointF startAdjustedDistance(startDistanceToCurrentCenter.x() / image_factor, startDistanceToCurrentCenter.y() / image_factor);
            // 计算真实起始坐标，即减去原始图像中心点坐标
            QPointF realStartPoint = startAdjustedDistance + originalCenter;

            // 计算鼠标移动结束位置距离当前图像中心点的距离
            QPointF endDistanceToCurrentCenter = endPoint - currentCenter;
            // 将距离除以 image_factor
            QPointF endAdjustedDistance(endDistanceToCurrentCenter.x() / image_factor, endDistanceToCurrentCenter.y() / image_factor);
            // 计算真实结束坐标，即减去原始图像中心点坐标
            QPointF realEndPoint = endAdjustedDistance + originalCenter;

            // 涂改笔画累积到掩码，不直接破坏 originalImage，供松开后用 LaMa 修复。
            if (eraseMask.isNull() || eraseMask.size() != originalImage.size()) {
                eraseMask = QImage(originalImage.size(), QImage::Format_ARGB32);
                eraseMask.fill(Qt::transparent);
            }
            QPainter maskPainter(&eraseMask);
            maskPainter.setPen(QPen(QColor(255, 255, 255),
                                    qMax<qreal>(1.0, borderWidth / image_factor),
                                    Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            maskPainter.drawLine(realStartPoint, realEndPoint);
            eraseMaskHasContent = true;
            update();
        }
        else if(mouse==3)
        {
            // 松开：在后台线程执行 LaMa 修复，避免阻塞 UI
            if (eraseMaskHasContent && !eraseMask.isNull() && !eraseRunning) {
                const QImage imgSnapshot = originalImage;
                const QImage maskSnapshot = eraseMask;
                const QString modelPath = QCoreApplication::applicationDirPath() + QStringLiteral("/models/model.onnx");

                eraseRunning = true;
                setViewsCursor(Qt::WaitCursor);
                QFuture<QImage> future = QtConcurrent::run([imgSnapshot, maskSnapshot, modelPath]() -> QImage {
                    LamaInpainter &lama = LamaInpainter::instance();
                    if (!lama.isReady()) {
                        lama.loadModel(modelPath);
                    }
                    if (!lama.isReady()) {
                        return QImage();
                    }
                    return lama.inpaint(imgSnapshot, maskSnapshot);
                });
                eraseWatcher.setFuture(future);
            }
            eraseMask = QImage();
            eraseMaskHasContent = false;
        }
    }

    // 后台 inpaint 完成后在主线程回调：应用结果并恢复光标
    void QCustomImage::onEraseFinished()
    {
        eraseRunning = false;
        setViewsCursor(Qt::ArrowCursor);
        const QImage result = eraseWatcher.result();
        if (!result.isNull()) {
            originalImage = result;
            addimage();
            emit refresh_signals();
        }
        update();
    }

    // 设置所有关联视图的鼠标光标（处理中显示等待，完成后恢复）
    void QCustomImage::setViewsCursor(Qt::CursorShape cursorShape)
    {
        QGraphicsScene *s = scene();
        if (!s)
            return;
        const QList<QGraphicsView *> views = s->views();
        for (QGraphicsView *v : views) {
            if (v)
                v->setCursor(cursorShape);
        }
    }

    void QCustomImage::fill(QGraphicsSceneMouseEvent *event, int mouse)
    {
        if (mouse == 1||mouse==2)
        {
            QPointF colorLocation = event->pos()/ image_factor;
            QColor targetColor = originalImage.pixelColor(colorLocation.toPoint());

            // 使用QSet来避免重复访问像素点，替代QStack防止栈溢出
            QSet<QPoint> visitedPoints;
            QQueue<QPoint> queue;
            queue.enqueue(colorLocation.toPoint());

            while (!queue.isEmpty()) {
                QPoint point = queue.dequeue();
                int px = point.x();
                int py = point.y();

                if (visitedPoints.contains(point)) {
                    continue;
                }
                visitedPoints.insert(point);

                QRgb currentColor = originalImage.pixel(px, py);
                if (currentColor == targetColor.rgba()) {
                    originalImage.setPixel(px, py, backgroundColor.rgba());

                    // 检查并添加四个方向的合法点
                    if (px > 0 &&!visitedPoints.contains(QPoint(px - 1, py))) queue.enqueue(QPoint(px - 1, py));
                    if (px < originalImage.width()*image_factor - 1 &&!visitedPoints.contains(QPoint(px + 1, py))) queue.enqueue(QPoint(px + 1, py));
                    if (py > 0 &&!visitedPoints.contains(QPoint(px, py - 1))) queue.enqueue(QPoint(px, py - 1));
                    if (py < originalImage.height()*image_factor - 1 &&!visitedPoints.contains(QPoint(px, py + 1))) queue.enqueue(QPoint(px, py + 1));
                }
            }
        }
        else if(mouse==3)
        {
            addimage();
        }
    }
    void QCustomImage::crop(QGraphicsSceneMouseEvent *event,int mouse)
    {
        if(mouse==1)
        {
            QPointF k=event->pos();
            r.setTopLeft(QPoint(k.rx(),k.ry()));
        }
        else if(mouse == 2)
        {
            QPointF currentMousePos = event->pos();
            int newWidth = currentMousePos.x() - r.x();
            int newHeight = currentMousePos.y() - r.y();
            r.setWidth(newWidth);
            r.setHeight(newHeight);
        }
        else if(mouse == 3)
        {
            // 计算相交矩形
            QRect intersectionRect = r.intersected(QRect(0, 0, originalImage.width(), originalImage.height()));
            if (!intersectionRect.isNull())
            {
                QImage croppedImage = originalImage.copy(intersectionRect);
                originalImage = croppedImage;
                // 更新与图像相关的大小信息（这里假设存在相关变量来记录图像大小，如width和height）
                width = originalImage.width();
                height = originalImage.height();
                image=originalImage;
                //image = image.scaled(width, height, Qt::IgnoreAspectRatio, Qt::SmoothTransformation); // Update the image reference
                //doScaling(image_factor);
                r.setTopLeft(QPoint(1000, 1000));
                rect.setSize(QSizeF(width, height));
                r.setX(1000);
                r.setY(1000);
                //update();
                addimage();
                emit refresh_signals();
            }
        }
    }
    void QCustomImage::beginFreeSelect()
    {
        function1 = all_my_function::func_ai_free_select;
        r.setTopLeft(QPoint(1000, 1000));
        r.setWidth(0);
        r.setHeight(0);
        update();
    }
    void QCustomImage::ai_free_select(QGraphicsSceneMouseEvent *event, int mouse)
    {
        if (mouse == 1) {
            QPointF k = event->pos();
            r.setTopLeft(QPoint(k.rx(), k.ry()));
            r.setWidth(0);
            r.setHeight(0);
        } else if (mouse == 2) {
            QPointF currentMousePos = event->pos();
            r.setWidth(static_cast<int>(currentMousePos.x() - r.x()));
            r.setHeight(static_cast<int>(currentMousePos.y() - r.y()));
        } else if (mouse == 3) {
            QRect sceneRect = r.normalized();
            // 转换到原始图像坐标
            QRect region(qRound(sceneRect.x() / image_factor),
                         qRound(sceneRect.y() / image_factor),
                         qRound(sceneRect.width() / image_factor),
                         qRound(sceneRect.height() / image_factor));
            region = region.intersected(QRect(0, 0, originalImage.width(), originalImage.height()));
            r.setTopLeft(QPoint(1000, 1000));
            r.setWidth(0);
            r.setHeight(0);
            function1 = all_my_function::func_painting;
            update();
            if (!region.isEmpty())
                emit freeSelectFinished(region);
        }
    }
    void QCustomImage::text_tool(QGraphicsSceneMouseEvent *event, int mouse)
    {
        QPointF orig = event->pos() / image_factor;
        if (mouse == 1) {
            const qreal handleSize = 12.0 / image_factor; // 12 屏幕像素的手柄命中区域
            int hit = -1;
            // 1) 优先命中右下角缩放手柄（含手柄外侧），避免被当成点击空白而新建
            for (int i = textItems.size() - 1; i >= 0; --i) {
                if (textItems.at(i).hitHandle(orig, handleSize)) {
                    hit = i;
                    break;
                }
            }
            // 2) 命中已有文本框内部
            if (hit < 0) {
                for (int i = textItems.size() - 1; i >= 0; --i) {
                    if (textItems.at(i).contains(orig)) {
                        hit = i;
                        break;
                    }
                }
            }
            if (hit >= 0) {
                activeTextIndex = hit;
                textItems[activeTextIndex].handlePress(orig, handleSize);
            } else if (activeTextIndex >= 0) {
                // 3) 点击空白处：结束当前文本框的编辑，把文字烘焙（固化）到图像上
                bakeActiveTextItem();
                return;
            } else {
                // 4) 没有正在编辑的文本框时，才在空白处新建一个空文本框
                TextItem item(orig, textFont, textColor);
                item.setBackgroundColor(textBackgroundColor);
                item.setHasBackground(textHasBackground);
                textItems.append(item);
                activeTextIndex = textItems.size() - 1;
                textItems[activeTextIndex].handlePress(orig, handleSize);
            }
            setFocus(Qt::MouseFocusReason);
            // 重置输入法，避免上次输入残留的 preedit 状态影响本次输入
            if (QGuiApplication::inputMethod())
                QGuiApplication::inputMethod()->reset();
            // 让承载画布 QGraphicsView 获得键盘焦点，否则后续打字/回车收不到按键事件。
            if (scene()) {
                const QList<QGraphicsView *> views = scene()->views();
                for (QGraphicsView *v : views) {
                    if (v) {
                        v->setFocusPolicy(Qt::StrongFocus);
                        v->setFocus(Qt::MouseFocusReason);
                    }
                }
            }
            update();
        } else if (mouse == 2) {
            if (activeTextIndex >= 0 && activeTextIndex < textItems.size()) {
                if (textItems[activeTextIndex].handleMove(orig))
                    update();
            }
        } else if (mouse == 3) {
            // 释放鼠标，结束拖拽/缩放
            if (activeTextIndex >= 0 && activeTextIndex < textItems.size())
                textItems[activeTextIndex].handleRelease();
        }
    }
    void QCustomImage::setTextFont(const QFont &font)
    {
        textFont = font;
        if (activeTextIndex >= 0 && activeTextIndex < textItems.size())
            textItems[activeTextIndex].setFont(font);
        update();
    }
    void QCustomImage::setTextPixelSize(int size)
    {
        textFont.setPixelSize(size);
        if (activeTextIndex >= 0 && activeTextIndex < textItems.size()) {
            QFont f = textItems[activeTextIndex].font();
            f.setPixelSize(size);
            textItems[activeTextIndex].setFont(f);
        }
        update();
    }
    void QCustomImage::setTextColor(const QColor &color)
    {
        textColor = color;
        if (activeTextIndex >= 0 && activeTextIndex < textItems.size())
            textItems[activeTextIndex].setColor(color);
        update();
    }
    void QCustomImage::setTextBackgroundColor(const QColor &color)
    {
        textBackgroundColor = color;
        if (activeTextIndex >= 0 && activeTextIndex < textItems.size())
            textItems[activeTextIndex].setBackgroundColor(color);
        update();
    }
    void QCustomImage::setTextHasBackground(bool on)
    {
        textHasBackground = on;
        if (activeTextIndex >= 0 && activeTextIndex < textItems.size())
            textItems[activeTextIndex].setHasBackground(on);
        update();
    }
    void QCustomImage::bakeActiveTextItem()
    {
        if (activeTextIndex < 0 || activeTextIndex >= textItems.size())
            return;

        const TextItem item = textItems.at(activeTextIndex);
        textItems.removeAt(activeTextIndex);
        activeTextIndex = -1;

        // 空文本框直接丢弃，不烘焙
        if (!item.text().isEmpty()) {
            QPainter p(&originalImage);
            item.paintText(&p);
            p.end();
            // 重新缩放显示图，让烘焙后的文字立即显示
            const int scaledWidth = static_cast<int>(width * image_factor);
            const int scaledHeight = static_cast<int>(height * image_factor);
            image = originalImage.scaled(scaledWidth, scaledHeight,
                                         Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        }
        update();
    }
    void QCustomImage::setTextBold(bool bold)
    {
        textFont.setBold(bold);
        if (activeTextIndex >= 0 && activeTextIndex < textItems.size()) {
            QFont f = textItems[activeTextIndex].font();
            f.setBold(bold);
            textItems[activeTextIndex].setFont(f);
        }
        update();
    }
    void QCustomImage::setTextItalic(bool italic)
    {
        textFont.setItalic(italic);
        if (activeTextIndex >= 0 && activeTextIndex < textItems.size()) {
            QFont f = textItems[activeTextIndex].font();
            f.setItalic(italic);
            textItems[activeTextIndex].setFont(f);
        }
        update();
    }
    void QCustomImage::setTextUnderline(bool underline)
    {
        textFont.setUnderline(underline);
        if (activeTextIndex >= 0 && activeTextIndex < textItems.size()) {
            QFont f = textItems[activeTextIndex].font();
            f.setUnderline(underline);
            textItems[activeTextIndex].setFont(f);
        }
        update();
    }
    void QCustomImage::keyPressEvent(QKeyEvent *event)
    {
        if (function1 != all_my_function::func_text) {
            QGraphicsObject::keyPressEvent(event);
            return;
        }
        if (event->key() == Qt::Key_Escape) {
            activeTextIndex = -1;
            update();
            return;
        }
        if (activeTextIndex < 0 || activeTextIndex >= textItems.size()) {
            QGraphicsObject::keyPressEvent(event);
            return;
        }
        if (textItems[activeTextIndex].handleKeyEvent(event))
            update();
        else
            QGraphicsObject::keyPressEvent(event);
    }
    void QCustomImage::inputMethodEvent(QInputMethodEvent *event)
    {
        if (function1 != all_my_function::func_text ||
            activeTextIndex < 0 || activeTextIndex >= textItems.size()) {
            event->ignore();
            return;
        }
        if (textItems[activeTextIndex].handleInputMethodEvent(event))
            update();
        event->accept();
    }
    QVariant QCustomImage::inputMethodQuery(Qt::InputMethodQuery query) const
    {
        if (function1 == all_my_function::func_text &&
            activeTextIndex >= 0 && activeTextIndex < textItems.size()) {
            const TextItem &item = textItems.at(activeTextIndex);
            switch (query) {
            case Qt::ImCursorRectangle:
                return item.cursorRect(image_factor);
            case Qt::ImCursorPosition:
                return item.cursorPos();
            case Qt::ImSurroundingText:
                return item.text();
            case Qt::ImCurrentSelection:
                return QString();
            default:
                break;
            }
        }
        return QGraphicsObject::inputMethodQuery(query);
    }
    void QCustomImage::right_rotation()
    {
        // 创建一个 45 度的旋转变换
        QTransform transform;
        transform.rotate(90);
        qDebug()<<"右旋";

        // 对图像应用旋转
        originalImage = originalImage.transformed(transform, Qt::SmoothTransformation);
        image=originalImage;
        addimage();
        emit refresh_signals();
    }
    void QCustomImage::left_rotation()
    {
        // 创建一个 -90 度的旋转变换（左旋转）
        QTransform transform;
        transform.rotate(-90);
        qDebug()<<"左旋";
        // 对图像应用旋转
        originalImage = originalImage.transformed(transform, Qt::SmoothTransformation);
        image = originalImage;
        addimage();
        emit refresh_signals();
    }

    void QCustomImage::flip_vertically()
    {
        // 创建一个垂直翻转的变换
        QTransform transform;
        transform.scale(1, -1); // y轴翻转

        // 对图像应用翻转
        originalImage = originalImage.transformed(transform, Qt::SmoothTransformation);
        image = originalImage;
        addimage();
        emit refresh_signals();
    }

    void QCustomImage::flip_horizontally()
    {
        // 创建一个水平翻转的变换
        QTransform transform;
        transform.scale(-1, 1); // x轴翻转

        // 对图像应用翻转
        originalImage = originalImage.transformed(transform, Qt::SmoothTransformation);
        image = originalImage;
        addimage();
        emit refresh_signals();
    }

    void QCustomImage::choice_painting(QGraphicsSceneMouseEvent *event,int mouse)
    {
        // Check if either foreground or background color is visible
        if (foregroundColor.alpha() != 0 || backgroundColor.alpha() != 0) {
            auto it = graphicsFunctionMap.find(graphics1);
            if (it != graphicsFunctionMap.end()) {
                (this->*(it->second))(event, mouse);
            } else {
                std::cerr << "Unhandled graphics1 value in painting: " << static_cast<int>(graphics1) << std::endl;
            }
        }
    }
    void QCustomImage::choice_function(QGraphicsSceneMouseEvent *event,int mouse)
    {
        auto it = functionFunctionMap.find(function1);
        if (it != functionFunctionMap.end()) {
            (this->*(it->second))(event, mouse);
        }
        // The following cases have empty bodies and are intentionally skipped
        // case all_my_function::expansion:
        // case all_my_function::right_rotation:
        // case all_my_function::left_rotation:
        // case all_my_function::flip_horizontally:
        // case all_my_function::flip_vertically:
    }
    // 修改图像的大小
    void QCustomImage::changeImageSize(int newWidth, int newHeight)
    {
        QImage newImage(newWidth, newHeight, QImage::Format_ARGB32);
        newImage.fill(Qt::white);

        QPainter painter(&newImage);
        painter.drawImage(0, 0, image);
        image = newImage;

        //updata();
        rect.setSize(QSizeF(newWidth, newHeight));
    }
    void QCustomImage::drawPoint(QPointF point, QColor color, int diameter)
    {
        if (originalImage.isNull())
            return; // 确保图像有效
        QPen pen(color);
        pen.setStyle(Qt::SolidLine);

        QBrush brush(color);

        QPainter painter(&originalImage);
        painter.setPen(pen);
        painter.setBrush(brush);
        if (diameter < 2)
        {
            painter.drawPoint(point);
        }
        else
        {
            painter.drawEllipse(QRectF(point.x() - diameter / 2.0, point.y() - diameter / 2.0, diameter, diameter));
        }
    }
    void QCustomImage::drawLine(QPointF startPoint, QPointF endPoint, QColor color, int width)
    {
        if (originalImage.isNull())
            return; // 确保图像有效

        QPen pen(color);
        pen.setWidth(width);
        pen.setCapStyle(Qt::RoundCap);

        QPainter painter(&originalImage);
        painter.setPen(pen);

        painter.drawLine(startPoint, endPoint);
        update();
    }
    void QCustomImage::setGeometry(int x, int y)
    {
        // 修改图像的位置和大小
        QImage newImage(width, height, QImage::Format_ARGB32);
        newImage.fill(Qt::white);

        QPainter painter(&newImage);
        painter.drawImage(x, y, image);
        image = newImage;
        // 存储位置信息
        // setPos(x, y);
        rect.setRect(x, y, width, height);
    }
    int QCustomImage::getwidth()
    {
        return width;
    }
    int QCustomImage::getheight()
    {
        return height;
    }
    QImage QCustomImage::getImage() const
    {
        QImage result = originalImage;
        if (!textItems.isEmpty()) {
            QPainter p(&result);
            for (const TextItem &item : textItems)
                item.paintText(&p);
            p.end();
        }
        return result;
    }
    QPainterPath QCustomImage::shape() const {
        QPainterPath path;
        // 使用扩展的 boundingRect 确保感知区域一致
        QRectF expandedRect = boundingRect().adjusted(-500, -500, 500, 500);
        path.addRect(expandedRect);
        return path;
    }

    QRectF QCustomImage::boundingRect() const {
        // 合并现有图片区域和动态调整后的边界区域
        QRectF expandedRect = rect;
        expandedRect.setWidth(rect.width() +500+ right_move_component - left_move_component);
        expandedRect.setX(rect.x() + left_move_component-500);
        expandedRect.setHeight(rect.height() + down_move_component - up_move_component+500);
        expandedRect.setY(rect.y() + up_move_component-500);
        return expandedRect.normalized(); // 确保矩形是标准化的
    }

    void QCustomImage::updateRect() {
        prepareGeometryChange(); // 通知 Qt 更新几何边界
        // 更新 rect 的位置和大小
        rect.setWidth(rect.width() + right_move_component - left_move_component+500);
        rect.setX(rect.x() + left_move_component-500);
        rect.setHeight(rect.height() + down_move_component - up_move_component+500);
        rect.setY(rect.y() + up_move_component-500);
        update(); // 触发重绘
    }

    void QCustomImage::paint(QPainter *painter, const QStyleOptionGraphicsItem *option, QWidget *widget)  {
        Q_UNUSED(option);
        Q_UNUSED(widget);

        // 创建离屏缓冲区，大小与 boundingRect 相同
        QRectF boundingBox = boundingRect();
        QImage offscreenImage(boundingBox.size().toSize(), QImage::Format_ARGB32);
        offscreenImage.fill(Qt::transparent); // 初始化为透明背景

        QPainter offscreenPainter(&offscreenImage);

        // 偏移坐标系以适应 boundingBox 的位置
        offscreenPainter.translate(-boundingBox.topLeft());

        // 绘制图片
        offscreenPainter.save(); // 保存当前状态
        //offscreenPainter.scale(image_factor, image_factor); // 应用缩放
        offscreenPainter.drawImage(0, 0, this->image); // 按缩放后的比例绘制图像
        offscreenPainter.restore(); // 恢复到之前的状态

        // 绘制 AI 擦除的实时涂改预览（白色笔迹覆盖待修复区域）
        if (function1 == all_my_function::func_my_erase && eraseMaskHasContent && !eraseMask.isNull()) {
            QImage maskScaled = eraseMask.scaled(image.size(), Qt::IgnoreAspectRatio, Qt::FastTransformation);
            offscreenPainter.drawImage(0, 0, maskScaled);
        }

        // 绘制橡皮擦圆圈
        if (erase_location.x() >= 0 && erase_location.rx() <= boundingBox.width() &&
            erase_location.y() >= 0 && erase_location.y() <= boundingBox.height() &&
            function1 == all_my_function::func_my_erase) {
            int circleRadius = (borderWidth - 1) / 2;
            QPen pen(Qt::black, 1);
            QBrush brush(Qt::white);
            offscreenPainter.setPen(pen);
            offscreenPainter.setBrush(brush);
            offscreenPainter.drawEllipse(erase_location, circleRadius, circleRadius);
        }

        // 绘制渐变矩形
        if (!r.isNull() && r.width() > 0 && r.height() > 0) {
            QLinearGradient gradient(r.topLeft(), r.bottomRight());
            gradient.setColorAt(0.0, QColor(255, 0, 0));
            gradient.setColorAt(0.16, QColor(255, 127, 0));
            gradient.setColorAt(0.33, QColor(255, 255, 0));
            gradient.setColorAt(0.5, QColor(0, 255, 0));
            gradient.setColorAt(0.66, QColor(0, 0, 255));
            gradient.setColorAt(0.83, QColor(75, 0, 130));
            gradient.setColorAt(1.0, QColor(148, 0, 211));
            QPen rectPen(QBrush(gradient), 2);
            rectPen.setStyle(Qt::DashLine);
            offscreenPainter.setPen(rectPen);

            // 计算缩放后的矩形
            QRect scaledRect(r.x(), r.y(), static_cast<int>(r.width()), static_cast<int>(r.height()));
            offscreenPainter.drawRect(scaledRect);
        }

        // 绘制文字工具的文字对象（以原始图像坐标存储，按 image_factor 缩放显示）
        if (!textItems.isEmpty()) {
            offscreenPainter.save();
            offscreenPainter.scale(image_factor, image_factor);
            for (int i = 0; i < textItems.size(); ++i)
                textItems.at(i).paint(&offscreenPainter, i == activeTextIndex);
            offscreenPainter.restore();
        }

        // 完成离屏缓冲绘图
        offscreenPainter.end();

        // 将离屏缓冲区绘制到屏幕上
        painter->drawImage(boundingBox.topLeft(), offscreenImage);

        // 动态矩形绘制（确保绘制在图像之上）
        if (expand == true && function1 == all_my_function::func_expansion) {
            double factor =image_factor;

            // 计算矩形的偏移位置和大小
            QRectF dynamicRect(
                (rect.x()) * factor + left_move_component,            // 左上角 x
                (rect.y()) * factor + up_move_component ,             // 左上角 y
                (rect.x() + width ) * factor+ right_move_component- left_move_component, // 宽度
                (rect.y() + height ) * factor+ down_move_component - up_move_component   // 高度
                );

            // 配置画笔
            QPen pen;
            pen.setWidth(1); // 设置线条宽度为 1
            pen.setStyle(Qt::DashLine); // 设置线条样式为虚线
            pen.setColor(Qt::black); // 设置线条颜色为黑色

            // 使用画笔绘制矩形
            painter->setPen(pen);
            painter->drawRect(dynamicRect);

            // 绘制四条辅助线（可选，如果需要保留原先的线条）
            QPen linePen;
            linePen.setWidth(5); // 设置辅助线宽度
            linePen.setStyle(Qt::SolidLine); // 使用实线样式
            //linePen.setColor(Qt::red); // 设置辅助线颜色为红色
            painter->setPen(linePen);

            // 设置四条线的位置
            up_line.setLine(
                rect.x() * factor,
                rect.y() * factor - offset + up_move_component,
                (rect.x() + width) * factor,
                rect.y() * factor - offset + up_move_component
                );
            down_line.setLine(
                rect.x() * factor,
                (rect.y() + height) * factor + offset + down_move_component,
                (rect.x() + width) * factor,
                (rect.y() + height ) * factor + offset+ down_move_component
                );
            left_line.setLine(
                (rect.x() ) * factor + left_move_component- offset,rect.y() * factor,
                (rect.x() ) * factor - offset+ left_move_component,
                (rect.y() + height) * factor
                );
            right_line.setLine(
                (rect.x() + width ) * factor + offset+ right_move_component,rect.y() * factor,
                (rect.x() + width ) * factor + offset+ right_move_component,
                (rect.y() + height) * factor
                );

            // 绘制辅助线
            painter->drawLine(up_line);
            painter->drawLine(down_line);
            painter->drawLine(left_line);
            painter->drawLine(right_line);
        }


        // 触发更新
        update();
    }
    bool QCustomImage::isPointNearLine(const QPointF &point, const QLineF &line, qreal threshold) const {
        return QLineF(point, line.p1()).length() + QLineF(point, line.p2()).length()
        - line.length() < threshold;
    }

    void QCustomImage::mousePressEvent(QGraphicsSceneMouseEvent *event)
    {

        int newWidth = static_cast<int>(this->width * image_factor);
        int newHeight = static_cast<int>(this->height * image_factor);
        if(function1==all_my_function::func_expansion&&expand==true)
        {
            Point1 = event->pos();
            if (isPointNearLine(event->pos(), up_line)) {
                selectedLine = 1;
            } else if (isPointNearLine(event->pos(), down_line)) {
                selectedLine = 2;
            } else if (isPointNearLine(event->pos(), left_line)) {
                selectedLine = 3;
            } else if (isPointNearLine(event->pos(), right_line)) {
                selectedLine = 4;
            } else {
                selectedLine = 0;
            }
        }
        choice_function(event,1);
        image = originalImage.scaled(newWidth, newHeight, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        update();
    }
    void QCustomImage::mouseMoveEvent(QGraphicsSceneMouseEvent *event)
    {

        choice_function(event,2);
        int newWidth = static_cast<int>(this->width * image_factor);
        int newHeight = static_cast<int>(this->height * image_factor);
        if (selectedLine != 0&&function1==all_my_function::func_expansion&&expand==true) {
            Point2 = event->pos(); // 鼠标移动的偏移量
            switch (selectedLine) {
            case 1: // 上边线
                up_move_component=Point2.y()-Point1.y(); // 仅调整上边
                break;
            case 2: // 下边线
                down_move_component=Point2.y()-Point1.y(); // 仅调整下边
                break;
            case 3: // 左边线
                left_move_component=Point2.x()-Point1.x(); // 仅调整左边
                break;
            case 4: // 右边线
                right_move_component=Point2.x()-Point1.x(); // 仅调整右边
                break;
            default:
                break;
            }
        }
        image = originalImage.scaled(newWidth, newHeight, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        update();
    }
    void QCustomImage::mouseReleaseEvent(QGraphicsSceneMouseEvent *event) {
        choice_function(event, 3); // 调用函数处理鼠标释放事件

        if (selectedLine != 0&&function1==all_my_function::func_expansion&&expand==true) {
            // 计算新图像的尺寸
            int newWidth = originalImage.width() + right_move_component/image_factor - left_move_component/image_factor;
            int newHeight = originalImage.height() + down_move_component/image_factor - up_move_component/image_factor;

            // 创建一个新的 QImage，大小为扩增后的尺寸
            QImage expandedImage(newWidth, newHeight, QImage::Format_RGB32);
            expandedImage.fill(Qt::white); // 填充新图像为白色

            // 创建一个画家，将原始图像绘制到新图像的正确位置
            QPainter painter(&expandedImage);

            painter.drawImage(0- left_move_component/image_factor, 0-up_move_component/image_factor, originalImage);
            painter.end();

            // 更新 originalImage 为扩展后的图像
            originalImage = expandedImage;

            // 重置选择的线条和移动分量
            selectedLine = 0;
            up_move_component = 0;
            down_move_component = 0;
            left_move_component = 0;
            right_move_component = 0;

            // 重新计算缩放后的图像
            int scaledWidth = static_cast<int>(newWidth * image_factor);
            int scaledHeight = static_cast<int>(newHeight * image_factor);
            image = originalImage.scaled(scaledWidth, scaledHeight, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);

            addimage(); // 调用自定义函数处理更新
        } else {
            // 如果未选中任何线条，仅重新计算缩放后的图像
            int newWidth = static_cast<int>(this->width * image_factor);
            int newHeight = static_cast<int>(this->height * image_factor);
            image = originalImage.scaled(newWidth, newHeight, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        }

        // 更新界面
        update();
    }
