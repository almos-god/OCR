#ifndef TEXT_ITEM_H
#define TEXT_ITEM_H

#include <QString>
#include <QRectF>
#include <QFont>
#include <QColor>
#include <QPointF>
#include <QPainter>
#include <QKeyEvent>
#include <QInputMethodEvent>

// 画布上的单个文字对象：封装文本内容、样式、拖拽/缩放、光标与文本编辑。
// 所有坐标均为原始图像坐标（调用方在缩放后的坐标系中绘制）。
class TextItem
{
public:
    TextItem() = default;
    TextItem(const QPointF &topLeft, const QFont &font, const QColor &color);

    QString text() const { return m_text; }
    QRectF rect() const { return m_rect; }
    void setRect(const QRectF &rect) { m_rect = rect; }
    QFont font() const { return m_font; }
    void setFont(const QFont &font) { m_font = font; relayout(); }
    QColor color() const { return m_color; }
    void setColor(const QColor &color) { m_color = color; }
    QColor backgroundColor() const { return m_backgroundColor; }
    bool hasBackground() const { return m_hasBackground; }
    void setBackgroundColor(const QColor &color) { m_backgroundColor = color; }
    void setHasBackground(bool on) { m_hasBackground = on; }
    int cursorPos() const { return m_cursorPos; }
    void setCursorPos(int pos) { m_cursorPos = qBound(0, pos, m_text.size()); }

    bool contains(const QPointF &imagePos) const;
    // 是否命中右下角缩放手柄（含手柄外侧区域，便于点击）。
    bool hitHandle(const QPointF &imagePos, qreal handleSize) const;

    // 鼠标按下/移动/释放；返回是否发生变化（需要重绘）。
    bool handlePress(const QPointF &imagePos, qreal handleSize);
    bool handleMove(const QPointF &imagePos);
    void handleRelease();

    // 键盘输入；返回是否发生变化。
    bool handleKeyEvent(QKeyEvent *event);
    // 输入法上屏（中文）；返回是否发生变化。
    bool handleInputMethodEvent(QInputMethodEvent *event);

    // 光标矩形（item 本地坐标，乘以 imageFactor 换算到视图坐标）。
    QRectF cursorRect(qreal imageFactor) const;

    // 在 image 坐标下绘制（调用方已设置 scale(image_factor)）。
    void paint(QPainter *painter, bool active) const;
    // 渲染文字到导出图像（无边框/手柄/光标）。
    void paintText(QPainter *painter) const;

private:
    void relayout();

    QString m_text;
    QRectF m_rect;
    QFont m_font;
    QColor m_color = QColor(0, 0, 0);
    QColor m_backgroundColor = QColor(0, 0, 0);
    bool m_hasBackground = false;
    int m_cursorPos = 0;
    bool m_dragging = false;
    bool m_resizing = false;
    bool m_manualSize = false; // 用户拖拽缩放手柄后进入固定宽高模式，否则宽度随文字增长
    QPointF m_dragOffset;
};

#endif // TEXT_ITEM_H
