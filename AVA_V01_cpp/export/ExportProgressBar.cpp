#include "ExportProgressBar.h"

#include "ThemeColors.h"

#include <QPaintEvent>
#include <QPainter>
#include <QPainterPath>

namespace {

QString progressLabel(const QProgressBar* bar) {
    if (!bar || bar->maximum() <= bar->minimum()) return {};
    const double span = static_cast<double>(bar->maximum() - bar->minimum());
    const int percent = qRound(100.0 * static_cast<double>(bar->value() - bar->minimum()) / span);
    QString text = bar->format();
    text.replace(QStringLiteral("%p"), QString::number(percent));
    text.replace(QStringLiteral("%v"), QString::number(bar->value()));
    text.replace(QStringLiteral("%m"), QString::number(bar->maximum()));
    return text;
}

int fillWidthFor(const QProgressBar* bar, int barWidth) {
    if (!bar || barWidth <= 0 || bar->maximum() <= bar->minimum()) return 0;
    const double span = static_cast<double>(bar->maximum() - bar->minimum());
    const double fraction = static_cast<double>(bar->value() - bar->minimum()) / span;
    return qRound(static_cast<double>(barWidth) * qBound(0.0, fraction, 1.0));
}

}  // namespace

ExportProgressBar::ExportProgressBar(QWidget* parent)
    : QProgressBar(parent) {
    setObjectName(QStringLiteral("ExportProgressBar"));
    setTextVisible(true);
    setRange(0, 100);
    setAlignment(Qt::AlignCenter);
}

QColor ExportProgressBar::trackColor() { return Style::ThemeColors::pressedSurface(); }

QColor ExportProgressBar::fillColor() { return Style::ThemeColors::ring(); }

QColor ExportProgressBar::textOnTrackColor() { return Style::ThemeColors::foreground(); }

QColor ExportProgressBar::textOnFillColor() { return Style::ThemeColors::primaryForeground(); }

void ExportProgressBar::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    const QRect bounds = rect();
    const QRectF outline = QRectF(bounds).adjusted(0.5, 0.5, -0.5, -0.5);
    constexpr qreal cornerRadius = 4.0;
    QPainterPath clip;
    clip.addRoundedRect(outline, cornerRadius, cornerRadius);
    painter.setClipPath(clip);

    painter.fillRect(bounds, trackColor());

    const int filled = fillWidthFor(this, bounds.width());
    if (filled > 0) {
        painter.fillRect(QRect(bounds.left(), bounds.top(), filled, bounds.height()), fillColor());
    }

    if (!isTextVisible() || maximum() <= minimum()) return;

    const QString label = progressLabel(this);
    if (label.isEmpty()) return;

    QFont textFont = font();
    // The shared progress rule sets font-size 0 so thin bars hide their caption.
    // This bar paints its own percent, so a zero size cannot win.
    if (textFont.pixelSize() < 11) {
        textFont.setPixelSize(11);
        textFont.setWeight(QFont::DemiBold);
    }
    painter.setFont(textFont);
    painter.setRenderHint(QPainter::TextAntialiasing, true);

    if (filled > 0) {
        painter.save();
        painter.setClipRect(QRect(bounds.left(), bounds.top(), filled, bounds.height()),
                            Qt::IntersectClip);
        painter.setPen(textOnFillColor());
        painter.drawText(bounds, Qt::AlignCenter, label);
        painter.restore();
    }
    if (filled < bounds.width()) {
        painter.save();
        painter.setClipRect(QRect(bounds.left() + filled, bounds.top(), bounds.width() - filled,
                                   bounds.height()),
                            Qt::IntersectClip);
        painter.setPen(textOnTrackColor());
        painter.drawText(bounds, Qt::AlignCenter, label);
        painter.restore();
    }
}
