#include "text_item.h"
#include <QFontMetricsF>

TextItem::TextItem(const QPointF &topLeft, const QFont &font, const QColor &color)
    : m_rect(topLeft.x(), topLeft.y(), qMax<qreal>(font.pixelSize() * 2, 20), font.pixelSize() * 1.4),
      m_font(font),
      m_color(color)
{
}

bool TextItem::contains(const QPointF &imagePos) const
{
    return m_rect.contains(imagePos);
}

bool TextItem::hitHandle(const QPointF &imagePos, qreal handleSize) const
{
    const QPointF bottomRight = m_rect.bottomRight();
    return qAbs(imagePos.x() - bottomRight.x()) <= handleSize &&
           qAbs(imagePos.y() - bottomRight.y()) <= handleSize;
}

bool TextItem::handlePress(const QPointF &imagePos, qreal handleSize)
{
    if (hitHandle(imagePos, handleSize)) {
        m_resizing = true;
        m_dragging = false;
        m_manualSize = true; // 手动缩放后进入固定宽高模式
    } else {
        m_resizing = false;
        m_dragging = true;
        m_dragOffset = imagePos - m_rect.topLeft();
    }
    return true;
}

bool TextItem::handleMove(const QPointF &imagePos)
{
    if (m_resizing) {
        m_rect.setBottomRight(imagePos);
        if (m_rect.width() < 20)
            m_rect.setWidth(20);
        if (m_rect.height() < m_font.pixelSize())
            m_rect.setHeight(m_font.pixelSize());
        return true;
    }
    if (m_dragging) {
        m_rect.moveTopLeft(imagePos - m_dragOffset);
        return true;
    }
    return false;
}

void TextItem::handleRelease()
{
    m_dragging = false;
    m_resizing = false;
}

bool TextItem::handleKeyEvent(QKeyEvent *event)
{
    const QString t = event->text();
    // 仅处理 ASCII 可打印字符；中文等非 ASCII 输入交给输入法事件处理
    if (!t.isEmpty() && t.at(0).unicode() < 0x7f && t.at(0).isPrint()) {
        m_text.insert(m_cursorPos, t);
        m_cursorPos += t.size();
        relayout();
        return true;
    }
    switch (event->key()) {
    case Qt::Key_Backspace:
        if (m_cursorPos > 0) {
            m_text.remove(m_cursorPos - 1, 1);
            --m_cursorPos;
            relayout();
            return true;
        }
        return false;
    case Qt::Key_Delete:
        if (m_cursorPos < m_text.size()) {
            m_text.remove(m_cursorPos, 1);
            relayout();
            return true;
        }
        return false;
    case Qt::Key_Left:
        if (m_cursorPos > 0) { --m_cursorPos; return true; }
        return false;
    case Qt::Key_Right:
        if (m_cursorPos < m_text.size()) { ++m_cursorPos; return true; }
        return false;
    case Qt::Key_Home:
        if (m_cursorPos != 0) { m_cursorPos = 0; return true; }
        return false;
    case Qt::Key_End:
        if (m_cursorPos != m_text.size()) { m_cursorPos = m_text.size(); return true; }
        return false;
    case Qt::Key_Return:
    case Qt::Key_Enter:
        m_text.insert(m_cursorPos, QChar('\n'));
        ++m_cursorPos;
        relayout();
        return true;
    default:
        return false;
    }
}

bool TextItem::handleInputMethodEvent(QInputMethodEvent *event)
{
    const QString commit = event->commitString();
    if (commit.isEmpty())
        return true; // preedit（拼音候选）阶段也刷新，保证光标跟随

    // replacementStart 是相对光标的偏移，加上 m_cursorPos 才是绝对索引；
    // 之前直接用 replacementStart 当作绝对索引，导致中文总是插到开头、光标不跟随。
    int start = m_cursorPos + event->replacementStart();
    int length = event->replacementLength();
    start = qBound(0, start, m_text.size());
    length = qBound(0, length, m_text.size() - start);
    m_text.replace(start, length, commit);
    m_cursorPos = start + commit.size();
    relayout();
    return true;
}

QRectF TextItem::cursorRect(qreal imageFactor) const
{
    QFontMetricsF fm(m_font);
    const QString before = m_text.left(m_cursorPos);
    const int lastNewline = before.lastIndexOf(QChar('\n'));
    const QString lineText = (lastNewline >= 0) ? before.mid(lastNewline + 1) : before;
    const int line = before.count(QChar('\n'));
    const qreal x = m_rect.left() + fm.horizontalAdvance(lineText);
    const qreal y = m_rect.top() + line * fm.lineSpacing();
    const qreal h = qMax<qreal>(m_rect.height(), fm.height()) * imageFactor;
    return QRectF(x * imageFactor, y * imageFactor, 2.0, h);
}

void TextItem::paint(QPainter *painter, bool active) const
{
    // 文本框背景（透明默认不画，启用背景色时填充）
    if (m_hasBackground) {
        painter->setPen(Qt::NoPen);
        painter->setBrush(m_backgroundColor);
        painter->drawRect(m_rect);
    }

    painter->setFont(m_font);
    painter->setPen(m_color);
    // TextDontClip 防止文字被矩形裁剪，超出部分也能显示
    painter->drawText(m_rect, Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignTop | Qt::TextDontClip, m_text);

    if (active) {
        QPen handlePen(Qt::blue, 1);
        painter->setPen(handlePen);
        painter->setBrush(Qt::NoBrush);
        painter->drawRect(m_rect);
        const int h = 6;
        painter->fillRect(QRectF(m_rect.right() - h / 2.0, m_rect.bottom() - h / 2.0, h, h), Qt::blue);

        // 输入光标（caret）
        QFontMetricsF fm(m_font);
        const QString before = m_text.left(m_cursorPos);
        const int lastNewline = before.lastIndexOf(QChar('\n'));
        const QString lineText = (lastNewline >= 0) ? before.mid(lastNewline + 1) : before;
        const int line = before.count(QChar('\n'));
        const qreal cx = m_rect.left() + fm.horizontalAdvance(lineText);
        const qreal cy = m_rect.top() + line * fm.lineSpacing();
        painter->setPen(QPen(m_color, 2));
        painter->drawLine(QPointF(cx, cy), QPointF(cx, cy + fm.height()));
    }
}

void TextItem::paintText(QPainter *painter) const
{
    if (m_hasBackground) {
        painter->setPen(Qt::NoPen);
        painter->setBrush(m_backgroundColor);
        painter->drawRect(m_rect);
    }
    painter->setFont(m_font);
    painter->setPen(m_color);
    painter->drawText(m_rect, Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignTop | Qt::TextDontClip, m_text);
}

void TextItem::relayout()
{
    // 手动缩放模式下宽高由用户控制，文字自动换行，不自动调整尺寸
    if (m_manualSize)
        return;

    QFontMetricsF fm(m_font);
    // 宽度随文字增长：单行不换行（除非手动回车），宽度取最长行宽度
    qreal minW = qMax<qreal>(fm.horizontalAdvance(QChar(' ')) * 4, 20);
    qreal maxLineW = minW;
    const QStringList lines = m_text.split(QChar('\n'));
    for (const QString &line : lines)
        maxLineW = qMax<qreal>(maxLineW, fm.horizontalAdvance(line));
    const int lineCount = qMax(1, lines.size());
    m_rect.setWidth(maxLineW);
    m_rect.setHeight(lineCount * fm.lineSpacing());
}
